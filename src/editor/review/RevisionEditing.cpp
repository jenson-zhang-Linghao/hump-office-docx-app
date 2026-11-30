#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxFile.h"

#include <QInputMethodEvent>
#include <algorithm>

namespace {

struct InlineSpan
{
    int first;
    int last;
    QTextCharFormat format;
};

QList<InlineSpan> inlineSpans(const QTextCursor &range)
{
    QList<InlineSpan> result;
    if (!range.hasSelection())
        return result;
    const int first = range.selectionStart();
    const int last = range.selectionEnd();
    for (auto block = range.document()->findBlock(first); block.isValid() && block.position() < last; block = block.next()) {
        if (DocumentBlock::isProtected(block))
            continue;
        for (auto item = block.begin(); !item.atEnd(); ++item) {
            const auto piece = item.fragment();
            if (!piece.isValid())
                continue;
            const int start = qMax(first, piece.position());
            const int end = qMin(last, piece.position() + piece.length());
            if (start >= end)
                continue;
            const auto format = piece.charFormat();
            const bool inlineObject = format.objectType() != QTextFormat::NoObject
                && piece.text().contains(QChar::ObjectReplacementCharacter);
            if (!inlineObject && !format.hasProperty(Reference::NoteId) && !format.hasProperty(Reference::Instruction)
                && format.intProperty(InlineTypography::Kind) != int(InlineLayout::Enclosed))
                result.append({start, end, format});
        }
    }
    return result;
}

QTextCursor selected(const QTextCursor &anchor, int first, int last)
{
    auto edit = anchor;
    edit.setPosition(first);
    edit.setPosition(last, QTextCursor::KeepAnchor);
    return edit;
}

}

bool PagedEditor::trackingRevisions() const { return m_file && m_file->trackingRevisions(); }

void PagedEditor::setTrackingRevisions(bool enabled)
{
    finishComposition();
    if (m_file && !m_file->setTrackingRevisions(enabled))
        emit editBlocked();
    m_typingRevision = {};
    emit editorStateChanged();
}

QTextCharFormat PagedEditor::trackedInsertionFormat(const QTextCursor &at, QTextCharFormat format)
{
    format = Reference::textFormat(format);
    format.clearProperty(RevisionMark::Property);
    if (trackingRevisions()) {
        const auto previous = RevisionMark::from(at.charFormat());
        if (at.atBlockStart() || !m_typingRevision.isValid() || m_typingRevision != previous)
            m_typingRevision = m_file->createRevision(RevisionKind::Insertion);
        format.setProperty(RevisionMark::Property, QVariant::fromValue(m_typingRevision));
    }
    return format;
}

void PagedEditor::removeTrackedText(QTextCursor &caret, const QList<QTextCursor> &ranges, int position)
{
    m_typingRevision = {};
    QList<InlineSpan> pieces;
    for (const auto &range : ranges)
        pieces.append(inlineSpans(range));
    auto destination = caret;
    destination.setPosition(position);
    auto edit = caret;
    RevisionMark mark;
    for (auto it = pieces.crbegin(); it != pieces.crend(); ++it) {
        const auto existing = RevisionMark::from(it->format);
        if (existing.isDeletion())
            continue;
        edit.setPosition(it->first);
        edit.setPosition(it->last, QTextCursor::KeepAnchor);
        if (existing.isValid()) {
            edit.removeSelectedText();
        } else {
            if (!mark.isValid())
                mark = m_file->createRevision(RevisionKind::Deletion);
            QTextCharFormat changes;
            changes.setProperty(RevisionMark::Property, QVariant::fromValue(mark));
            edit.mergeCharFormat(changes);
        }
    }
    caret = destination;
}

void PagedEditor::replaceTrackedText(QTextCursor &caret, const QString &text)
{
    if (caret.selectedText() == text) {
        caret.setPosition(caret.selectionEnd());
        return;
    }
    auto first = caret;
    first.setPosition(qMin(caret.selectionStart() + 1, caret.selectionEnd()));
    auto format = PictureObject::textFormat(first.charFormat());
    caret.beginEditBlock();
    removeTrackedText(caret, {caret}, caret.selectionStart());
    if (!text.isEmpty())
        caret.insertText(text, trackedInsertionFormat(caret, format));
    caret.endEditBlock();
}

