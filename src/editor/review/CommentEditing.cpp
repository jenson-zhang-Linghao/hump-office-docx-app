#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "io/docx/DocxFile.h"

#include <algorithm>

using namespace Qt::StringLiterals;

QTextCursor PagedEditor::commentRange() const
{
    if (!m_file || isEditingTextBox() || selectedPicture() || m_selection.hasFlow() || m_selection.hasCellSelection())
        return {};
    auto range = m_cursor;
    if (!range.hasSelection())
        range.select(QTextCursor::WordUnderCursor);
    return isCommentRange(range) ? range : QTextCursor{};
}

bool PagedEditor::isCommentRange(const QTextCursor &range) const
{
    if (!m_file || range.isNull() || range.document() != &m_document || !range.hasSelection() || !editableRange(range))
        return false;
    const auto text = range.selectedText();
    return !text.trimmed().isEmpty() && !text.contains(QChar::ParagraphSeparator)
        && !text.contains(QChar::ObjectReplacementCharacter);
}

bool PagedEditor::canComment() const
{
    return !commentRange().isNull();
}

bool PagedEditor::addComment(const QString &text)
{
    finishComposition();
    return addComment(text, commentRange());
}

bool PagedEditor::addComment(const QString &text, const QTextCursor &range)
{
    if (!isCommentRange(range))
        return false;
    const int id = m_file->createComment(text.trimmed());
    if (id < 0)
        return false;

    const auto first = range.selectionStart();
    const auto last = range.selectionEnd();
    struct Span { int start; int end; QStringList ids; };
    QList<Span> spans;
    for (auto piece = m_document.findBlock(first).begin(); !piece.atEnd(); ++piece) {
        const auto fragment = piece.fragment();
        const int start = qMax(first, fragment.position());
        const int end = qMin(last, fragment.position() + fragment.length());
        if (start >= end)
            continue;
        auto ids = fragment.charFormat().property(DocumentBlock::CommentIds).toStringList();
        ids.append(QString::number(id));
        spans.append({start, end, ids});
    }
    auto edit = m_cursor;
    edit.beginEditBlock();
    for (const auto &span : spans) {
        QTextCharFormat format;
        format.setProperty(DocumentBlock::CommentIds, span.ids);
        edit.setPosition(span.start);
        edit.setPosition(span.end, QTextCursor::KeepAnchor);
        edit.mergeCharFormat(format);
    }
    edit.endEditBlock();
    endShapeTextEditing();
    m_selection.clearFlow();
    m_cursor = range;
    m_currentComment = id;
    cursorChanged();
    emit commentAdded();
    return true;
}

void PagedEditor::setCommentDraftRange(const QTextCursor &range)
{
    if (range.isNull() && m_commentDraftRange.isNull())
        return;
    if (!range.isNull() && !m_commentDraftRange.isNull()
        && range.selectionStart() == m_commentDraftRange.selectionStart()
        && range.selectionEnd() == m_commentDraftRange.selectionEnd())
        return;
    m_commentDraftRange = range;
    viewport()->update();
}

void PagedEditor::updateCommentRanges() const
{
    if (m_commentDocumentRevision == m_document.revision())
        return;
    m_commentDocumentRevision = m_document.revision();
    m_commentRanges.clear();
    if (!m_file || m_file->commentRecords().isEmpty())
        return;
    for (auto block = m_document.firstBlock(); block.isValid(); block = block.next()) {
        if (DocumentBlock::isProtected(block))
            continue;
        for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
            const auto fragment = piece.fragment();
            for (const auto &id : fragment.charFormat().property(DocumentBlock::CommentIds).toStringList()) {
                const auto found = m_commentRanges.find(id.toInt());
                const int last = fragment.position() + fragment.length();
                if (found == m_commentRanges.end())
                    m_commentRanges.insert(id.toInt(), {fragment.position(), last});
                else
                    found.value().second = last;
            }
        }
    }
}

