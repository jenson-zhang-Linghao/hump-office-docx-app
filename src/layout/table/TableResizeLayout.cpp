#include "layout/DocumentLayout.h"

#include <QAbstractTextDocumentLayout>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <limits>

const DocumentLayout::LayoutGroup::EditableTable::ResizeGrid &DocumentLayout::tableGrid(
    const LayoutGroup::EditableTable &entry, const QAbstractTextDocumentLayout *layout) const
{
    if (entry.resizeGrid)
        return *entry.resizeGrid;
    const auto &table = *entry.table;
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
    return grid;
}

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

        const auto &grid = tableGrid(entry, layout);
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

int DocumentLayout::positionInWideTable(const Page &page, const LayoutGroup &group, QPointF point) const
{
    const auto *layout = group.document(m_body).documentLayout();
    const qreal pageOrigin = page.localPage * page.paper.height();
    const qreal top = pageOrigin + page.body.top();
    const qreal bottom = page.splitTableBottom > 0 ? page.splitTableBottom : pageOrigin + page.body.bottom();
    if (point.y() < top || point.y() > bottom)
        return -1;
    for (const auto &entry : group.editableTables) {
        if (!entry.preserveFixedWidth || point.y() < entry.resizeBounds.top() || point.y() > entry.resizeBounds.bottom())
            continue;
        const auto &grid = tableGrid(entry, layout);
        if (point.x() < grid.columns.first() || point.x() > grid.columns.last())
            continue;
        const auto &table = *entry.table;
        const auto format = table.format();
        const auto column = qMin(table.columns() - 1, int(std::upper_bound(grid.columns.cbegin(), grid.columns.cend(), point.x())
                                                         - grid.columns.cbegin() - 1));
        const qreal headerOffset = top + m_geometry.documentLength(format.topMargin()) - grid.rowTops.first();
        const int headerRows = grid.rowTops.first() < pageOrigin ? format.headerRowCount() : 0;
        int row = -1;
        qreal rowOffset = 0;
        qreal closestTop = -std::numeric_limits<qreal>::infinity();
        for (int i = 0; i < table.rows(); ++i) {
            const qreal offset = i < headerRows ? headerOffset : 0;
            const auto rowTop = grid.rowTops.at(i) + offset;
            if (qIsFinite(rowTop) && rowTop <= point.y() && rowTop >= closestTop) {
                closestTop = rowTop;
                row = i;
                rowOffset = offset;
            }
        }
        if (row < 0)
            continue;
        const auto cell = table.cellAt(row, column);
        qreal distance = std::numeric_limits<qreal>::infinity();
        int position = -1;
        for (auto it = cell.begin(); !it.atEnd(); ++it) {
            const auto block = it.currentBlock();
            if (!block.isValid())
                continue;
            const auto origin = layout->blockBoundingRect(block).topLeft() + QPointF(0, rowOffset);
            const auto *text = block.layout();
            int low = 0;
            int high = text->lineCount();
            while (low < high) {
                const int middle = low + (high - low) / 2;
                if (origin.y() + text->lineAt(middle).y() <= point.y())
                    low = middle + 1;
                else
                    high = middle;
            }
            for (const int index : {low - 1, low}) {
                if (index < 0 || index >= text->lineCount())
                    continue;
                const auto line = text->lineAt(index);
                const auto bounds = line.rect().translated(origin);
                if (bounds.top() < top - 0.5 || bounds.top() > bottom)
                    continue;
                const qreal delta = std::max({0.0, bounds.top() - point.y(), point.y() - bounds.bottom()});
                if (delta < distance) {
                    distance = delta;
                    position = block.position() + line.xToCursor(point.x() - origin.x());
                }
            }
        }
        if (position >= 0)
            return position;
    }
    return -1;
}
