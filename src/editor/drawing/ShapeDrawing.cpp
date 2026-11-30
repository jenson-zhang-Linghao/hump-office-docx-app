#include "editor/PagedEditor.h"
#include "layout/drawing/PictureGeometry.h"

#include <QCursor>
#include <QPainter>
#include <QtMath>
#include <cmath>
#include <limits>
#include <utility>

using namespace Qt::StringLiterals;

void PagedEditor::insertShape(ShapePreset preset, const QString &name)
{
    Drawing drawing;
    drawing.name = name;
    drawing.lockAspect = false;
    drawing.shape.emplace();
    drawing.shape->preset = preset;
    if (preset == ShapePreset::Line)
        drawing.shape->fill = QColor();
    beginShapeDrawing(std::move(drawing));
}

void PagedEditor::insertTextBox()
{
    beginTextBoxDrawing(TextBoxDirection::Horizontal);
}

void PagedEditor::beginTextBoxDrawing(TextBoxDirection direction)
{
    const bool vertical = direction == TextBoxDirection::Vertical;
    Drawing drawing;
    drawing.name = vertical ? u"竖排文本框"_s : u"文本框"_s;
    drawing.lockAspect = false;
    drawing.shape.emplace();
    drawing.shape->textBox = true;
    drawing.shape->fill = Qt::white;
    drawing.shape->outline = QColor(65, 86, 108);
    drawing.shape->outlineWidth = 1;
    drawing.shape->text.emplace();
    drawing.shape->text->direction = direction;
    beginShapeDrawing(std::move(drawing));
}

void PagedEditor::beginShapeDrawing(Drawing drawing)
{
    finishComposition();
    if (!canPaste()) {
        emit editBlocked();
        return;
    }
    endShapeTextEditing();
    if (m_formatPainterActive)
        stopFormatPainter();
    m_pictureDrag.reset();
    m_pictureScroll.stop();
    m_tableResize.reset();
    m_selecting = false;
    m_shapeDraw = ShapeDraw{std::move(drawing)};
    setFocus();
    updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
    viewport()->update();
}

bool PagedEditor::startShapeDrag(QPointF point)
{
    if (!m_shapeDraw)
        return false;
    const auto &pages = m_layout.pages();
    if (pages.isEmpty())
        return true;
    const int page = pageAtViewportY(point.y());
    const auto &area = pages.at(page).body;
    const auto local = (point - pageOrigin(page)) / scale();
    if (area.isEmpty() || !area.contains(local))
        return true;
    m_shapeDraw->page = page;
    m_shapeDraw->start = local;
    moveShapeDrag(point);
    return true;
}

void PagedEditor::moveShapeDrag(QPointF point)
{
    if (!m_shapeDraw || m_shapeDraw->page < 0)
        return;
    auto &draw = *m_shapeDraw;
    const auto &pages = m_layout.pages();
    if (draw.page >= pages.size() || !pages.at(draw.page).hasBody()) {
        cancelShapeDrawing();
        return;
    }
    const auto &area = pages.at(draw.page).body;
    const auto local = (point - pageOrigin(draw.page)) / scale();
    const QPointF end(qBound(area.left(), local.x(), area.right()), qBound(area.top(), local.y(), area.bottom()));
    const auto delta = end - draw.start;
    const qreal length = std::hypot(delta.x(), delta.y());
    const bool click = length < 5;
    const bool textBox = draw.drawing.shape->textBox;
    if (click) {
        draw.preview = {};
    } else if (draw.drawing.shape->preset == ShapePreset::Line) {
        // The line path is the diagonal of its own frame. Rotate that diagonal onto the drag.
        constexpr qreal height = 1;
        const qreal width = std::sqrt(length * length - height * height);
        draw.preview = QRectF(QPointF(), QSizeF(width, height));
        draw.preview.moveCenter((draw.start + end) / 2);
        const auto angle = std::atan2(delta.y(), delta.x()) - std::atan2(height, width);
        draw.drawing.rotation = PictureGeometry::normalizedAngle(qRadiansToDegrees(angle));
    } else {
        const qreal width = qMin(area.width(), qMax(textBox ? 36.0 : 4.0, qAbs(delta.x())));
        const qreal height = qMin(area.height(), qMax(textBox ? 30.0 : 4.0, qAbs(delta.y())));
        draw.preview = QRectF(qMin(qMin(draw.start.x(), end.x()), area.right() - width),
                              qMin(qMin(draw.start.y(), end.y()), area.bottom() - height), width, height);
    }
    viewport()->update();
}

void PagedEditor::finishShapeDrag(QPointF point)
{
    if (!m_shapeDraw || m_shapeDraw->page < 0)
        return;
    moveShapeDrag(point);
    if (!m_shapeDraw)
        return;
    if (m_shapeDraw->preview.isEmpty()) {
        m_shapeDraw->page = -1;
        return;
    }
    auto draw = std::exchange(m_shapeDraw, {});
    placeDrawnShape(std::move(*draw));
    updatePointerCursor(point);
    viewport()->update();
}

void PagedEditor::placeDrawnShape(ShapeDraw draw)
{
    auto cursor = m_cursor;
    cursor.setPosition(m_layout.positionAt(draw.page, draw.start, m_cursor.position()));
    if (!editableRange(cursor)) {
        emit editBlocked();
        return;
    }

    auto &drawing = draw.drawing;
    drawing.size = draw.preview.size();
    const auto anchorPage = m_layout.locateCursor(cursor.block().position()).page;
    const auto &pages = m_layout.pages();
    const auto &page = pages.at(draw.page);
    if (page.group != pages.at(anchorPage).group)
        return;

    m_selection.clearFlow();
    m_cursor = cursor;
    auto &anchor = drawing.anchor.emplace();
    anchor.horizontal = {AnchorReference::Page, AnchorAlignment::Offset, draw.preview.left()};
    anchor.vertical = {AnchorReference::Page, AnchorAlignment::Offset,
                       draw.preview.top() + (draw.page - anchorPage) * page.paper.height()};
    anchor.wrap = PictureWrap::None;
    anchor.layoutInCell = false;
    anchor.zOrder = 1;
    for (const auto &picture : page.pictures) {
        const auto order = picture.picture->anchor->zOrder;
        if (order < std::numeric_limits<quint32>::max())
            anchor.zOrder = qMax(anchor.zOrder, order + 1);
    }

    const bool textBox = drawing.shape->textBox;
    insertDrawing(std::move(drawing), true);
    if (textBox && selectedPicture())
        startShapeTextEditing(m_selection.start());
}

void PagedEditor::cancelShapeDrawing()
{
    m_shapeDraw.reset();
    updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
    viewport()->update();
}

void PagedEditor::drawShapePreview(QPainter &painter) const
{
    if (!m_shapeDraw || m_shapeDraw->preview.isEmpty())
        return;
    const auto &draw = *m_shapeDraw;
    if (draw.page >= m_layout.pages().size())
        return;
    painter.save();
    painter.translate(pageOrigin(draw.page));
    painter.scale(scale(), scale());
    painter.setOpacity(0.55);
    PictureGeometry::paint(painter, draw.preview, draw.drawing);
    painter.restore();
}
