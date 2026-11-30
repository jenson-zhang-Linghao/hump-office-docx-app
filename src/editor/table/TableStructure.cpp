#include "editor/table/TableEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "model/table/CellBorders.h"
#include "model/table/Table.h"

#include <QTextTable>
#include <algorithm>
#include <numeric>

namespace {

QRect cellBox(const QTextTableCell &cell)
{
    return QRect(cell.column(), cell.row(), cell.columnSpan(), cell.rowSpan());
}

QTextTableCellFormat newCellFormat(const QTextTableCell &nearby)
{
    auto format = nearby.format().toTableCellFormat();
    for (const int key : {TableSourceRow, TableSourceCell, TableCellMinimumHeight, TableCellHeightRule, CellBorders::Edited,
                         int(QTextFormat::TableCellRowSpan), int(QTextFormat::TableCellColumnSpan)})
        format.clearProperty(key);
    return format;
}

void resizeColumns(QTextTable &table, QList<QTextLength> widths, int index, int removed, bool insert)
{
    const auto oldColumns = table.columns() + removed - int(insert);
    if (widths.size() != oldColumns)
        widths.fill(QTextLength(QTextLength::PercentageLength, 100.0 / oldColumns), oldColumns);
    if (insert)
        widths.insert(index, widths.at(qMin(index, int(widths.size()) - 1)));
    else
        widths.remove(index, removed);
    qreal total = 0;
    for (const auto &width : widths)
        total += qMax(0.001, width.rawValue());
    for (auto &width : widths)
        width = QTextLength(QTextLength::PercentageLength, 100.0 * qMax(0.001, width.rawValue()) / total);
    auto format = table.format();
    format.setColumnWidthConstraints(widths);
    table.setFormat(format);
}

}

bool TableEditor::canChange(const QTextTable &table, QRect rectangle, TableEdit command)
{
    if (rectangle.isEmpty() || !QRect(0, 0, table.columns(), table.rows()).contains(rectangle))
        return false;
    switch (command) {
    case TableEdit::RowAbove: case TableEdit::RowBelow:
        return table.rows() < MaxTableCells / table.columns();
    case TableEdit::ColumnLeft: case TableEdit::ColumnRight:
        return table.columns() < MaxTableColumns && table.columns() < MaxTableCells / table.rows();
    case TableEdit::DeleteRows: return rectangle.height() < table.rows();
    case TableEdit::DeleteColumns: return rectangle.width() < table.columns();
    case TableEdit::Split: {
        const auto cell = table.cellAt(rectangle.top(), rectangle.left());
        return cellBox(cell).contains(rectangle) && (cell.rowSpan() > 1 || cell.columnSpan() > 1);
    }
    case TableEdit::Merge:
        if (rectangle.width() == 1 && rectangle.height() == 1)
            return false;
        if (rectangle.top() < table.format().headerRowCount() && rectangle.bottom() >= table.format().headerRowCount())
            return false;
        if (cellBox(table.cellAt(rectangle.top(), rectangle.left())) == rectangle)
            return false;
        for (int row = rectangle.top(); row <= rectangle.bottom(); ++row)
            for (int col = rectangle.left(); col <= rectangle.right(); ++col)
                if (!rectangle.contains(cellBox(table.cellAt(row, col))))
                    return false;
        return true;
    }
    return false;
}

void TableEditor::change(QTextTable &table, QRect rectangle, TableEdit command)
{
    auto format = table.format();
    int headers = format.headerRowCount();
    if (command == TableEdit::RowAbove || command == TableEdit::RowBelow) {
        const int row = command == TableEdit::RowAbove ? rectangle.top() : rectangle.bottom() + 1;
        table.insertRows(row, 1);
        const int near = row == 0 ? row + 1 : row - 1;
        for (int column = 0; column < table.columns(); ++column) {
            auto cell = table.cellAt(row, column);
            if (cell.row() == row && cell.column() == column)
                cell.setFormat(newCellFormat(table.cellAt(near, column)));
        }
        if (row < headers)
            ++headers;
    } else if (command == TableEdit::ColumnLeft || command == TableEdit::ColumnRight) {
        const int column = command == TableEdit::ColumnLeft ? rectangle.left() : rectangle.right() + 1;
        table.insertColumns(column, 1);
        const int near = column == 0 ? column + 1 : column - 1;
        for (int row = 0; row < table.rows(); ++row) {
            auto cell = table.cellAt(row, column);
            if (cell.row() == row && cell.column() == column)
                cell.setFormat(newCellFormat(table.cellAt(row, near)));
        }
        resizeColumns(table, format.columnWidthConstraints(), column, 0, true);
    } else if (command == TableEdit::DeleteRows) {
        const int removedHeaders = qMax(0, qMin(headers, rectangle.bottom() + 1) - rectangle.top());
        headers -= removedHeaders;
        table.removeRows(rectangle.top(), rectangle.height());
    } else if (command == TableEdit::DeleteColumns) {
        table.removeColumns(rectangle.left(), rectangle.width());
        resizeColumns(table, format.columnWidthConstraints(), rectangle.left(), rectangle.width(), false);
    } else if (command == TableEdit::Merge) {
        table.mergeCells(rectangle.top(), rectangle.left(), rectangle.height(), rectangle.width());
    } else {
        const auto old = table.cellAt(rectangle.top(), rectangle.left());
        const auto box = cellBox(old);
        const auto copy = newCellFormat(old);
        table.splitCell(box.top(), box.left(), 1, 1);
        for (int row = box.top(); row <= box.bottom(); ++row)
            for (int col = box.left(); col <= box.right(); ++col)
                if (row != box.top() || col != box.left())
                    table.cellAt(row, col).setFormat(copy);
    }
    format = table.format();
    format.setHeaderRowCount(qMin(headers, table.rows()));
    format.setProperty(TableStructureChanged, true);
    table.setFormat(format);
}

