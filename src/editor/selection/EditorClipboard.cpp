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
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

class SelectionMimeData final : public QMimeData
{
public:
    QTextDocumentFragment fragment;
    bool tableOnly = false;
    bool textOnly = false;
};

QImage drawingImage(const Drawing &drawing)
{
    if (!drawing.shape) {
        const auto transform = QTransform().rotate(drawing.rotation)
            .scale(drawing.flipHorizontal ? -1 : 1, drawing.flipVertical ? -1 : 1);
        const auto image = drawing.image.pixels();
        return transform.isIdentity() ? image : image.transformed(transform, Qt::SmoothTransformation);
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
    if (!hasTextSelection())
        return;
    const auto &active = textEditor();
    const auto &caret = active.cursor();
    const auto cells = m_shapeTextEdit ? EditorSelection::CellRange{} : m_selection.cellRange();
    const int start = m_shapeTextEdit ? caret.selectionStart() : m_selection.start();
    const int end = m_shapeTextEdit ? caret.selectionEnd() : m_selection.end();
    bool removedDeletedText = false;
    const auto story = DocumentAdapter::captureSelection(active.document(), start, end, cells.table, cells.cells,
                                                          removedDeletedText);
    auto *data = new SelectionMimeData;
    QTextDocument contents;
    contents.setDefaultFont(active.document().defaultFont());
    DocumentAdapter::populateFragment(contents, story);
    data->fragment = QTextDocumentFragment(&contents);
    data->tableOnly = story.blocks.size() == 1 && std::holds_alternative<std::shared_ptr<const Table>>(story.blocks.first());
    data->textOnly = std::ranges::all_of(story.blocks, [](const auto &block) {
        const auto *paragraph = std::get_if<Paragraph>(&block);
        return paragraph && std::ranges::none_of(paragraph->runs, [](const Run &run) { return bool(run.picture); });
    });
    if (const auto picture = m_shapeTextEdit ? PictureRef{} : selectedPicture()) {
        if (const auto image = drawingImage(*picture); !image.isNull())
            data->setImageData(image);
    } else {
        auto text = removedDeletedText ? data->fragment.toPlainText()
            : m_shapeTextEdit ? caret.selection().toPlainText() : m_selection.text();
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
    if (m_shapeTextEdit) {
        if (textBoxHasSelection()) {
            copy();
            auto &cursor = m_shapeTextEdit->cursor();
            if (trackingRevisions())
                removeTrackedText(cursor, {cursor}, cursor.selectionStart());
            else
                cursor.removeSelectedText();
            commitShapeText();
        }
        return;
    }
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
    if (m_shapeTextEdit) {
        auto &cursor = m_shapeTextEdit->cursor();
        const bool rich = selection && selection->textOnly && !selection->fragment.isEmpty();
        const auto text = rich ? QString() : clipboard->text();
        if (!rich && text.isEmpty())
            return;
        const auto format = cursor.charFormat();
        if (trackingRevisions() && cursor.hasSelection())
            removeTrackedText(cursor, {cursor}, cursor.selectionStart());
        const int start = cursor.selectionStart();
        if (rich) {
            cursor.insertFragment(selection->fragment);
            markPastedText(cursor, start);
        } else {
            cursor.insertText(text, trackedInsertionFormat(cursor, format));
        }
        commitShapeText();
        return;
    }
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
        } else {
            removeSelectionForEdit();
        }
        const int start = m_cursor.position();
        PictureObject::registerRenderer(m_document);
        m_cursor.insertFragment(fragment);
        markPastedText(m_cursor, start);
        m_cursor.endEditBlock();
        cursorChanged();
    } else if (data && data->hasImage() && !clipboard->image().isNull()) {
        insertPicture(clipboard->image());
    } else {
        insertText(clipboard->text(), true);
    }
}
