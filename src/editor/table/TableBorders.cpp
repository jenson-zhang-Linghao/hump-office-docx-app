#include "editor/PagedEditor.h"
#include "model/table/CellBorders.h"
#include "editor/qt/DocumentBlock.h"

#include <QSet>
#include <QTextTable>

void PagedEditor::applyTableBorder(TableBorder mode, const QPen &pen)
{
    finishComposition();
    auto ranges = m_selection.coveredCells();
    if (ranges.isEmpty() && !m_selection.hasFlow()) {
        const auto *table = m_cursor.currentTable();
        const auto cell = table ? table->cellAt(m_cursor) : QTextTableCell{};
        if (cell.isValid())
            ranges.append({table, QRect(cell.column(), cell.row(), cell.columnSpan(), cell.rowSpan())});
    }
    m_cursor.beginEditBlock();
    for (const auto &range : ranges) {
        QList<std::pair<QTextTableCell, int>> cells;
        QSet<int> seen;
        const auto &box = range.cells;
        for (int row = box.top(); row <= box.bottom(); ++row) {
            for (int col = box.left(); col <= box.right(); ++col) {
                const auto cell = range.table->cellAt(row, col);
                if (!cell.isValid() || seen.contains(cell.firstPosition()))
                    continue;
                seen.insert(cell.firstPosition());
                bool editable = true;
                for (auto part = cell.begin(); part != cell.end(); ++part)
                    editable &= !DocumentBlock::isProtected(part.currentBlock());
                if (!editable)
                    continue;
                const bool outside[] = {cell.row() <= box.top(), cell.column() + cell.columnSpan() > box.right(),
                    cell.row() + cell.rowSpan() > box.bottom(), cell.column() <= box.left()};
                int mask = 0;
                for (int edge = 0; edge < 6; ++edge) {
                    const bool outer = edge < 4 && outside[edge];
                    if (mode == TableBorder::None || (mode == TableBorder::All && edge < 4)
                        || (int(mode) == edge && (edge >= 4 || outer))
                        || (mode == TableBorder::Outside && outer)
                        || (edge < 4 && !outer && (mode == TableBorder::Inside
                            || (mode == TableBorder::InsideHorizontal && edge % 2 == 0)
                            || (mode == TableBorder::InsideVertical && edge % 2 == 1))))
                        mask |= 1 << edge;
                }
                if (mask)
                    cells.append({cell, mask});
            }
        }
        bool erase = mode == TableBorder::None;
        if (int(mode) < 6 && !cells.isEmpty()) {
            erase = true;
            for (const auto &[cell, mask] : cells) {
                const auto current = CellBorders::pen(cell.format().toTableCellFormat(), int(mode));
                erase &= current.style() == pen.style() && current.color() == pen.color()
                    && qFuzzyCompare(current.widthF(), pen.widthF());
            }
        }
        for (auto &[cell, mask] : cells) {
            auto format = cell.format().toTableCellFormat();
            for (int edge = 0; edge < 6; ++edge)
                if (mask & (1 << edge))
                    CellBorders::set(format, edge, erase ? QPen(Qt::NoPen) : pen);
            format.setProperty(CellBorders::Edited, format.intProperty(CellBorders::Edited) | mask);
            cell.setFormat(format);
        }
    }
    m_cursor.endEditBlock();
    cursorChanged(false);
}