void PagedEditor::commitTrackedText(QTextCursor &caret, const QInputMethodEvent &event)
{
    const int first = caret.selectionStart();
    const int last = caret.selectionEnd();
    const int length = last - first;
    const int limit = caret.document()->characterCount() - 1 - length;
    const int start = qBound(0, first + event.replacementStart(), limit);
    const int end = qBound(start, start + event.replacementLength(), limit);
    const int originalStart = start > first ? start + length : start;
    const int originalEnd = end >= first ? end + length : end;
    QList<QTextCursor> ranges;
    if (length > 0 && originalStart <= last && originalEnd >= first) {
        ranges.append(selected(caret, qMin(originalStart, first), qMax(originalEnd, last)));
    } else {
        if (length > 0)
            ranges.append(caret);
        if (originalEnd > originalStart)
            ranges.append(selected(caret, originalStart, originalEnd));
        std::ranges::sort(ranges, {}, &QTextCursor::selectionStart);
    }
    const auto format = PictureObject::textFormat(caret.charFormat());
    caret.beginEditBlock();
    if (!ranges.isEmpty())
        removeTrackedText(caret, ranges, originalStart);
    else
        caret.setPosition(originalStart);
    if (!event.commitString().isEmpty())
        caret.insertText(event.commitString(), trackedInsertionFormat(caret, format));
    caret.endEditBlock();
}

void PagedEditor::removeSelectionForEdit()
{
    if (!hasSelection())
        return;
    if (trackingRevisions() && !selectedPicture()) {
        const auto ranges = m_selection.textRanges();
        const int start = ranges.isEmpty() ? m_selection.start() : ranges.first().selectionStart();
        removeTrackedText(m_cursor, ranges, start);
        m_selection.clearFlow();
    } else {
        m_selection.remove();
    }
}

bool PagedEditor::containsDeletedText(const QTextCursor &range) const
{
    if (!m_file || !m_file->hasRevisionMarks())
        return false;
    return std::ranges::any_of(inlineSpans(range), [](const InlineSpan &piece) {
        return RevisionMark::from(piece.format).isDeletion();
    });
}

void PagedEditor::markPastedText(QTextCursor &caret, int start)
{
    if (!trackingRevisions() || start >= caret.position())
        return;
    const auto range = selected(caret, start, caret.position());
    const auto spans = inlineSpans(range);
    if (spans.isEmpty())
        return;
    QTextCharFormat mark;
    mark.setProperty(RevisionMark::Property, QVariant::fromValue(m_file->createRevision(RevisionKind::Insertion)));
    for (const auto &piece : spans) {
        auto edit = selected(caret, piece.first, piece.last);
        edit.mergeCharFormat(mark);
    }
    m_typingRevision = {};
}

void PagedEditor::deleteTrackedCharacter(QTextCursor &caret, QTextCursor::MoveOperation direction)
{
    const bool backward = direction == QTextCursor::PreviousWord || direction == QTextCursor::PreviousCharacter;
    const auto step = backward ? QTextCursor::PreviousCharacter : QTextCursor::NextCharacter;
    auto target = caret;
    for (;;) {
        auto probe = target;
        if (!probe.movePosition(step, QTextCursor::KeepAnchor))
            return;
        if (!containsDeletedText(probe))
            break;
        target.setPosition(probe.position());
    }
    if (!target.movePosition(direction, QTextCursor::KeepAnchor) || target.selectedText().isEmpty())
        return;
    if (caret.document() == &m_document && !ensureEditable(target))
        return;
    const auto spans = inlineSpans(target);
    const int destination = backward ? target.selectionStart() : target.selectionEnd();
    if (spans.isEmpty()) {
        target.removeSelectedText();
        caret = target;
    } else {
        removeTrackedText(caret, {target}, destination);
    }
}

void PagedEditor::updateRevisionRanges() const
{
    if (m_indexedRevision == m_document.revision())
        return;
    m_indexedRevision = m_document.revision();
    m_reviewRevisions.clear();
    if (!m_file || !m_file->hasRevisionMarks())
        return;
    const auto append = [this](int drawing, int start, int end, const QTextCharFormat &format) {
        const auto mark = RevisionMark::from(format);
        if (!mark.isValid() || start >= end)
            return;
        if (!m_reviewRevisions.isEmpty()) {
            auto &last = m_reviewRevisions.last();
            if (last.drawing == drawing && last.mark == mark && last.end == start) {
                last.end = end;
                return;
            }
        }
        m_reviewRevisions.append({drawing, start, end, mark});
    };
    for (auto block = m_document.firstBlock(); block.isValid(); block = block.next()) {
        if (DocumentBlock::isProtected(block))
            continue;
        for (auto item = block.begin(); !item.atEnd(); ++item) {
            const auto piece = item.fragment();
            const auto format = piece.charFormat();
            const auto picture = PictureObject::fromFormat(format);
            if (!picture) {
                append(-1, piece.position(), piece.position() + piece.length(), format);
                continue;
            }
            if (!picture->shape || !picture->shape->text || !picture->shape->text->editable)
                continue;
            for (int drawing = piece.position(); drawing < piece.position() + piece.length(); ++drawing) {
                int offset = 0;
                for (const auto &paragraph : picture->shape->text->paragraphs) {
                    for (const auto &run : paragraph.runs) {
                        append(drawing, offset, offset + int(run.text.size()), run.format);
                        offset += int(run.text.size());
                    }
                    ++offset;
                }
            }
        }
    }
}

