#include "editor/PagedEditor.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "io/docx/DocxFile.h"

#include <QCursor>
#include <QGuiApplication>
#include <QInputMethod>
#include <QPainter>
#include <QPainterPath>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QtMath>

using namespace Qt::StringLiterals;

PagedEditor::ViewPage PagedEditor::viewPage(int page) const
{
    const auto &pages = m_layout.pages();
    if (page < 1 || page > pages.size())
        return {};
    const int index = page - 1;
    const auto &layout = pages.at(index);
    const auto origin = pageOrigin(index);
    return {QRectF(origin, layout.paper * scale()),
            layout.hasBody() ? QRectF(origin + layout.body.topLeft() * scale(), layout.body.size() * scale())
                             : QRectF()};
}

QList<PagedEditor::ViewPage> PagedEditor::visibleViewPages() const
{
    QList<ViewPage> result;
    const int last = pageAtViewportY(viewport()->height());
    for (int index = pageAtViewportY(0); index <= last; ++index)
        result.append(viewPage(index + 1));
    return result;
}

QImage PagedEditor::pageThumbnail(int page, QSize size) const
{
    const auto &pages = m_layout.pages();
    if (page < 1 || page > pages.size() || size.isEmpty())
        return {};
    const auto paper = pages.at(page - 1).paper;
    const qreal zoom = qMin(size.width() / paper.width(), size.height() / paper.height());
    QImage image((paper * zoom).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.scale(zoom, zoom);
    QPalette palette;
    palette.setColor(QPalette::Text, QColor(u"#172337"_s));
    m_layout.drawPage(painter, page - 1, palette);
    painter.resetTransform();
    painter.setPen(QColor(u"#ccd5e1"_s));
    painter.drawRect(image.rect().adjusted(0, 0, -1, -1));
    painter.end();
    return image;
}

const DocumentLayout &PagedEditor::layoutForPrinting()
{
    finishComposition();
    m_layout.pages(true);
    return m_layout;
}

std::unique_ptr<DocumentLayout> PagedEditor::selectionLayoutForPrinting(QTextDocument &contents)
{
    if (!m_file || !hasTextSelection())
        return {};

    const auto &active = textEditor();
    const auto &cursor = active.cursor();
    const auto cells = m_shapeTextEdit ? EditorSelection::CellRange{} : m_selection.cellRange();
    const int start = m_shapeTextEdit ? cursor.selectionStart() : m_selection.start();
    const int end = m_shapeTextEdit ? cursor.selectionEnd() : m_selection.end();
    bool removedDeletedText = false;
    const auto story = DocumentAdapter::captureSelection(active.document(), start, end, cells.table, cells.cells,
                                                          removedDeletedText);
    if (story.blocks.isEmpty())
        return {};

    contents.setDefaultFont(active.document().defaultFont());
    contents.setDefaultTextOption(active.document().defaultTextOption());
    contents.setUseDesignMetrics(true);
    contents.setLayoutEnabled(false);
    DocumentAdapter::populateFragment(contents, story);

    const auto &page = m_layout.pages().at(m_layout.locateCursor(m_shapeTextEdit ? m_cursor.position() : start).page);
    auto section = m_file->sections().at(page.section);
    section.headers = {};
    section.footers = {};
    auto layout = std::make_unique<DocumentLayout>(contents, m_layoutDevice);
    layout->setSections({section});
    layout->setNumbering(m_file->model().numbering);
    return layout;
}

int PagedEditor::pageForPosition(int position) const
{
    return m_layout.locateCursor(position).page + 1;
}

qreal PagedEditor::viewYForPosition(int position) const
{
    const auto at = m_layout.locateCursor(position);
    return pageOrigin(at.page).y() + at.rect.top() * scale();
}

void PagedEditor::centerViewPage(int page)
{
    const auto paper = viewPage(page).paper;
    if (paper.isEmpty())
        return;
    const qreal inset = qMax(qreal(OuterMargin), (viewport()->height() - paper.height()) / 2.0);
    verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(paper.top() - inset));
}

void PagedEditor::jumpToPage(int page)
{
    if (page < 1 || page > pageCount())
        return;
    updateFitZoom(page);
    updateScrollBars();
    if (m_zoomMode != ZoomMode::Manual && viewPage(page).paper.width() <= viewport()->width())
        horizontalScrollBar()->setValue(0);
    centerViewPage(page);
}

void PagedEditor::jumpToText(int start, int end)
{
    if (start < 0 || start >= m_document.characterCount() || end >= m_document.characterCount())
        return;
    finishComposition();
    endShapeTextEditing();
    if (m_shapeDraw)
        cancelShapeDrawing();
    m_selection.clearFlow();
    m_cursor.setPosition(start);
    if (end >= start)
        m_cursor.setPosition(end, QTextCursor::KeepAnchor);
    const int page = pageForPosition(start);
    updateFitZoom(page);
    cursorChanged(false);
    verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(viewYForPosition(start)) - OuterMargin);
    revealCursor();
}

