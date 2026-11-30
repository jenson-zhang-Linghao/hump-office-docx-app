#include "editor/PagedEditor.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "layout/drawing/PictureGeometry.h"

#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QPainter>
#include <QTextDocumentFragment>
#include <QtMath>

using namespace Qt::StringLiterals;

namespace {

class SelectionMimeData final : public QMimeData
{
public:
    QTextDocumentFragment fragment;
    bool tableOnly = false;
};

QImage drawingImage(const Drawing &drawing)
{
    if (!drawing.shape) {
        const auto transform = QTransform().rotate(drawing.rotation)
            .scale(drawing.flipHorizontal ? -1 : 1, drawing.flipVertical ? -1 : 1);
        return transform.isIdentity() ? drawing.image : drawing.image.transformed(transform, Qt::SmoothTransformation);
    }
    const qreal stroke = drawing.shape->outline.isValid() ? drawing.shape->outlineWidth : 0;
    const auto size = PictureGeometry::bounds(QRectF(QPointF(), drawing.size), drawing.rotation).size()
        + QSizeF(stroke, stroke);
    const auto scale = qMin(1.0, 2048 / qMax(size.width(), size.height()));
    QImage image(qCeil(size.width() * scale), qCeil(size.height() * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.scale(scale, scale);
    QRectF frame(QPointF(), drawing.size);
    frame.moveCenter(QRectF(QPointF(), size).center());
    PictureGeometry::paint(painter, frame, drawing);
    return image;
}

}

void PagedEditor::copy()
{
    if (!hasSelection())
        return;
    const auto cells = m_selection.cellRange();
    const auto story = DocumentAdapter::captureSelection(m_document, m_selection.start(), m_selection.end(),
                                                          cells.table, cells.cells);
    auto *data = new SelectionMimeData;
    QTextDocument contents;
    contents.setDefaultFont(m_document.defaultFont());
    DocumentAdapter::populateFragment(contents, story);
    data->fragment = QTextDocumentFragment(&contents);
    data->tableOnly = story.blocks.size() == 1 && std::holds_alternative<std::shared_ptr<const Table>>(story.blocks.first());
    if (const auto picture = selectedPicture()) {
        if (const auto image = drawingImage(*picture); !image.isNull())
            data->setImageData(image);
    } else {
        auto text = m_selection.text();
        text.replace(QChar::ObjectReplacementCharacter, u"［图片］"_s);
        data->setText(text);
        if (!data->fragment.isEmpty())
            data->setHtml(data->fragment.toHtml());
    }
    QApplication::clipboard()->setMimeData(data);
}

void PagedEditor::cut()
{
    finishComposition();
    if (canCut()) {
        copy();
        deleteText(QTextCursor::NextCharacter);
    } else if (hasSelection()) {
        emit editBlocked();
    }
}

void PagedEditor::paste()
{
    finishComposition();
    const auto *clipboard = QApplication::clipboard();
    const auto *data = clipboard->mimeData();
    const auto *selection = dynamic_cast<const SelectionMimeData *>(data);
    if (selection && !selection->fragment.isEmpty()) {
        if (!canPaste()) {
            emit editBlocked();
            return;
        }
        const auto fragment = selection->fragment;
        m_cursor.beginEditBlock();
        if (selection->tableOnly && (m_selection.hasCellSelection() || m_cursor.hasComplexSelection()) && !m_selection.hasFlow()) {
            const auto cells = m_selection.cellRange();
            m_selection.clearFlow();
            m_cursor.setPosition(cells.table->lastPosition() + 1);
        } else if (hasSelection()) {
            m_selection.remove();
        }
        PictureObject::registerRenderer(m_document);
        m_cursor.insertFragment(fragment);
        m_cursor.endEditBlock();
        cursorChanged();
    } else if (data && data->hasImage() && !clipboard->image().isNull()) {
        insertPicture(clipboard->image());
    } else {
        insertText(clipboard->text(), true);
    }
}
