#include "layout/DocumentLayout.h"
#include "layout/table/TableLayout.h"
#include "model/table/CellBorders.h"

#include <QAbstractTextDocumentLayout>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <limits>

qreal DocumentLayout::cellContentWidth(int position) const
{
    ensurePages();
    if (m_groups.empty())
        return 0;
    const auto &group = groupAtPosition(position);
    QTextCursor cursor(&group.document(m_body));
    const auto *paragraph = pageParagraphAt(position);
    cursor.setPosition(paragraph ? paragraph->oldProjectedStart : group.project(position));
    const auto *table = cursor.currentTable();
    if (!table)
        return 0;
    const auto cell = table->cellAt(cursor);
    if (!cell.isValid())
        return 0;
    return TableLayout(m_geometry).cellContentWidth(*table, cell);
}

void DocumentLayout::showCellSelection(const QList<CellHighlight> &ranges, const QBrush &background) const
{
    ensurePages(!ranges.isEmpty());
    if (ranges == m_highlightedCells)
        return;
    // Apply the view-only background on the projected table. Qt clips it to
    // actual cell bounds, including rows continued on another page.
    QList<QTextCursor> edits;
    const auto beginEdit = [&](QTextCursor cursor) {
        if (std::ranges::none_of(edits, [&](const QTextCursor &edit) { return edit.document() == cursor.document(); })) {
            cursor.beginEditBlock();
            edits.append(cursor);
        }
    };
    for (auto &[cell, format] : m_cellHighlights) {
        beginEdit(cell.firstCursorPosition());
        cell.setFormat(format);
    }
    m_cellHighlights.clear();
    m_highlightedCells = ranges;
    for (const auto &[tablePosition, cells] : ranges) {
        const auto &group = groupAtPosition(tablePosition);
        if (!group.layout)
            continue;
        QTextCursor edit(group.layout.get());
        edit.setPosition(group.project(tablePosition));
        const auto *table = edit.currentTable();
        if (!table)
            continue;
        beginEdit(edit);
        for (int row = cells.top(); row <= cells.bottom(); ++row) {
            for (int column = cells.left(); column <= cells.right(); ++column) {
                auto cell = table->cellAt(row, column);
                if (!cell.isValid() || cell.row() != row || cell.column() != column)
                    continue;
                auto format = cell.format();
                m_cellHighlights.append({cell, format});
                format.setBackground(background);
                cell.setFormat(format);
            }
        }
    }
    for (auto &edit : edits)
        edit.endEditBlock();
}

void DocumentLayout::placeTableHandles(LayoutGroup &group, const QTextDocument &document,
                                        int pageCount, qreal pageHeight) const
{
    // Place parent handles first so a nested table starting in the first
    // cell cannot cover its parent's handle.
    for (auto entry = group.editableTables.rbegin(); entry != group.editableTables.rend(); ++entry) {
        auto *table = entry->table;
        const auto bounds = document.documentLayout()->frameBoundingRect(table);
        const auto cell = table->cellAt(0, 0).format().toTableCellFormat();
        const auto topPadding = cell.hasProperty(QTextFormat::TableCellTopPadding)
            ? cell.topPadding() : table->format().cellPadding();
        entry->resizeBounds = bounds.adjusted(0, -m_geometry.documentLength(topPadding + cell.topBorder()), 0, 0);
        entry->resizeGrid.reset();
        const int localPage = qBound(0, qFloor(bounds.top() / pageHeight), pageCount - 1);
        auto &page = m_pages[group.firstPage + localPage];
        constexpr qreal size = 14;
        const QPointF origin(qMax(0.0, bounds.left() + page.horizontalShift - size - 2),
                            qMax(0.0, bounds.top() - localPage * pageHeight - size - 2));
        QRectF handle(origin, QSizeF(size, size));
        for (;;) {
            const auto overlap = std::find_if(page.tableHandles.cbegin(), page.tableHandles.cend(),
                [&](const TableHandle &other) { return handle.intersects(other.rect); });
            if (overlap == page.tableHandles.cend())
                break;
            handle.moveTop(overlap->rect.bottom() + 2);
        }
        if (handle.bottom() <= pageHeight)
            page.tableHandles.append({entry->position, handle});
    }
}

