#include "layout/DocumentLayout.h"
#include "layout/table/TableLayout.h"
#include "model/table/CellBorders.h"

#include <QAbstractTextDocumentLayout>
#include <QSet>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <limits>

QPointF DocumentLayout::PlacedTable::origin() const
{
    return rect.topLeft() - preview->frame.topLeft();
}

std::shared_ptr<const DocumentLayout::FloatingTablePreview> DocumentLayout::createFloatingTable(
    const Table &source, const QTextDocument &parent, QSizeF available) const
{
    auto preview = std::make_shared<FloatingTablePreview>();
    preview->content.layout = TableLayout::createCellDocument(parent, available.width());
    auto *document = preview->content.layout.get();
    auto table = source;
    table.format.setAlignment(Qt::AlignLeft);
    table.indent = {};
    QTextCursor cursor(document);
    TableLayout layout(m_geometry);
    auto *frame = layout.appendPreview(cursor, table, available.width(), available.height());
    document->setLayoutEnabled(true);
    const auto bounds = document->documentLayout()->frameBoundingRect(frame);
    if (bounds.isEmpty() || bounds.height() > available.height())
        return {};
    const auto &cells = source.rows.first().cells;
    preview->leadingCellMargin = cells.isEmpty() ? 0 : cells.first().format.leftPadding();
    preview->frame = bounds;
    preview->placement = *source.placement;
    return preview;
}

std::shared_ptr<const DocumentLayout::FloatingTablePreview> DocumentLayout::createFloatingTable(
    const QTextTable &source, const QTextDocument &parent, QSizeF available, qreal em) const
{
    const auto position = source.format().property(TableFloatingPlacement);
    if (!position.isValid())
        return {};
    auto preview = std::make_shared<FloatingTablePreview>();
    auto &content = preview->content;
    content.availableSize = available;
    // Relative positions stay valid when text earlier in the body moves the table.
    content.end = source.lastPosition() + 1 - source.firstPosition();
    content.layout = TableLayout::createCellDocument(parent, available.width());
    QTextCursor cursor(content.layout.get());
    auto *table = appendLayoutTable(cursor, source, content, available.width(), em, source.firstPosition());
    content.layout->setLayoutEnabled(true);
    auto *layout = content.layout->documentLayout();
    preview->frame = layout->frameBoundingRect(table);
    if (preview->frame.isEmpty() || preview->frame.height() > available.height())
        return {};
    const auto firstCell = table->cellAt(0, 0).format().toTableCellFormat();
    // For a detached editable table, Qt reports the left edge at the
    // first cell's text inset. Align and hit-test against the painted outline.
    preview->frame.translate(-m_geometry.documentLength(table->format().leftMargin()
        + firstCell.leftPadding() + firstCell.leftBorder() / 2), 0);
    preview->placement = position.value<Table::Placement>();
    const auto leading = source.cellAt(0, 0).format().toTableCellFormat();
    preview->leadingCellMargin = leading.hasProperty(QTextFormat::TableCellLeftPadding)
        ? leading.leftPadding() : source.format().cellPadding();
    return preview;
}

QRectF DocumentLayout::floatingTableRect(const FloatingTablePreview &preview, const QRectF &paper,
                                        const QRectF &body, qreal anchor, bool insideLeft)
{
    const QRectF paragraph(body.left(), anchor, body.width(), 0);
    const AnchorLayout::ReferenceGeometry geometry{paper, body, body, paragraph, paragraph, paragraph.left(), insideLeft};
    auto horizontal = preview.placement.horizontal;
    if (horizontal.alignment == AnchorAlignment::Offset)
        horizontal.offset -= preview.leadingCellMargin;
    auto rect = AnchorLayout::place(preview.frame.size(), horizontal, preview.placement.vertical, geometry);
    rect.moveLeft(qBound(paper.left(), rect.left(), qMax(paper.left(), paper.right() - rect.width())));
    rect.moveTop(qBound(paper.top(), rect.top(), qMax(paper.top(), paper.bottom() - rect.height())));
    return rect;
}

