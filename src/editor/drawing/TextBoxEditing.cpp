#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"

#include <QApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QTextDocumentFragment>

Editor &PagedEditor::textEditor()
{
    return m_shapeTextEdit ? static_cast<Editor &>(*m_shapeTextEdit) : static_cast<Editor &>(*this);
}

const Editor &PagedEditor::textEditor() const
{
    return m_shapeTextEdit ? static_cast<const Editor &>(*m_shapeTextEdit) : static_cast<const Editor &>(*this);
}

bool PagedEditor::hasTextSelection() const
{
    return m_shapeTextEdit ? m_shapeTextEdit->cursor().hasSelection() : hasSelection();
}

void PagedEditor::textFormattingChanged()
{
    if (m_shapeTextEdit)
        commitShapeText();
    else
        cursorChanged();
}

bool PagedEditor::isEditingTextBox() const
{
    return bool(m_shapeTextEdit);
}

bool PagedEditor::textBoxHasSelection() const
{
    return m_shapeTextEdit && m_shapeTextEdit->cursor().hasSelection();
}

void PagedEditor::startShapeTextEditing(int position, std::optional<QPointF> point)
{
    const auto cursor = drawingCursor(position);
    const auto drawing = PictureObject::fromFormat(cursor.charFormat());
    if (!drawing || !drawing->shape || !editableRange(cursor) || drawing->shape->preset == ShapePreset::Line
        || (drawing->shape->text && !drawing->shape->text->editable))
        return;
    finishComposition();
    selectPicture(position);
    if (!canCut())
        return;
    if (!m_shapeTextEdit || m_shapeTextEdit->position != position) {
        m_shapeTextEdit = std::make_unique<ShapeTextEditor>(position, m_document.defaultFont());
        auto &edit = *m_shapeTextEdit;
        edit.load(drawing->shape->text ? drawing->shape->text->paragraphs : ShapeText{}.paragraphs);
        edit.cursor().movePosition(QTextCursor::End);
        if (edit.document().isEmpty() && edit.cursor().charFormat().fontPointSize() <= 0) {
            auto format = edit.cursor().charFormat();
            format.setFont(format.font().resolve(m_document.defaultFont()));
            edit.cursor().setCharFormat(format);
        }
    }
    m_pictureDrag.reset();
    m_pictureScroll.stop();
    m_selecting = false;
    setFocus();
    if (point) {
        if (const auto location = selectedPictureLocation()) {
            const auto transform = ShapeTextLayout::drawingTransform(location->rect, drawing->rotation,
                drawing->flipHorizontal, drawing->flipVertical);
            const auto local = transform.inverted().map((*point - pageOrigin(location->page)) / scale());
            const ShapeTextLayout layout(drawing->shape->preset, textWithPreedit(), location->rect, ShapeTextLayout::font());
            m_shapeTextEdit->cursor().setPosition(layout.positionAt(local));
        }
    }
    cursorChanged();
}

void PagedEditor::editSelectedTextBox()
{
    if (selectedShape())
        startShapeTextEditing(m_selection.start());
}

void PagedEditor::endShapeTextEditing()
{
    if (!m_shapeTextEdit)
        return;
    m_shapeTextEdit.reset();
    viewport()->update();
    QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
}

void PagedEditor::syncShapeTextEditing()
{
    if (!m_shapeTextEdit)
        return;
    const auto drawing = selectedPicture();
    if (m_selection.start() != m_shapeTextEdit->position || !drawing || !drawing->shape || !canCut()
        || drawing->shape->preset == ShapePreset::Line || (drawing->shape->text && !drawing->shape->text->editable)) {
        endShapeTextEditing();
        return;
    }
    auto &edit = *m_shapeTextEdit;
    const auto paragraphs = drawing->shape->text ? drawing->shape->text->paragraphs : ShapeText{}.paragraphs;
    if (paragraphs != edit.savedParagraphs) {
        const int position = edit.cursor().position();
        const int anchor = edit.cursor().anchor();
        edit.load(paragraphs);
        const int last = edit.document().characterCount() - 1;
        edit.cursor().setPosition(qMin(anchor, last));
        edit.cursor().setPosition(qMin(position, last), QTextCursor::KeepAnchor);
        edit.preedit.clear();
    }
}

