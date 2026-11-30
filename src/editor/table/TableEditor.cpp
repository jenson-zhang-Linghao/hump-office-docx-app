#include "editor/table/TableEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "model/table/Table.h"

#include <QTextCursor>
#include <QTextTable>

using namespace Qt::StringLiterals;

TableEditor::TableEditor(QTextCursor &cursor) : m_cursor(cursor)
{
}

bool TableEditor::isValidSize(int rows, int columns)
{
    return rows >= 1 && rows <= MaxRows && columns >= 1 && columns <= MaxColumns;
}

bool TableEditor::canEditCellRange(const QTextTable &table, const QTextCursor &range)
{
    const auto cell = table.cellAt(range.selectionStart());
    if (!cell.isValid() || range.hasComplexSelection() || range.selectionEnd() > cell.lastCursorPosition().position())
        return false;
    if (range.hasSelection()) {
        for (const auto *frame : table.childFrames()) {
            if (range.selectionStart() < frame->lastPosition() + 1 && range.selectionEnd() > frame->firstPosition() - 1)
                return false;
        }
    }
    return true;
}

bool TableEditor::isActive() const
{
    return m_cursor.currentTable() != nullptr;
}

bool TableEditor::canInsert() const
{
    int depth = 0;
    for (auto *frame = m_cursor.currentTable(); frame; frame = qobject_cast<QTextTable *>(frame->parentFrame()))
        ++depth;
    return !m_cursor.isNull() && depth < MaxTableDepth;
}

QTextTable *TableEditor::insert(int rows, int columns)
{
    if (!canInsert() || !isValidSize(rows, columns))
        return nullptr;

    QTextTableFormat tableFormat;
    tableFormat.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    tableFormat.setColumnWidthConstraints(QList<QTextLength>(columns, QTextLength(QTextLength::PercentageLength, 100.0 / columns)));
    tableFormat.setBorderCollapse(true);
    tableFormat.setBorder(0);
    tableFormat.setCellPadding(5);
    tableFormat.setCellSpacing(0);
    QTextTableCellFormat cellFormat;
    cellFormat.setBorder(2.0 / 3.0);
    cellFormat.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    cellFormat.setBorderBrush(QColor(u"#536174"_s));

    m_cursor.beginEditBlock();
    m_cursor.removeSelectedText();
    const auto originalBlock = m_cursor.block();
    auto followingFormat = originalBlock.blockFormat();
    const auto pageBreak = followingFormat.pageBreakPolicy();
    followingFormat.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
    auto *table = m_cursor.insertTable(rows, columns, tableFormat);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column)
            table->cellAt(row, column).setFormat(cellFormat);
    }
    // An empty paragraph with a page break still anchors the table to its page.
    if (originalBlock.text().isEmpty() && pageBreak == QTextFormat::PageBreak_Auto) {
        QTextBlockFormat separator;
        separator.setProperty(DocumentBlock::TableSeparator, true);
        QTextCursor before(originalBlock);
        before.setBlockFormat(separator);
    }
    QTextCursor following(m_cursor.document());
    following.setPosition(table->lastPosition() + 1);
    if (following.block().text().isEmpty())
        followingFormat.setProperty(DocumentBlock::TableSeparator, true);
    following.setBlockFormat(followingFormat);
    m_cursor.endEditBlock();
    return table;
}

bool TableEditor::moveToAdjacentCell(bool backwards)
{
    const auto *table = m_cursor.currentTable();
    if (!table)
        return false;
    if (!m_cursor.movePosition(backwards ? QTextCursor::PreviousCell : QTextCursor::NextCell))
        m_cursor.setPosition(backwards ? table->firstPosition() - 1 : table->lastPosition() + 1);
    return true;
}