void DocumentLayout::placeTableDiagonals(const LayoutGroup &group, const QTextDocument &document,
                                         int pageCount, qreal pageHeight) const
{
    auto *layout = document.documentLayout();
    for (const auto &[table, cell] : group.diagonalCells) {
        const auto format = cell.format().toTableCellFormat();
        const auto first = layout->blockBoundingRect(cell.firstCursorPosition().block());
        const auto last = layout->blockBoundingRect(cell.lastCursorPosition().block());
        const qreal halfLeft = format.leftBorder() / 2;
        const qreal left = first.left() - format.leftPadding() - halfLeft;
        const qreal right = first.right() + format.rightPadding() + format.rightBorder() / 2;
        qreal top = first.top() - format.topPadding() - format.topBorder() / 2;
        qreal bottom = last.bottom() + format.bottomPadding() + format.bottomBorder() / 2;
        const int endRow = cell.row() + cell.rowSpan() - 1;
        for (int col = 0; col < table->columns(); ++col) {
            const auto upper = table->cellAt(cell.row(), col);
            if (upper.row() == cell.row()) {
                const auto upperFormat = upper.format().toTableCellFormat();
                top = qMin(top, layout->blockBoundingRect(upper.firstCursorPosition().block()).top()
                    - upperFormat.topPadding() - upperFormat.topBorder() / 2);
            }
            const auto lower = table->cellAt(endRow, col);
            if (lower.row() + lower.rowSpan() - 1 == endRow) {
                const auto lowerFormat = lower.format().toTableCellFormat();
                bottom = qMax(bottom, layout->blockBoundingRect(lower.lastCursorPosition().block()).bottom()
                    + lowerFormat.bottomPadding() + lowerFormat.bottomBorder() / 2);
            }
        }
        if (right <= left || bottom <= top)
            continue;
        const int firstPage = qBound(0, qFloor(top / pageHeight), pageCount - 1);
        const int lastPage = qBound(0, qFloor(bottom / pageHeight), pageCount - 1);
        for (int edge = 4; edge < 6; ++edge) {
            const auto pen = CellBorders::pen(format, edge);
            if (pen.style() == Qt::NoPen)
                continue;
            const auto line = edge == 4 ? QLineF(left, top, right, bottom) : QLineF(right, top, left, bottom);
            for (int page = firstPage; page <= lastPage; ++page)
                m_pages[group.firstPage + page].tableDiagonals.append({line, pen});
        }
    }
}

const DocumentLayout::LayoutGroup::EditableTable *DocumentLayout::projectedTable(int position) const
{
    ensurePages();
    if (m_groups.empty())
        return nullptr;
    const auto &tables = groupAtPosition(position).editableTables;
    const auto found = std::ranges::find(tables, position, &LayoutGroup::EditableTable::position);
    return found == tables.cend() ? nullptr : &*found;
}

qreal DocumentLayout::tableWidthLimit(int position) const
{
    const auto *entry = projectedTable(position);
    return entry ? entry->availableWidth : 0;
}

QList<qreal> DocumentLayout::tableColumnWidths(int position) const
{
    const auto *entry = projectedTable(position);
    if (!entry)
        return {};
    QList<qreal> widths;
    for (const auto &column : entry->table->format().columnWidthConstraints())
        widths.append(m_geometry.documentLength(column.rawValue()));
    return widths;
}

QList<qreal> DocumentLayout::tableRowHeights(int position, int firstRow, int rows) const
{
    const auto *entry = projectedTable(position);
    if (!entry)
        return {};
    const auto &table = *entry->table;
    const auto padding = table.format().cellPadding();
    QList<qreal> heights;
    for (int row = firstRow; row < qMin(firstRow + rows, table.rows()); ++row) {
        qreal rowHeight = 0;
        for (int col = 0; col < table.columns(); ++col) {
            const auto cell = table.cellAt(row, col);
            if (cell.column() != col || cell.row() != row || cell.rowSpan() > 1)
                continue;
            const auto format = cell.format().toTableCellFormat();
            const auto top = format.hasProperty(QTextFormat::TableCellTopPadding) ? format.topPadding() : padding;
            const auto bottom = format.hasProperty(QTextFormat::TableCellBottomPadding) ? format.bottomPadding() : padding;
            qreal height = m_geometry.documentLength(top + bottom + (format.topBorder() + format.bottomBorder()) / 2);
            for (auto it = cell.begin(); !it.atEnd(); ++it) {
                const auto block = it.currentBlock();
                if (!block.isValid())
                    continue;
                height += m_geometry.documentLength(block.blockFormat().topMargin() + block.blockFormat().bottomMargin());
                const auto *text = block.layout();
                for (int line = 0; line < text->lineCount(); ++line)
                    height += text->lineAt(line).height();
            }
            rowHeight = qMax(rowHeight, height);
        }
        heights.append(rowHeight);
    }
    return heights;
}