ShapeText PagedEditor::textWithPreedit() const
{
    const auto drawing = selectedPicture();
    auto text = drawing && drawing->shape ? drawing->shape->text.value_or(ShapeText{}) : ShapeText{};
    const auto &edit = *m_shapeTextEdit;
    if (!edit.preedit.isEmpty())
        text.paragraphs = edit.paragraphs(edit.preedit);
    return text;
}

std::optional<ShapeGeometry::TextPreview> PagedEditor::shapeTextPreview() const
{
    if (!m_shapeTextEdit)
        return {};
    const auto drawing = selectedPicture();
    if (!drawing || !drawing->shape)
        return {};
    const auto &edit = *m_shapeTextEdit;
    const int start = edit.cursor().selectionStart();
    const bool composing = !edit.preedit.isEmpty();
    const int caret = composing ? start + edit.preeditCursor : edit.cursor().position();
    return ShapeGeometry::TextPreview{&*drawing->shape, textWithPreedit(),
        {start, composing ? start : edit.cursor().selectionEnd(),
         hasFocus() && m_caretVisible && !edit.hidePreeditCursor ? caret : -1,
         composing ? start : -1, int(edit.preedit.size())}};
}

bool PagedEditor::shapeTextAreaAt(const Drawing &drawing, const PictureLocation &location, QPointF point) const
{
    if (!drawing.shape || (drawing.shape->text && !drawing.shape->text->editable))
        return false;
    const auto local = (point - pageOrigin(location.page)) / scale();
    if (!location.clip.isNull() && !location.clip.contains(local))
        return false;
    const auto transform = ShapeTextLayout::drawingTransform(location.rect, drawing.rotation,
        drawing.flipHorizontal, drawing.flipVertical);
    const auto text = drawing.shape->text.value_or(ShapeText{});
    return ShapeGeometry::textRect(drawing.shape->preset, location.rect, text).contains(transform.inverted().map(local))
        && !PictureHandles::onFrame(point, toViewport({location.page, location.rect}), drawing.rotation);
}

