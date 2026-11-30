#include "io/docx/table/DocxTable.h"
#include "io/docx/DocxXml.h"

#include <algorithm>

namespace Docx {

std::optional<TableGrid> tableGrid(const Table &table)
{
    if (table.isEmpty())
        return {};
    TableGrid rows(table.rows.size());
    for (qsizetype row = 0; row < table.rows.size(); ++row) {
        const auto &cells = table.rows.at(row).cells;
        for (qsizetype index = 0; index < cells.size(); ++index) {
            const auto &cell = cells.at(index);
            if (cell.column < 0 || cell.columnSpan < 1 || cell.columnSpan > table.columns.size() - cell.column
                || cell.rowSpan < 1 || cell.rowSpan > table.rows.size() - row)
                return {};
            for (int span = 0; span < cell.rowSpan; ++span)
                rows[row + span].append({row, index});
        }
    }

    const auto anchor = [&](const TableGridCell &entry) -> const TableCell & {
        return table.rows.at(entry.row).cells.at(entry.index);
    };
    for (auto &row : rows) {
        std::ranges::sort(row, {}, [&](const TableGridCell &entry) { return anchor(entry).column; });
        int column = 0;
        for (const auto &entry : row) {
            const auto &cell = anchor(entry);
            if (cell.column != column)
                return {};
            column += cell.columnSpan;
        }
        if (column != table.columns.size())
            return {};
    }
    return rows;
}

bool matchesGridCell(const QDomElement &element, const TableCell &cell, bool continuation)
{
    const auto properties = child(element, u"tcPr");
    if (!child(properties, u"hMerge").isNull()
        || qMax(1, integer(child(properties, u"gridSpan"), u"val", 1)) != cell.columnSpan)
        return false;

    const auto merge = child(properties, u"vMerge");
    const auto type = attr(merge, u"val");
    if (continuation)
        return !merge.isNull() && (type.isEmpty() || type == u"continue");
    return type == u"restart" || (cell.rowSpan == 1 && merge.isNull());
}

}
