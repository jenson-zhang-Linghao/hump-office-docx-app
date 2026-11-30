#include "layout/DocumentLayout.h"

#include <QAbstractTextDocumentLayout>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <limits>

std::optional<DocumentLayout::TableResizeGuide> DocumentLayout::tableResizeGuideAt(
    int pageIndex, QPointF position, qreal tolerance) const
{
    ensurePages();
    if (pageIndex < 0 || pageIndex >= m_pages.size())
        return {};
    const auto &page = m_pages.at(pageIndex);
    if (!page.hasBody() || position.y() < page.body.top() - tolerance || position.y() > page.body.bottom() + tolerance)
        return {};

    const auto &group = m_groups.at(page.group);
    auto *layout = group.document(m_body).documentLayout();
    const qreal height = page.paper.height();
    const QPointF offset(page.horizontalShift, -page.localPage * height);
    const QPointF point = position - offset;
    const qreal top = page.body.top() - offset.y();
    const qreal bottom = page.body.bottom() - offset.y();
    std::optional<TableResizeGuide> best;
    qreal distance = tolerance;

    for (const auto &entry : group.editableTables) {
        if (point.y() < entry.resizeBounds.top() - tolerance || point.y() > entry.resizeBounds.bottom() + tolerance)
            continue;
        const auto &table = *entry.table;
        if (!entry.resizeGrid) {
            auto &grid = entry.resizeGrid.emplace();
            const auto tableFormat = table.format();
            const qreal padding = tableFormat.cellPadding();
            const auto pad = [padding](const QTextTableCellFormat &format, int property) {
                return format.hasProperty(property) ? format.doubleProperty(property) : padding;
            };
            const auto firstCell = table.cellAt(0, 0);
            const auto firstFormat = firstCell.format().toTableCellFormat();
            const auto firstBlock = firstCell.firstCursorPosition().block();
            const auto firstOrigin = layout->blockBoundingRect(firstBlock).topLeft() - firstBlock.layout()->position();
            grid.columns.append(firstOrigin.x() - m_geometry.documentLength(
                pad(firstFormat, QTextFormat::TableCellLeftPadding) + firstFormat.leftBorder() / 2));
            for (const auto &column : tableFormat.columnWidthConstraints())
                grid.columns.append(grid.columns.last() + m_geometry.documentLength(column.rawValue()));

            grid.rowTops.fill(std::numeric_limits<qreal>::infinity(), table.rows());
            grid.rowBottoms.fill(0, table.rows());
            grid.rowResizable.fill(false, table.rows());
            for (int row = 0; row < table.rows(); ++row) {
                for (int column = 0; column < table.columns(); ++column) {
                    const auto cell = table.cellAt(row, column);
                    if (cell.row() != row || cell.column() != column)
                        continue;
                    const auto format = cell.format().toTableCellFormat();
                    const auto first = cell.firstCursorPosition().block();
                    const auto last = cell.lastCursorPosition().block();
                    const qreal start = layout->blockBoundingRect(first).top() - first.layout()->position().y()
                        - m_geometry.documentLength(pad(format, QTextFormat::TableCellTopPadding) + format.topBorder() / 2);
                    const qreal end = layout->blockBoundingRect(last).bottom()
                        + m_geometry.documentLength(pad(format, QTextFormat::TableCellBottomPadding) + format.bottomBorder() / 2);
                    grid.rowTops[row] = qMin(grid.rowTops.at(row), start);
                    const int lastRow = row + cell.rowSpan() - 1;
                    grid.rowBottoms[lastRow] = qMax(grid.rowBottoms.at(lastRow), end);
                    grid.rowResizable[row] = grid.rowResizable.at(row) || cell.rowSpan() == 1;
                }
            }
        }

        const auto &grid = *entry.resizeGrid;
        const int columns = table.columns();
        if (grid.columns.size() != columns + 1 || point.x() < grid.columns.first() - tolerance
            || point.x() > grid.columns.last() + tolerance)
            continue;
        const auto consider = [&](TableResizeEdge edge, int index, const QLineF &line, qreal rowHeight = 0) {
            const bool horizontal = edge == TableResizeEdge::Row;
            const qreal delta = horizontal ? qAbs(line.y1() - point.y()) : qAbs(line.x1() - point.x());
            if (delta > distance || (best && qFuzzyCompare(1 + delta, 1 + distance)
                                     && (horizontal || best->edge != TableResizeEdge::Row)))
                return;
            distance = delta;
            best = TableResizeGuide{edge, entry.position, index, pageIndex, line.translated(offset), rowHeight};
        };

        const auto column = qBound(0, int(std::upper_bound(grid.columns.cbegin(), grid.columns.cend(), point.x())
                                             - grid.columns.cbegin() - 1), columns - 1);
        const auto format = table.format();
        const int repeatedRows = page.localPage > qFloor(grid.rowTops.first() / height) ? format.headerRowCount() : 0;
        const qreal headerOffset = top + m_geometry.documentLength(format.topMargin()) - grid.rowTops.first();
        const qreal fragmentTop = qMax(top, grid.rowTops.first() + (repeatedRows > 0 ? headerOffset : 0));
        const qreal fragmentBottom = qMin(bottom, grid.rowBottoms.last());
        for (int row = 0; row < table.rows(); ++row) {
            const auto contentEnd = grid.rowBottoms.at(row);
            const auto next = grid.rowTops.value(row + 1, std::numeric_limits<qreal>::infinity());
            const bool pageCut = qIsFinite(next) && qFloor(contentEnd / height) != qFloor(next / height);
            const bool repeated = row < repeatedRows;
            const qreal yOffset = repeated ? headerOffset : 0;
            const auto rowTop = grid.rowTops.at(row) + yOffset;
            const auto rowBottom = (qIsFinite(next) && (!repeated || !pageCut) ? next : contentEnd) + yOffset;
            const auto visibleTop = qMax(top, rowTop);
            const auto visibleBottom = qMin(bottom, rowBottom);
            if (visibleTop >= visibleBottom || point.y() < visibleTop - tolerance || point.y() > visibleBottom + tolerance)
                continue;
            for (int edge = 0; edge <= columns; ++edge) {
                if (edge > 0 && edge < columns && table.cellAt(row, edge - 1) == table.cellAt(row, edge))
                    continue;
                const auto x = grid.columns.at(edge);
                consider(edge == 0 ? TableResizeEdge::Left : TableResizeEdge::Column, qMax(0, edge - 1),
                         QLineF(x, fragmentTop, x, fragmentBottom));
            }

            // A page-cut line only closes a fragment. Resize at actual row ends.
            if (!grid.rowResizable.at(row) || rowBottom < top || rowBottom > bottom
                || (pageCut && !repeated))
                continue;
            const auto cell = table.cellAt(row, column);
            if (cell.row() + cell.rowSpan() - 1 != row)
                continue;
            const auto size = qFloor(rowTop / height) == qFloor(rowBottom / height) ? rowBottom - rowTop : 0;
            consider(TableResizeEdge::Row, row, QLineF(grid.columns.first(), rowBottom, grid.columns.last(), rowBottom), size);
        }
    }
    return best;
}