bool PagedEditor::placeShapeTextCursor(QPointF point, bool extend)
{
    const auto drawing = selectedPicture();
    if (!m_shapeTextEdit || !drawing || !drawing->shape)
        return false;
    const auto location = selectedPictureLocation();
    if (!location)
        return false;
    const auto transform = ShapeTextLayout::drawingTransform(location->rect, drawing->rotation,
        drawing->flipHorizontal, drawing->flipVertical);
    const auto local = transform.inverted().map((point - pageOrigin(location->page)) / scale());
    const auto text = textWithPreedit();
    if (!m_shapeTextEdit->selecting && !shapeTextAreaAt(*drawing, *location, point))
        return false;
    const ShapeTextLayout layout(drawing->shape->preset, text, location->rect, ShapeTextLayout::font());
    m_shapeTextEdit->cursor().setPosition(layout.positionAt(local), extend ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
    shapeTextCursorChanged();
    return true;
}

void PagedEditor::shapeTextCursorChanged()
{
    m_caretVisible = true;
    if (hasFocus() && QApplication::cursorFlashTime() > 0)
        m_blink.start();
    viewport()->update();
    QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
    emit editorStateChanged();
}

void PagedEditor::commitShapeText()
{
    const auto drawing = selectedPicture();
    if (!m_shapeTextEdit || !drawing || !drawing->shape)
        return;
    const auto contents = m_shapeTextEdit->paragraphs();
    if (contents == m_shapeTextEdit->savedParagraphs) {
        shapeTextCursorChanged();
        return;
    }
    auto changed = std::make_shared<Drawing>(*drawing);
    if (!changed->shape->text)
        changed->shape->text.emplace();
    changed->shape->text->paragraphs = contents;
    m_shapeTextEdit->savedParagraphs = contents;
    replaceSelectedPicture(changed);
}

bool PagedEditor::editShapeTextKey(QKeyEvent &event)
{
    if (!m_shapeTextEdit)
        return false;
    if (event.key() == Qt::Key_Escape) {
        finishComposition();
        endShapeTextEditing();
        cursorChanged(false);
        return true;
    }
    if (event.matches(QKeySequence::Copy)) { copy(); return true; }
    if (event.matches(QKeySequence::Cut)) { cut(); return true; }
    if (event.matches(QKeySequence::Paste)) { paste(); return true; }
    if (event.matches(QKeySequence::SelectAll)) { selectAll(); return true; }
    if (event.matches(QKeySequence::Undo)) { undo(); return true; }
    if (event.matches(QKeySequence::Redo)) { redo(); return true; }

    auto &cursor = m_shapeTextEdit->cursor();
    const auto key = event.key();
    const auto modifiers = event.modifiers();
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Tab
        || key == Qt::Key_Backspace || key == Qt::Key_Delete) {
        finishComposition();
        const bool hadSelection = cursor.hasSelection();
        auto textFormat = cursor.charFormat();
        textFormat.clearProperty(RevisionMark::Property);
        if (trackingRevisions()) {
            if (hadSelection)
                removeTrackedText(cursor, {cursor}, cursor.selectionStart());
            if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
                if (!hadSelection) {
                    const auto word = key == Qt::Key_Backspace ? QKeySequence::DeleteStartOfWord : QKeySequence::DeleteEndOfWord;
                    const auto direction = key == Qt::Key_Backspace
                        ? (event.matches(word) ? QTextCursor::PreviousWord : QTextCursor::PreviousCharacter)
                        : (event.matches(word) ? QTextCursor::NextWord : QTextCursor::NextCharacter);
                    deleteTrackedCharacter(cursor, direction);
                }
            } else if (key == Qt::Key_Tab) {
                cursor.insertText(QString(u'\t'), trackedInsertionFormat(cursor, textFormat));
            } else {
                cursor.insertText(QString(u'\n'), textFormat);
            }
            commitShapeText();
            return true;
        }
        if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
            if (event.matches(key == Qt::Key_Backspace ? QKeySequence::DeleteStartOfWord : QKeySequence::DeleteEndOfWord)
                && !cursor.hasSelection())
                cursor.movePosition(key == Qt::Key_Backspace ? QTextCursor::PreviousWord : QTextCursor::NextWord,
                                    QTextCursor::KeepAnchor);
            if (key == Qt::Key_Backspace)
                cursor.deletePreviousChar();
            else
                cursor.deleteChar();
        } else {
            cursor.insertText(key == Qt::Key_Tab ? QString(u'\t') : QString(u'\n'), textFormat);
        }
        commitShapeText();
        return true;
    }

    if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down
        || key == Qt::Key_Home || key == Qt::Key_End) {
        finishComposition();
        const auto mode = modifiers.testFlag(Qt::ShiftModifier) ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
        const auto text = textWithPreedit();
        const bool vertical = text.direction == TextBoxDirection::Vertical;
        const bool lineEdge = key == Qt::Key_Home || key == Qt::Key_End;
        const bool acrossLines = vertical ? key == Qt::Key_Left || key == Qt::Key_Right : key == Qt::Key_Up || key == Qt::Key_Down;
        const bool backwards = key == Qt::Key_Left || key == Qt::Key_Up || key == Qt::Key_Home;
        if (lineEdge && modifiers.testFlag(Qt::ControlModifier)) {
            cursor.movePosition(backwards ? QTextCursor::Start : QTextCursor::End, mode);
        } else if (lineEdge || acrossLines) {
            if (const auto location = selectedPictureLocation()) {
                const auto drawing = selectedPicture();
                const ShapeTextLayout layout(drawing->shape->preset, text, location->rect, ShapeTextLayout::font());
                const int direction = vertical ? (key == Qt::Key_Right ? -1 : 1) : (backwards ? -1 : 1);
                cursor.setPosition(lineEdge ? layout.lineEdge(cursor.position(), !backwards)
                                             : layout.moveAcrossLines(cursor.position(), direction), mode);
            }
        } else if (mode == QTextCursor::MoveAnchor && cursor.hasSelection()) {
            cursor.setPosition(backwards ? cursor.selectionStart() : cursor.selectionEnd());
        } else {
            const bool word = modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::AltModifier);
            cursor.movePosition(backwards ? (word ? QTextCursor::PreviousWord : QTextCursor::Left)
                                          : (word ? QTextCursor::NextWord : QTextCursor::Right), mode);
        }
        shapeTextCursorChanged();
        return true;
    }

    const auto text = event.text();
    if (!text.isEmpty() && text.front().unicode() >= 0x20 && !modifiers.testFlag(Qt::MetaModifier)
        && (!modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::AltModifier))) {
        const auto format = cursor.charFormat();
        if (trackingRevisions() && cursor.hasSelection())
            removeTrackedText(cursor, {cursor}, cursor.selectionStart());
        cursor.insertText(text, trackedInsertionFormat(cursor, format));
        commitShapeText();
        return true;
    }
    return false;
}