QList<PagedEditor::TextMatch> PagedEditor::navigationMatches(const QString &query) const
{
    QList<TextMatch> matches;
    if (query.isEmpty())
        return matches;
    for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
        if (!block.isVisible())
            continue;
        const auto text = block.text();
        for (qsizetype from = 0; (from = text.indexOf(query, from, Qt::CaseInsensitive)) >= 0; from += query.size()) {
            const int start = block.position() + int(from);
            const int end = start + int(query.size());
            QTextCursor range(block);
            range.setPosition(start);
            range.setPosition(end, QTextCursor::KeepAnchor);
            if (!containsDeletedText(range))
                matches.append({start, end});
        }
    }
    return matches;
}

void PagedEditor::setZoom(int percent)
{
    const bool changedMode = m_zoomMode != ZoomMode::Manual;
    m_zoomMode = ZoomMode::Manual;
    applyZoom(percent);
    if (changedMode)
        emit zoomModeChanged();
}

void PagedEditor::applyZoom(int percent)
{
    const auto bounded = qBound(MinZoom, percent, MaxZoom);
    if (m_zoom == bounded)
        return;
    QScopedValueRollback guard(m_resizingForZoom, true);
    m_tableResize.reset();
    const bool hasPages = !m_layout.pages().isEmpty();
    const int page = viewportPage() - 1;
    const QPointF center(viewport()->width() / 2.0, viewport()->height() / 2.0);
    const QPointF anchor = hasPages ? (center - pageOrigin(page)) / scale() : QPointF{};
    m_zoom = bounded;
    updateScrollBars();
    if (hasPages) {
        const QPointF adjustment = pageOrigin(page) + anchor * scale() - center;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + qRound(adjustment.x()));
        verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(adjustment.y()));
    }
    updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle | Qt::ImAnchorRectangle);
    emit viewGeometryChanged();
    emit editorStateChanged();
}

void PagedEditor::updateFitZoom(int page)
{
    if (m_zoomMode == ZoomMode::Manual || m_resizingForZoom || viewport()->width() <= 2 * OuterMargin
        || viewport()->height() <= 2 * OuterMargin)
        return;
    const auto &pages = m_layout.pages();
    if (page < 1 || page > pages.size())
        return;
    const auto paper = pages.at(page - 1).paper;
    const qreal width = (viewport()->width() - 2 * OuterMargin) / (paper.width() * actualSizeScale());
    const qreal height = (viewport()->height() - 2 * OuterMargin) / (paper.height() * actualSizeScale());
    applyZoom(qFloor(100 * (m_zoomMode == ZoomMode::Width ? width : qMin(width, height))));
}

void PagedEditor::fitPage(bool widthOnly)
{
    const auto mode = widthOnly ? ZoomMode::Width : ZoomMode::Page;
    const bool changedMode = m_zoomMode != mode;
    const int page = viewportPage();
    m_zoomMode = mode;
    updateFitZoom(page);
    if (viewPage(page).paper.width() <= viewport()->width())
        horizontalScrollBar()->setValue(0);
    if (!widthOnly)
        centerViewPage(page);
    if (changedMode)
        emit zoomModeChanged();
}

void PagedEditor::setPageGuidesVisible(bool visible)
{
    m_pageGuidesVisible = visible;
    viewport()->update();
}

void PagedEditor::setPageGridVisible(bool visible)
{
    m_pageGridVisible = visible;
    viewport()->update();
}

void PagedEditor::drawViewGrid(QPainter &painter, const QRectF &body) const
{
    constexpr qreal step = 20;
    painter.save();
    painter.setPen(QPen(QColor(u"#e5eaf0"_s), 0.7));
    QPainterPath lines;
    for (qreal x = body.left(); x <= body.right(); x += step) {
        lines.moveTo(x, body.top());
        lines.lineTo(x, body.bottom());
    }
    for (qreal y = body.top(); y <= body.bottom(); y += step) {
        lines.moveTo(body.left(), y);
        lines.lineTo(body.right(), y);
    }
    painter.drawPath(lines);
    painter.restore();
}

std::optional<QTextBlockFormat> PagedEditor::rulerParagraphFormat() const
{
    if (m_shapeTextEdit || m_shapeDraw || m_cursor.currentTable() || selectedPicture()
        || !canFormat() || DocumentBlock::isProtected(m_cursor.block()))
        return {};
    return m_layout.displayBlockFormat(m_cursor.block());
}

void PagedEditor::applyRulerIndent(RulerIndent marker, qreal position, qreal bodyWidth)
{
    const auto current = rulerParagraphFormat();
    if (!current)
        return;
    QTextBlockFormat change;
    switch (marker) {
    case RulerIndent::First:
        change.setTextIndent(position - current->leftMargin());
        change.setProperty(DocumentBlock::FirstLineChars, 0);
        break;
    case RulerIndent::Hanging:
        change.setTextIndent(current->leftMargin() + current->textIndent() - position);
        change.setProperty(DocumentBlock::FirstLineChars, 0);
        [[fallthrough]];
    case RulerIndent::Left:
        change.setLeftMargin(position);
        break;
    case RulerIndent::Right:
        change.setRightMargin(bodyWidth - position);
        break;
    }
    formatParagraph(change);
}

void PagedEditor::setRulerGuide(std::optional<qreal> x)
{
    if (m_rulerGuideX == x)
        return;
    m_rulerGuideX = x;
    viewport()->update();
}