void DocumentLayout::placeFloatingTables(const LayoutGroup &group, const QTextDocument &document) const
{
    const auto height = document.pageSize().height();
    for (const auto &mapping : group.paragraphs) {
        if (!mapping.floatingTable)
            continue;
        const auto next = mapping.projectedBlock.next();
        const qreal anchor = document.documentLayout()->blockBoundingRect(next.isValid() ? next : mapping.projectedBlock).top();
        const int index = qBound(0, qFloor(anchor / height), group.pageCount - 1);
        auto &page = m_pages[group.firstPage + index];
        const QRectF paper(QPointF(), page.paper);
        const auto rect = floatingTableRect(*mapping.floatingTable, paper, page.body, anchor - index * height,
                                            (group.firstPage + index) % 2 == 0);
        page.floatingTables.append({mapping.floatingTable, rect, mapping.source, group.firstPage + index});
        if (mapping.floatingTable->editable())
            appendTableHandle(page, mapping.source, rect.topLeft());
    }
}

const DocumentLayout::PlacedTable *DocumentLayout::floatingTableAt(int position) const
{
    const auto &group = groupAtPosition(position);
    if (!group.hasFloatingTables)
        return nullptr;
    const auto *mapping = group.mappingAt(position);
    if (!mapping || !mapping->floatingTable || position >= mapping->source + mapping->length)
        return nullptr;
    const auto &document = group.document(m_body);
    const auto next = mapping->projectedBlock.next();
    const qreal y = document.documentLayout()->blockBoundingRect(next.isValid() ? next : mapping->projectedBlock).top();
    const int localPage = qBound(0, qFloor(y / document.pageSize().height()), group.pageCount - 1);
    const auto &tables = m_pages.at(group.firstPage + localPage).floatingTables;
    const auto it = std::ranges::find(tables, mapping->source, &PlacedTable::position);
    return it == tables.cend() ? nullptr : &*it;
}

qreal DocumentLayout::cellContentWidth(int position) const
{
    ensurePages();
    if (m_groups.empty())
        return 0;
    if (const auto *cell = pageCellAt(position))
        return cell->bounds.width();
    const auto *floating = floatingTableAt(position);
    const auto &group = floating ? floating->preview->content : groupAtPosition(position);
    QTextCursor cursor(&group.document(m_body));
    const auto *paragraph = pageParagraphAt(position);
    cursor.setPosition(paragraph ? paragraph->oldProjectedStart : group.project(floating ? position - floating->position : position));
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
        const auto *floating = floatingTableAt(tablePosition);
        if (floating && !floating->preview->editable())
            continue;
        const auto &group = floating ? floating->preview->content : groupAtPosition(tablePosition);
        if (!group.layout)
            continue;
        QTextCursor edit(group.layout.get());
        edit.setPosition(group.project(floating ? tablePosition - floating->position : tablePosition));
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
        appendTableHandle(page, entry->position, bounds.topLeft() + QPointF(page.horizontalShift, -localPage * pageHeight));
    }
}