void PagedEditor::shapeTextInputMethod(QInputMethodEvent &event)
{
    auto &edit = *m_shapeTextEdit;
    auto &cursor = edit.cursor();
    const auto commit = event.commitString();
    const bool hasCommit = !commit.isEmpty() || event.replacementLength() > 0;
    if (hasCommit && trackingRevisions()) {
        commitTrackedText(cursor, event);
    } else if (hasCommit) {
        auto format = cursor.charFormat();
        format.clearProperty(RevisionMark::Property);
        cursor.removeSelectedText();
        const int limit = edit.document().characterCount() - 1;
        const int start = qBound(0, cursor.position() + event.replacementStart(), limit);
        cursor.setPosition(start);
        cursor.setPosition(qBound(start, start + event.replacementLength(), limit), QTextCursor::KeepAnchor);
        if (commit.isEmpty())
            cursor.removeSelectedText();
        else
            cursor.insertText(commit, format);
    }
    edit.preedit = event.preeditString();
    edit.preeditCursor = int(edit.preedit.size());
    edit.hidePreeditCursor = false;
    for (const auto &attribute : event.attributes()) {
        if (attribute.type == QInputMethodEvent::Cursor) {
            edit.preeditCursor = qBound(0, attribute.start, int(edit.preedit.size()));
            edit.hidePreeditCursor = attribute.length == 0;
        }
    }
    if (hasCommit)
        commitShapeText();
    else
        shapeTextCursorChanged();
    event.accept();
}

QVariant PagedEditor::shapeTextInputQuery(Qt::InputMethodQuery query) const
{
    const auto &edit = *m_shapeTextEdit;
    switch (query) {
    case Qt::ImEnabled: return true;
    case Qt::ImCursorPosition:
    case Qt::ImAbsolutePosition: return edit.cursor().position();
    case Qt::ImAnchorPosition: return edit.cursor().anchor();
    case Qt::ImCurrentSelection: return edit.cursor().selection().toPlainText();
    case Qt::ImSurroundingText: return edit.document().toPlainText();
    case Qt::ImFont: return edit.cursor().charFormat().font().resolve(edit.document().defaultFont());
    case Qt::ImCursorRectangle:
    case Qt::ImAnchorRectangle: {
        const auto drawing = selectedPicture();
        const auto location = selectedPictureLocation();
        if (!drawing || !location)
            break;
        const ShapeTextLayout layout(drawing->shape->preset, textWithPreedit(), location->rect, ShapeTextLayout::font());
        const int at = query == Qt::ImAnchorRectangle ? edit.cursor().anchor()
            : edit.preedit.isEmpty() ? edit.cursor().position() : edit.cursor().selectionStart() + edit.preeditCursor;
        const auto transform = ShapeTextLayout::drawingTransform(location->rect, drawing->rotation,
            drawing->flipHorizontal, drawing->flipVertical);
        return toViewport({location->page, transform.mapRect(layout.caretRect(at))}).translated(viewport()->pos());
    }
    default:
        break;
    }
    return QAbstractScrollArea::inputMethodQuery(query);
}