void DocumentLayout::invalidateTableGeometry()
{
    invalidateProjection();
}

void DocumentLayout::setTableGridlines(bool show)
{
    if (m_tableGridlines == show)
        return;
    m_tableGridlines = show;
    invalidateTableGeometry();
}

void DocumentLayout::placeTableGridlines(const LayoutGroup &group, const QTextDocument &document,
                                         int pageCount, qreal height) const
{
    auto *layout = document.documentLayout();
    for (const auto &entry : group.editableTables) {
        const auto &table = *entry.table;
        QList<qreal> tops(table.rows(), std::numeric_limits<qreal>::infinity());
        QList<qreal> bottoms(table.rows(), 0.0);
        for (int row = 0; row < table.rows(); ++row) {
            for (int col = 0; col < table.columns(); ++col) {
                const auto cell = table.cellAt(row, col);
                if (cell.row() != row || cell.column() != col)
                    continue;
                const auto format = cell.format().toTableCellFormat();
                const auto first = layout->blockBoundingRect(cell.firstCursorPosition().block());
                const auto last = layout->blockBoundingRect(cell.lastCursorPosition().block());
                const int end = row + cell.rowSpan() - 1;
                tops[row] = qMin(tops.at(row), first.top() - m_geometry.documentLength(format.topPadding()));
                bottoms[end] = qMax(bottoms.at(end), last.bottom() + m_geometry.documentLength(format.bottomPadding()));
            }
        }
        const auto frame = layout->frameBoundingRect(entry.table);
        for (int row = 0; row < table.rows(); ++row) {
            for (int col = 0; col < table.columns(); ++col) {
                const auto cell = table.cellAt(row, col);
                if (cell.row() != row || cell.column() != col)
                    continue;
                const auto format = cell.format().toTableCellFormat();
                const auto first = layout->blockBoundingRect(cell.firstCursorPosition().block());
                const auto top = tops.at(row);
                const auto lastRow = row + cell.rowSpan() - 1;
                const auto bottom = lastRow + 1 < table.rows() && qIsFinite(tops.at(lastRow + 1))
                    ? qMin(tops.at(lastRow + 1), qMax(bottoms.at(lastRow), top)) : qMax(bottoms.at(lastRow), frame.bottom());
                const auto left = first.left() - m_geometry.documentLength(format.leftPadding());
                const auto right = first.right() + m_geometry.documentLength(format.rightPadding());
                if (!qIsFinite(top) || bottom <= top || right <= left)
                    continue;
                const QLineF lines[] = {{left, top, right, top}, {right, top, right, bottom},
                                        {left, bottom, right, bottom}, {left, top, left, bottom}};
                const int firstPage = qBound(0, qFloor(top / height), pageCount - 1);
                const int lastPage = qBound(0, qFloor(bottom / height), pageCount - 1);
                for (int edge = 0; edge < 4; ++edge)
                    if (CellBorders::pen(format, edge).style() == Qt::NoPen)
                        for (int page = firstPage; page <= lastPage; ++page)
                            m_pages[group.firstPage + page].tableGuides.append(lines[edge]);
            }
        }
    }
}