bool PagedEditor::hasTextRevisions() const
{
    updateRevisionRanges();
    return !m_reviewRevisions.isEmpty();
}

QList<PagedEditor::RevisionRange> PagedEditor::selectedRevisions() const
{
    updateRevisionRanges();
    if (m_reviewRevisions.isEmpty())
        return {};
    const int drawing = m_shapeTextEdit ? m_shapeTextEdit->position : -1;
    const auto &cursor = textEditor().cursor();
    const bool selection = hasTextSelection();
    const auto ranges = drawing < 0 && (m_selection.hasFlow() || m_selection.hasCellSelection()
                                      || m_cursor.hasComplexSelection())
        ? m_selection.textRanges() : QList<QTextCursor>{cursor};
    QList<RevisionRange> result;
    for (const auto &revision : m_reviewRevisions) {
        if (revision.drawing != drawing)
            continue;
        for (const auto &range : ranges) {
            if (selection ? revision.start < range.selectionEnd() && revision.end > range.selectionStart()
                          : revision.start <= range.position() && revision.end >= range.position()) {
                result.append(revision);
                break;
            }
        }
    }
    if (!selection && result.size() > 1)
        return {result.last()};
    return result;
}

bool PagedEditor::canResolveRevision() const
{
    return !selectedRevisions().isEmpty();
}

void PagedEditor::selectRevision(const RevisionRange &range)
{
    if (range.drawing < 0) {
        jumpToText(range.start, range.end);
    } else {
        startShapeTextEditing(range.drawing);
        if (m_shapeTextEdit) {
            auto &cursor = m_shapeTextEdit->cursor();
            cursor.setPosition(range.start);
            cursor.setPosition(range.end, QTextCursor::KeepAnchor);
            revealCursor();
            shapeTextCursorChanged();
        }
    }
}

void PagedEditor::navigateRevision(int direction)
{
    finishComposition();
    updateRevisionRanges();
    if (m_reviewRevisions.isEmpty())
        return;
    const int drawing = m_shapeTextEdit ? m_shapeTextEdit->position : -1;
    const auto &cursor = textEditor().cursor();
    const int position = direction > 0 ? cursor.selectionEnd() : cursor.selectionStart();
    const auto after = [&](const RevisionRange &entry) {
        if (entry.drawing == drawing)
            return direction > 0 ? entry.start >= position : entry.end <= position;
        const int anchor = entry.drawing < 0 ? entry.start : entry.drawing;
        const int current = drawing < 0 ? position : drawing;
        return direction > 0 ? anchor >= current : anchor <= current;
    };
    const auto next = [&](auto begin, auto end) -> RevisionRange {
        const auto found = std::find_if(begin, end, after);
        return found == end ? *begin : *found;
    };
    const auto target = direction > 0 ? next(m_reviewRevisions.cbegin(), m_reviewRevisions.cend())
                                      : next(m_reviewRevisions.crbegin(), m_reviewRevisions.crend());
    selectRevision(target);
}

void PagedEditor::resolveRevision(bool accept)
{
    finishComposition();
    const auto ranges = selectedRevisions();
    if (ranges.isEmpty())
        return;
    auto &cursor = textEditor().cursor();
    auto edit = cursor;
    edit.beginEditBlock();
    for (auto it = ranges.crbegin(); it != ranges.crend(); ++it) {
        if (it->mark.isDeletion() == accept) {
            edit.setPosition(it->start);
            edit.setPosition(it->end, QTextCursor::KeepAnchor);
            edit.removeSelectedText();
        } else {
            const auto pieces = inlineSpans(selected(cursor, it->start, it->end));
            for (const auto &piece : pieces) {
                auto format = piece.format;
                format.clearProperty(RevisionMark::Property);
                edit.setPosition(piece.first);
                edit.setPosition(piece.last, QTextCursor::KeepAnchor);
                edit.setCharFormat(format);
            }
        }
    }
    edit.endEditBlock();
    m_typingRevision = {};
    m_selection.clearFlow();
    cursor.setPosition(ranges.first().start);
    textFormattingChanged();
}
