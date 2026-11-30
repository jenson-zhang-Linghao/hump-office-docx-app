#pragma once

#include <QRect>
#include <QList>

class QTextCursor;
class QTextTable;

enum class TableEdit { RowAbove, RowBelow, ColumnLeft, ColumnRight, DeleteRows, DeleteColumns, Merge, Split };

class TableEditor final
{
public:
    static constexpr int MaxRows = 100;
    static constexpr int MaxColumns = 63;

    explicit TableEditor(QTextCursor &cursor);

    static bool isValidSize(int rows, int columns);
    static bool canChange(const QTextTable &table, QRect rectangle, TableEdit command);
    static void change(QTextTable &table, QRect rectangle, TableEdit command);
    static bool splitInto(QTextTable &table, QRect rectangle, int rows, int columns, QList<qreal> widths);
    static bool canEditCellRange(const QTextTable &table, const QTextCursor &range);

    bool isActive() const;
    bool canInsert() const;
    // The caller validates that the current selection is writable.
    QTextTable *insert(int rows, int columns);
    bool moveToAdjacentCell(bool backwards);

private:
    QTextCursor &m_cursor;
};