QList<PagedEditor::CommentEntry> PagedEditor::reviewComments() const
{
    if (!m_file)
        return {};
    updateCommentRanges();
    QList<CommentEntry> entries;
    const auto notes = m_file->commentRecords();
    for (auto it = notes.cbegin(); it != notes.cend(); ++it) {
        const auto range = m_commentRanges.constFind(it.key());
        if (range != m_commentRanges.cend())
            entries.append({it.key(), it.value(), range->first, range->second});
        else if (m_file->isOriginallyUnlocatedComment(it.key()))
            entries.append({it.key(), it.value()});
    }
    std::stable_sort(entries.begin(), entries.end(), [](const CommentEntry &a, const CommentEntry &b) {
        return a.start >= 0 && (b.start < 0 || a.start < b.start);
    });
    return entries;
}

int PagedEditor::currentComment() const
{
    if (m_shapeTextEdit || selectedPicture())
        return -1;
    updateCommentRanges();
    const auto contains = [this](const auto &range) {
        if (hasSelection())
            return range.first < m_selection.end() && range.second > m_selection.start();
        return range.first <= m_cursor.position() && range.second >= m_cursor.position();
    };
    const auto active = m_commentRanges.constFind(m_currentComment);
    if (active != m_commentRanges.cend() && contains(active.value()))
        return active.key();
    for (auto it = m_commentRanges.cbegin(); it != m_commentRanges.cend(); ++it)
        if (contains(it.value()))
            return it.key();
    return -1;
}

void PagedEditor::revealComment(int id)
{
    updateCommentRanges();
    const auto range = m_commentRanges.constFind(id);
    if (range == m_commentRanges.cend())
        return;
    const auto position = range.value();
    m_currentComment = id;
    jumpToText(position.first, position.second);
}

void PagedEditor::navigateComment(int direction)
{
    const auto entries = reviewComments();
    QList<CommentEntry> anchored;
    for (const auto &entry : entries)
        if (entry.start >= 0)
            anchored.append(entry);
    if (anchored.isEmpty())
        return;
    const int current = currentComment();
    const auto it = std::ranges::find(std::as_const(anchored), current, &CommentEntry::id);
    const int count = int(anchored.size());
    if (it != anchored.cend()) {
        revealComment(anchored.at((int(it - anchored.cbegin()) + direction + count) % count).id);
    } else if (direction > 0) {
        const auto next = std::ranges::find_if(anchored, [this](const auto &entry) { return entry.start >= m_cursor.position(); });
        revealComment((next == anchored.cend() ? anchored.first() : *next).id);
    } else {
        const auto previous = std::find_if(anchored.crbegin(), anchored.crend(),
            [this](const auto &entry) { return entry.end <= m_cursor.position(); });
        revealComment((previous == anchored.crend() ? anchored.last() : *previous).id);
    }
}

void PagedEditor::deleteCurrentComment()
{
    finishComposition();
    const int id = currentComment();
    if (id < 0)
        return;
    const auto key = QString::number(id);
    const auto [start, end] = m_commentRanges.value(id);
    struct Span { int first; int last; QTextCharFormat format; };
    QList<Span> spans;
    for (auto block = m_document.findBlock(start); block.isValid() && block.position() < end; block = block.next()) {
        if (DocumentBlock::isProtected(block))
            continue;
        for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
            const auto fragment = piece.fragment();
            auto format = fragment.charFormat();
            auto ids = format.property(DocumentBlock::CommentIds).toStringList();
            if (!ids.removeAll(key))
                continue;
            if (ids.isEmpty())
                format.clearProperty(DocumentBlock::CommentIds);
            else
                format.setProperty(DocumentBlock::CommentIds, ids);
            spans.append({fragment.position(), fragment.position() + fragment.length(), format});
        }
    }
    auto edit = m_cursor;
    edit.beginEditBlock();
    for (const auto &span : spans) {
        edit.setPosition(span.first);
        edit.setPosition(span.last, QTextCursor::KeepAnchor);
        edit.setCharFormat(span.format);
    }
    edit.endEditBlock();
    m_currentComment = -1;
    cursorChanged(false);
}

void PagedEditor::setCommentsVisible(bool visible)
{
    m_layout.setShowComments(visible);
    updateScrollBars();
    emit editorStateChanged();
}

DocumentStatistics PagedEditor::documentStatistics() const
{
    return m_file ? m_file->bodyStatistics(m_document) : DocumentStatistics{};
}