void DocumentLayout::placeTablePageBorders(const LayoutGroup &group, const QTextDocument &document,
                                            int pageCount, qreal height) const
{
    auto *layout = document.documentLayout();
    const auto place = [&](QTextTable &table) {
        const auto frame = layout->frameBoundingRect(&table);
        const int firstPage = qBound(0, qFloor(frame.top() / height), pageCount - 1);
        const int lastPage = qBound(0, qFloor(frame.bottom() / height), pageCount - 1);
        const auto tableFormat = table.format();
        if (firstPage == lastPage || !tableFormat.borderCollapse())
            return;

        // Use the origins of the projected cells to find the row touching
        // each page break. A vertical merge can start on an earlier page.
        QList<qreal> rowTops(table.rows(), std::numeric_limits<qreal>::infinity());
        for (int row = 0; row < table.rows(); ++row) {
            for (int col = 0; col < table.columns(); ++col) {
                const auto cell = table.cellAt(row, col);
                if (cell.row() != row || cell.column() != col)
                    continue;
                const auto block = cell.firstCursorPosition().block();
                const auto format = cell.format().toTableCellFormat();
                const auto origin = layout->blockBoundingRect(block).topLeft() - block.layout()->position();
                const auto padding = format.hasProperty(QTextFormat::TableCellTopPadding)
                    ? format.topPadding() : tableFormat.cellPadding();
                rowTops[row] = qMin(rowTops.at(row), origin.y()
                    - m_geometry.documentLength(padding + format.topBorder() / 2));
            }
        }

        const auto lastRowBefore = [&](int row, qreal y) {
            for (int nextRow = row + 1; nextRow < table.rows(); ++nextRow) {
                const auto top = rowTops.at(nextRow);
                if (!qIsFinite(top))
                    continue;
                if (top >= y)
                    break;
                row = nextRow;
            }
            return row;
        };

        const auto appendBorders = [&](Page &page, int row, qreal edge, bool top) {
            for (int col = 0; col < table.columns();) {
                const auto cell = table.cellAt(row, col);
                col += cell.columnSpan();
                const auto format = cell.format().toTableCellFormat();
                auto pen = CellBorders::pen(format, top ? 0 : 2);
                if (pen.style() == Qt::NoPen)
                    continue;
                pen.setWidthF(m_geometry.documentLength(pen.widthF()));
                pen.setCapStyle(Qt::FlatCap);
                const auto block = cell.firstCursorPosition().block();
                const auto bounds = layout->blockBoundingRect(block);
                const auto leftPadding = format.hasProperty(QTextFormat::TableCellLeftPadding)
                    ? format.leftPadding() : tableFormat.cellPadding();
                const auto rightPadding = format.hasProperty(QTextFormat::TableCellRightPadding)
                    ? format.rightPadding() : tableFormat.cellPadding();
                const auto left = bounds.left() - block.layout()->position().x()
                    - m_geometry.documentLength(leftPadding + format.leftBorder());
                const auto right = bounds.right() + block.blockFormat().rightMargin()
                    + m_geometry.documentLength(rightPadding + format.rightBorder() / 2);
                const auto append = [&](qreal inset) {
                    const auto y = top ? edge + inset : edge - inset;
                    page.tablePageBorders.append({QLineF(left, y, right, y), pen});
                };
                const qreal width = pen.widthF();
                const auto style = top ? format.topBorderStyle() : format.bottomBorderStyle();
                if (style == QTextFrameFormat::BorderStyle_Double && width >= 3) {
                    pen.setWidthF(width / 3);
                    append(width * 5 / 6);
                    append(width / 6);
                } else {
                    append(width / 2);
                }
            }
        };

        int row = -1;
        for (int pageIndex = firstPage; pageIndex < lastPage; ++pageIndex) {
            auto &page = m_pages[group.firstPage + pageIndex];
            auto &nextPage = m_pages[group.firstPage + pageIndex + 1];
            const qreal nextOrigin = (pageIndex + 1) * height;
            if (frame.bottom() <= nextOrigin + nextPage.body.top())
                break;

            const qreal bottom = page.body.bottom() - m_geometry.documentLength(tableFormat.bottomMargin());
            row = lastRowBefore(row, pageIndex * height + bottom);
            if (row < 0)
                continue;

            // Qt omits the outgoing border and can draw the incoming border
            // above the body. Paint both cut edges inward from the page body.
            appendBorders(page, row, pageIndex * height + qFloor(bottom), false);
            nextPage.hasTableContinuation = true;
            const qreal top = nextPage.body.top() + m_geometry.documentLength(tableFormat.topMargin());
            const int firstRow = tableFormat.headerRowCount() > 0 ? 0 : lastRowBefore(row, nextOrigin + top + 1);
            appendBorders(nextPage, firstRow, nextOrigin + qCeil(top), true);
        }
    };
    const auto visit = [&](const auto &self, QTextFrame *frame) -> void {
        for (auto *child : frame->childFrames()) {
            if (auto *table = qobject_cast<QTextTable *>(child))
                place(*table);
            self(self, child);
        }
    };
    visit(visit, document.rootFrame());
}