bool TableEditor::splitInto(QTextTable &table, QRect rectangle, int rows, int columns, QList<qreal> widths)
{
    if (rectangle.isEmpty() || rows < 1 || rows > 12 || columns < 1 || columns > 12 || rows * columns == 1)
        return false;
    const auto target = table.cellAt(rectangle.top(), rectangle.left());
    if (!target.isValid())
        return false;
    const auto source = cellBox(target);
    if (!source.contains(rectangle))
        return false;
    const int extraRows = qMax(0, rows - source.height());
    const int extraColumns = qMax(0, columns - source.width());
    const int rowIndex = source.bottom() + 1;
    const int columnIndex = source.right() + 1;
    const int newColumns = table.columns() + extraColumns;
    const int newRows = table.rows() + extraRows;
    if (newColumns > MaxTableColumns || newRows > MaxTableCells / newColumns || widths.size() != table.columns())
        return false;

    QList<QRect> neighbours;
    if (extraRows || extraColumns) {
        const auto expand = [](int value, int index, int extra) { return value >= index ? value + extra : value; };
        for (int row = 0; row < table.rows(); ++row) {
            for (int col = 0; col < table.columns(); ++col) {
                const auto cell = table.cellAt(row, col);
                if (cell.row() != row || cell.column() != col || cell == target)
                    continue;
                const auto box = cellBox(cell);
                const int left = expand(box.left(), columnIndex, extraColumns);
                const int right = expand(box.right() + 1, columnIndex, extraColumns);
                const int top = expand(box.top(), rowIndex, extraRows);
                const int bottom = expand(box.bottom() + 1, rowIndex, extraRows);
                if ((right - left != box.width() || bottom - top != box.height()) && (right - left > 1 || bottom - top > 1))
                    neighbours.append(QRect(left, top, right - left, bottom - top));
            }
        }
    }

    const int headerRows = table.format().headerRowCount();
    const auto defaults = newCellFormat(target);
    if (source.height() > 1 || source.width() > 1)
        table.splitCell(source.top(), source.left(), 1, 1);
    if (extraRows)
        table.insertRows(rowIndex, extraRows);
    if (extraColumns)
        table.insertColumns(columnIndex, extraColumns);
    for (const auto &box : neighbours)
        table.mergeCells(box.top(), box.left(), box.height(), box.width());

    const int width = source.width() + extraColumns;
    const int height = source.height() + extraRows;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < columns; ++col) {
            const int top = source.top() + row * height / rows;
            const int left = source.left() + col * width / columns;
            const int spanRows = (row + 1) * height / rows - row * height / rows;
            const int spanColumns = (col + 1) * width / columns - col * width / columns;
            if (spanRows > 1 || spanColumns > 1)
                table.mergeCells(top, left, spanRows, spanColumns);
            if (row || col)
                table.cellAt(top, left).setFormat(defaults);
        }
    }

    auto format = table.format();
    format.setProperty(TableStructureChanged, true);
    format.setHeaderRowCount(headerRows + (rowIndex <= headerRows ? extraRows : 0));
    if (extraColumns) {
        const auto first = widths.cbegin() + source.left();
        const auto equal = std::accumulate(first, first + source.width(), 0.0) / width;
        widths.remove(source.left(), source.width());
        for (int i = 0; i < width; ++i)
            widths.insert(source.left(), equal);
        QList<QTextLength> constraints;
        for (const auto length : widths)
            constraints.append(QTextLength(QTextLength::FixedLength, length));
        format.setColumnWidthConstraints(constraints);
        format.setProperty(TableMetricEdits, format.intProperty(TableMetricEdits) | TableMetrics::Columns);
    }
    table.setFormat(format);
    return true;
}
