#include "editor/Editor.h"

#include <QTextBlock>

QList<QTextCursor> Editor::paragraphRanges() const
{
    if (!m_cursor.hasSelection())
        return {m_cursor};
    QList<QTextCursor> ranges;
    const int first = m_cursor.selectionStart();
    const int last = m_cursor.selectionEnd();
    for (auto block = m_document.findBlock(first); block.isValid() && block.position() < last; block = block.next()) {
        QTextCursor range(block);
        range.setPosition(qMax(first, block.position()));
        range.setPosition(qMin(last, block.position() + block.length() - 1), QTextCursor::KeepAnchor);
        ranges.append(range);
    }
    return ranges;
}

void Editor::mergeTextFormat(QTextCursor &cursor, const QTextCharFormat &format)
{
    cursor.mergeCharFormat(format);
    if (!cursor.hasSelection() && cursor.block().text().isEmpty())
        cursor.mergeBlockCharFormat(format);
}