void DocumentLayout::appendTableHandle(Page &page, int position, QPointF topLeft)
{
    constexpr qreal size = 14;
    const QPointF origin(qMax(0.0, topLeft.x() - size - 2), qMax(0.0, topLeft.y() - size - 2));
    QRectF handle(origin, QSizeF(size, size));
    for (;;) {
        const auto overlap = std::ranges::find_if(page.tableHandles, [&](const TableHandle &other) {
            return handle.intersects(other.rect);
        });
        if (overlap == page.tableHandles.cend())
            break;
        handle.moveTop(overlap->rect.bottom() + 2);
    }
    if (handle.bottom() <= page.paper.height())
        page.tableHandles.append({position, handle});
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
    const auto *floating = floatingTableAt(position);
    const auto &tables = (floating ? floating->preview->content : groupAtPosition(position)).editableTables;
    const auto found = std::ranges::find(tables, floating ? position - floating->position : position, &LayoutGroup::EditableTable::position);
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

namespace {

qreal tableRowTop(const QTextTable &table, int row, const QTextTableFormat &tableFormat,
                  const QAbstractTextDocumentLayout *layout, const QtTextGeometry &geometry)
{
    qreal top = std::numeric_limits<qreal>::infinity();
    for (int col = 0; col < table.columns(); ++col) {
        const auto cell = table.cellAt(row, col);
        if (cell.row() != row || cell.column() != col)
            continue;
        const auto block = cell.firstCursorPosition().block();
        const auto format = cell.format().toTableCellFormat();
        const auto origin = layout->blockBoundingRect(block).topLeft() - block.layout()->position();
        const auto padding = format.hasProperty(QTextFormat::TableCellTopPadding)
            ? format.topPadding() : tableFormat.cellPadding();
        top = qMin(top, origin.y()
            - geometry.documentLength(padding + format.topBorder() / 2));
    }
    return top;
}

struct TableFragmentEnd
{
    qreal bottom;
    bool rowContinues;
};

TableFragmentEnd tableFragmentEnd(const QTextTable &table, int row, qreal top, qreal bottom,
                                  const QAbstractTextDocumentLayout &layout, const QtTextGeometry &geometry)
{
    const qreal tablePadding = table.format().cellPadding();
    qreal contentEnd = top;
    qreal rowEnd = top;
    bool continues = false;
    for (int column = 0; column < table.columns();) {
        const auto cell = table.cellAt(row, column);
        column += cell.columnSpan();
        if (cell.rowSpan() > 1)
            return {bottom, false};
        const auto cellFormat = cell.format().toTableCellFormat();
        const qreal padding = cellFormat.hasProperty(QTextFormat::TableCellBottomPadding)
            ? cellFormat.bottomPadding() : tablePadding;
        const auto last = cell.lastCursorPosition().block();
        rowEnd = qMax(rowEnd, layout.blockBoundingRect(last).bottom()
            + geometry.documentLength(padding + cellFormat.bottomBorder() / 2));
        for (auto it = cell.begin(); !it.atEnd(); ++it) {
            if (it.currentFrame())
                return {bottom, false};
            const auto block = it.currentBlock();
            if (!block.isValid())
                continue;
            const auto *text = block.layout();
            const qreal origin = layout.blockBoundingRect(block).top();
            int low = 0;
            int high = text->lineCount();
            // The layout position of each line includes any page breaks in its cell.
            while (low < high) {
                const int middle = low + (high - low) / 2;
                if (origin + text->lineAt(middle).y() < bottom)
                    low = middle + 1;
                else
                    high = middle;
            }
            continues |= low < text->lineCount();
            if (low > 0) {
                const auto line = text->lineAt(low - 1);
                const auto format = block.blockFormat();
                qreal lineBottom = line.rect().bottom();
                if (format.lineHeightType() == QTextBlockFormat::FixedHeight) {
                    // Split the fixed leading around the last line's glyph area.
                    const qreal glyphHeight = line.ascent() + line.descent();
                    const qreal leading = geometry.documentLength(format.lineHeight()) - glyphHeight;
                    lineBottom = line.y() + glyphHeight + qMax(0.0, leading / 2);
                }
                contentEnd = qMax(contentEnd, origin + lineBottom);
            }
        }
    }
    if (contentEnd <= top)
        return {bottom, continues};
    // A row that ends here keeps its padding and minimum height. Its closing
    // border follows the row even if the next row had to move to a new page.
    return {qMin<qreal>(bottom, qCeil(continues ? contentEnd : qMax(contentEnd, rowEnd))), continues};
}

void collectSplitCellPadding(QList<QPair<QTextTableCell, qreal>> &padding, const QTextTable &table,
                             int row, qreal top, qreal bottom, const QAbstractTextDocumentLayout &layout,
                             const QtTextGeometry &geometry)
{
    for (int column = 0; column < table.columns();) {
        const auto cell = table.cellAt(row, column);
        column += cell.columnSpan();
        const auto format = cell.format().toTableCellFormat();
        const auto alignment = format.verticalAlignment();
        if (alignment != QTextCharFormat::AlignMiddle && alignment != QTextCharFormat::AlignBottom)
            continue;
        const auto block = cell.firstCursorPosition().block();
        if (block != cell.lastCursorPosition().block() || block.text().contains(QChar::ObjectReplacementCharacter))
            continue;
        const auto bounds = layout.blockBoundingRect(block);
        const auto text = block.layout()->boundingRect().translated(bounds.topLeft());
        const qreal upper = top + geometry.documentLength(format.topPadding());
        const qreal lower = bottom - geometry.documentLength(format.bottomPadding());
        if (text.isEmpty() || text.height() >= lower - upper || text.bottom() > lower)
            continue;
        const qreal space = lower - upper - text.height();
        const qreal offset = upper - text.top() + (alignment == QTextCharFormat::AlignMiddle ? space / 2 : space);
        if (offset > 0)
            padding.append({cell, geometry.length(offset)});
    }
}

void appendPageBorders(QList<DocumentLayout::TableStroke> &strokes, const QTextTable &table, int row, qreal edge,
                       bool top, const QTextTableFormat &tableFormat, const QAbstractTextDocumentLayout *layout,
                       const QtTextGeometry &geometry)
{
    for (int col = 0; col < table.columns();) {
        const auto cell = table.cellAt(row, col);
        col += cell.columnSpan();
        const auto format = cell.format().toTableCellFormat();
        auto pen = CellBorders::pen(format, top ? 0 : 2);
        if (pen.style() == Qt::NoPen)
            continue;
        pen.setWidthF(geometry.documentLength(pen.widthF()));
        pen.setCapStyle(Qt::FlatCap);
        const auto block = cell.firstCursorPosition().block();
        const auto bounds = layout->blockBoundingRect(block);
        const auto leftPadding = format.hasProperty(QTextFormat::TableCellLeftPadding)
            ? format.leftPadding() : tableFormat.cellPadding();
        const auto rightPadding = format.hasProperty(QTextFormat::TableCellRightPadding)
            ? format.rightPadding() : tableFormat.cellPadding();
        const auto left = bounds.left() - block.layout()->position().x()
            - geometry.documentLength(leftPadding + format.leftBorder());
        const auto right = bounds.right() + block.blockFormat().rightMargin()
            + geometry.documentLength(rightPadding + format.rightBorder() / 2);
        const auto append = [&](qreal inset) {
            const auto y = top ? edge + inset : edge - inset;
            strokes.append({QLineF(left, y, right, y), pen});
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
}

}

void DocumentLayout::resetSplitTablePadding(LayoutGroup &group)
{
    if (group.splitCellPadding.isEmpty())
        return;
    QTextCursor edit(group.layout.get());
    edit.beginEditBlock();
    for (auto &[cell, padding] : group.splitCellPadding) {
        auto format = cell.format();
        const auto top = format.doubleProperty(QTextFormat::TableCellTopPadding);
        format.setProperty(QTextFormat::TableCellTopPadding, qMax(0.0, top - padding));
        format.clearProperty(TableSplitTopPadding);
        cell.setFormat(format);
    }
    edit.endEditBlock();
    group.splitCellPadding.clear();
}

void DocumentLayout::placeTablePageBorders(LayoutGroup &group, const QTextDocument &document, qreal height) const
{
    group.indexedTablePages.clear();
    group.tableDecorations.clear();
    const int pageCount = group.pageCount;
    if (pageCount <= 1)
        return;

    QSet<const QTextTable *> previews;
    for (const auto &mapping : group.paragraphs) {
        if (mapping.table)
            previews.insert(mapping.table);
    }
    QSet<const QTextTable *> fixedTables;
    for (const auto &table : group.editableTables) {
        if (table.preserveFixedWidth)
            fixedTables.insert(table.table);
    }
    auto *layout = document.documentLayout();
    const auto place = [&](QTextTable &table) {
        const auto frame = layout->frameBoundingRect(&table);
        const int firstPage = qBound(0, qFloor(frame.top() / height), pageCount - 1);
        const int lastPage = qBound(0, qFloor(frame.bottom() / height), pageCount - 1);
        const auto tableFormat = table.format();
        const bool preview = previews.contains(&table);
        if (firstPage == lastPage || !tableFormat.borderCollapse())
            return;

        // Ordinary long tables have monotone row tops, so a page edge can
        // find its row without visiting the other cells in the table.
        if (table.rows() >= 256 && table.parentFrame() == document.rootFrame() && table.childFrames().isEmpty()) {
            const auto entry = std::ranges::find(group.editableTables, &table, &LayoutGroup::EditableTable::table);
            if (entry != group.editableTables.cend() && !entry->hasVerticalMerge) {
                group.indexedTablePages.append({&table, frame.bottom(), firstPage, lastPage});
                return;
            }
        }

        // Use the origins of the projected cells to find the row touching
        // each page break. A vertical merge can start on an earlier page.
        QList<qreal> rowTops;
        rowTops.reserve(table.rows());
        for (int row = 0; row < table.rows(); ++row)
            rowTops.append(tableRowTop(table, row, tableFormat, layout, m_geometry));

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

        int row = -1;
        for (int pageIndex = firstPage; pageIndex < lastPage; ++pageIndex) {
            auto &page = m_pages[group.firstPage + pageIndex];
            auto &nextPage = m_pages[group.firstPage + pageIndex + 1];
            const qreal nextOrigin = (pageIndex + 1) * height;
            if (frame.bottom() <= nextOrigin + nextPage.body.top())
                break;

            const qreal pageTop = pageIndex * height + page.body.top();
            const qreal edge = page.body.bottom() - m_geometry.documentLength(tableFormat.bottomMargin());
            row = lastRowBefore(row, pageIndex * height + edge);
            if (row < 0)
                continue;

            const qreal pageBottom = pageIndex * height + qFloor(edge);
            qreal bottom = pageBottom;
            if (preview || fixedTables.contains(&table)) {
                const auto fragment = tableFragmentEnd(table, row, pageTop, pageBottom, *layout, m_geometry);
                bottom = fragment.bottom;
                if (bottom < pageBottom) {
                    page.splitTableBottom = bottom;
                    if (fragment.rowContinues && rowTops.at(row) >= pageTop)
                        collectSplitCellPadding(group.splitCellPadding, table, row, rowTops.at(row),
                                                bottom, *layout, m_geometry);
                }
            }
            // Qt omits the outgoing border and can draw the incoming border above the body.
            appendPageBorders(page.tablePageBorders, table, row, bottom, false, tableFormat, layout, m_geometry);
            nextPage.hasTableContinuation = true;
            const qreal top = nextPage.body.top() + m_geometry.documentLength(tableFormat.topMargin());
            const int firstRow = tableFormat.headerRowCount() > 0 ? 0 : lastRowBefore(row, nextOrigin + top + 1);
            appendPageBorders(nextPage.tablePageBorders, table, firstRow, nextOrigin + qCeil(top),
                              true, tableFormat, layout, m_geometry);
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
    if (!group.splitCellPadding.isEmpty()) {
        // Use the same geometry for painting, the cursor and selection in these cells.
        QTextCursor edit(group.layout.get());
        edit.beginEditBlock();
        for (auto &[cell, padding] : group.splitCellPadding) {
            auto format = cell.format().toTableCellFormat();
            format.setTopPadding(format.topPadding() + padding);
            format.setProperty(TableSplitTopPadding, padding);
            cell.setFormat(format);
        }
        edit.endEditBlock();
    }
}

DocumentLayout::TablePageDecoration DocumentLayout::tablePageDecoration(const Page &page, const LayoutGroup &group) const
{
    if (group.indexedTablePages.isEmpty())
        return {page.tablePageBorders, page.hasTableContinuation};
    if (const auto cached = group.tableDecorations.constFind(page.localPage); cached != group.tableDecorations.cend())
        return cached.value();

    TablePageDecoration decoration{page.tablePageBorders, page.hasTableContinuation};
    const qreal height = page.paper.height();
    const int local = page.localPage;
    const qreal origin = local * height;
    auto *layout = group.layout->documentLayout();
    for (const auto &[table, bottom, first, last] : group.indexedTablePages) {
        if (local < first || local > last)
            continue;
        const auto format = table->format();
        const auto rowBefore = [&](qreal y) {
            int low = 0;
            int high = table->rows();
            while (low < high) {
                const int middle = low + (high - low) / 2;
                if (tableRowTop(*table, middle, format, layout, m_geometry) < y)
                    low = middle + 1;
                else
                    high = middle;
            }
            return low - 1;
        };
        const qreal bottomMargin = m_geometry.documentLength(format.bottomMargin());
        if (local > first && bottom > origin + page.body.top()) {
            const auto &previous = m_pages.at(group.firstPage + local - 1);
            const int previousRow = rowBefore(origin - height + previous.body.bottom() - bottomMargin);
            if (previousRow >= 0) {
                const qreal top = page.body.top() + m_geometry.documentLength(format.topMargin());
                const int row = format.headerRowCount() > 0 ? 0 : qMax(previousRow, rowBefore(origin + top + 1));
                appendPageBorders(decoration.borders, *table, row, origin + qCeil(top), true, format, layout, m_geometry);
                decoration.continuation = true;
            }
        }
        if (local < last) {
            const auto &next = m_pages.at(group.firstPage + local + 1);
            const qreal edge = page.body.bottom() - bottomMargin;
            if (bottom > origin + height + next.body.top()) {
                const int row = rowBefore(origin + edge);
                if (row >= 0)
                    appendPageBorders(decoration.borders, *table, row, origin + qFloor(edge), false, format, layout, m_geometry);
            }
        }
    }
    group.tableDecorations.insert(local, decoration);
    return decoration;
}
