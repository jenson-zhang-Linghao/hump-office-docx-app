#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "layout/table/TableWidths.h"

#include <QFontMetricsF>
#include <QTextTable>
#include <algorithm>
#include <cmath>
#include <numeric>

QPair<QTextTable *, QRect> PagedEditor::tableEditTarget() const
{
    const auto rectangle = m_selection.cellRange();
    if (rectangle.table)
        return {const_cast<QTextTable *>(rectangle.table), rectangle.cells};
    auto *table = m_cursor.currentTable();
    if (!table || m_selection.hasFlow() || !canEdit())
        return {};
    const auto cell = table->cellAt(m_cursor);
    return cell.isValid() ? qMakePair(table, QRect(cell.column(), cell.row(), cell.columnSpan(), cell.rowSpan()))
                          : QPair<QTextTable *, QRect>{};
}

void PagedEditor::editTable(TableEdit edit)
{
    finishComposition();
    const auto [table, cells] = tableEditTarget();
    if (!table || !TableEditor::canChange(*table, cells, edit))
        return;
    m_selection.clearFlow();
    QTextCursor transaction(&m_document);
    transaction.beginEditBlock();
    TableEditor::change(*table, cells, edit);
    const int row = edit == TableEdit::RowBelow ? cells.bottom() + 1 : cells.top();
    const int col = edit == TableEdit::ColumnRight ? cells.right() + 1 : cells.left();
    m_cursor = table->cellAt(qMin(row, table->rows() - 1), qMin(col, table->columns() - 1)).firstCursorPosition();
    transaction.endEditBlock();
    cursorChanged();
}

bool PagedEditor::hasTableTarget() const
{
    return tableEditTarget().first != nullptr;
}

bool PagedEditor::canApplyTableEdit(TableEdit edit) const
{
    const auto [table, cells] = tableEditTarget();
    return table && TableEditor::canChange(*table, cells, edit);
}

void PagedEditor::selectTableScope(TableSelectionScope scope)
{
    finishComposition();
    auto [table, cells] = tableEditTarget();
    if (!table)
        return;
    switch (scope) {
    case TableSelectionScope::Table:
        m_selection.selectTable(*table);
        break;
    case TableSelectionScope::Row:
        m_selection.selectCells(*table, QRect(0, cells.top(), table->columns(), cells.height()));
        break;
    case TableSelectionScope::Column:
        m_selection.selectCells(*table, QRect(cells.left(), 0, cells.width(), table->rows()));
        break;
    case TableSelectionScope::Cell:
        m_selection.selectCells(*table, cells);
        break;
    }
    cursorChanged(false);
}

void PagedEditor::deleteTable()
{
    finishComposition();
    const auto [table, cells] = tableEditTarget();
    if (!table)
        return;
    m_selection.selectTable(*table);
    deleteText(QTextCursor::NextCharacter);
}

namespace {

template<class Apply>
void forCells(const QTextTable &table, QRect cells, Apply apply)
{
    for (int row = cells.top(); row <= cells.bottom(); ++row) {
        for (int col = cells.left(); col <= cells.right(); ++col) {
            const auto cell = table.cellAt(row, col);
            if (cell.isValid() && qMax(cell.row(), cells.top()) == row && qMax(cell.column(), cells.left()) == col)
                apply(cell);
        }
    }
}

void updateWidth(QTextTable &table, QTextTableFormat format, const QList<qreal> &widths, bool keepWidth = false,
                 qreal borderWidth = 0)
{
    QList<QTextLength> constraints;
    for (const auto width : widths)
        constraints.append(QTextLength(QTextLength::FixedLength, width));
    format.setColumnWidthConstraints(constraints);
    int edits = format.intProperty(TableMetricEdits) | TableMetrics::Columns;
    if (!keepWidth) {
        format.setWidth(QTextLength(QTextLength::FixedLength, std::accumulate(widths.cbegin(), widths.cend(), borderWidth)));
        edits |= TableMetrics::Width;
    }
    format.setProperty(TableMetricEdits, edits);
    table.setFormat(format);
}

std::optional<qreal> commonLength(const QList<qreal> &sizes, int first, int count)
{
    if (count <= 0 || first < 0 || first + count > sizes.size() || sizes.at(first) <= 0)
        return std::nullopt;
    const auto value = sizes.at(first);
    for (int i = first + 1; i < first + count; ++i)
        if (qAbs(sizes.at(i) - value) > 1)
            return std::nullopt;
    return value;
}

bool canRepeatHeader(const QTextTable &table, int count)
{
    if (count <= 0 || count >= table.rows())
        return false;
    for (int col = 0; col < table.columns(); ++col) {
        const auto cell = table.cellAt(count - 1, col);
        if (cell.row() + cell.rowSpan() > count)
            return false;
    }
    return true;
}

QMarginsF cellMargins(const QTextTableCellFormat &format, qreal defaultPadding)
{
    const auto padding = [&](int property) {
        return format.hasProperty(property) ? format.doubleProperty(property) : defaultPadding;
    };
    return {padding(QTextFormat::TableCellLeftPadding), padding(QTextFormat::TableCellTopPadding),
            padding(QTextFormat::TableCellRightPadding), padding(QTextFormat::TableCellBottomPadding)};
}

void changeRowHeights(QTextTable &table, int first, int count, qreal height, TableRowHeightRule rule)
{
    forCells(table, QRect(0, first, table.columns(), count), [&](QTextTableCell cell) {
        if (cell.row() < first)
            return;
        auto format = cell.format().toTableCellFormat();
        format.setProperty(TableCellMinimumHeight, rule == TableRowHeightRule::Auto ? 0 : height);
        format.setProperty(TableCellHeightRule, int(rule));
        format.setProperty(TableCellMetricEdits, format.intProperty(TableCellMetricEdits) | TableMetrics::Height);
        cell.setFormat(format);
    });
}

}

TableLayoutState PagedEditor::tableLayoutState() const
{
    TableLayoutState result;
    result.gridlines = m_layout.tableGridlines();
    const auto [table, cells] = tableEditTarget();
    if (!table)
        return result;
    result.rows = table->rows();
    result.columns = table->columns();
    result.firstRow = cells.top();
    result.rowCount = cells.height();
    result.columnCount = cells.width();
    result.merge = TableEditor::canChange(*table, cells, TableEdit::Merge);
    const auto activeCell = table->cellAt(cells.top(), cells.left());
    result.split = activeCell.row() <= cells.top() && activeCell.column() <= cells.left()
        && activeCell.row() + activeCell.rowSpan() > cells.bottom()
        && activeCell.column() + activeCell.columnSpan() > cells.right();
    result.splitRows = activeCell.rowSpan();
    result.splitColumns = activeCell.columnSpan();
    const auto format = table->format();
    const int header = format.headerRowCount();
    result.repeatHeader = cells.top() == 0 && cells.bottom() < header;
    result.canRepeatHeader = cells.top() == 0 && (result.repeatHeader || canRepeatHeader(*table, cells.bottom() + 1));
    result.tableAlignment = format.alignment();
    const auto widths = m_layout.tableColumnWidths(table->firstPosition());
    result.width = std::accumulate(widths.cbegin(), widths.cend(), 0.0);
    result.columnWidth = commonLength(widths, cells.left(), cells.width());
    const auto heights = m_layout.tableRowHeights(table->firstPosition(), cells.top(), cells.height());
    result.rowHeight = commonLength(heights, 0, int(heights.size()));
    const auto first = table->cellAt(cells.top(), cells.left()).format().toTableCellFormat();
    result.rowHeightRule = TableRowHeightRule(first.intProperty(TableCellHeightRule));
    result.cellMargins = cellMargins(first, format.cellPadding());
    bool haveVertical = false;
    bool haveHorizontal = false;
    forCells(*table, cells, [&](const QTextTableCell &cell) {
        auto vertical = cell.format().verticalAlignment();
        if (vertical == QTextCharFormat::AlignNormal)
            vertical = QTextCharFormat::AlignTop;
        if (!haveVertical) {
            result.vertical = vertical;
            haveVertical = true;
        } else if (result.vertical != vertical) {
            result.vertical.reset();
        }
        for (auto it = cell.begin(); !it.atEnd(); ++it) {
            const auto block = it.currentBlock();
            if (!block.isValid())
                continue;
            const auto horizontal = block.blockFormat().alignment();
            if (!haveHorizontal) {
                result.horizontal = horizontal;
                haveHorizontal = true;
            } else if (result.horizontal != horizontal) {
                result.horizontal.reset();
            }
        }
    });
    return result;
}

void PagedEditor::editTableFormatting(const std::function<void(QTextTable &, QRect)> &apply)
{
    finishComposition();
    const auto [table, cells] = tableEditTarget();
    if (!table)
        return;
    QTextCursor transaction(&m_document);
    transaction.beginEditBlock();
    apply(*table, cells);
    transaction.endEditBlock();
    m_layout.invalidateTableGeometry();
    cursorChanged(false);
}

void PagedEditor::commitTableResize(const TableResizeDrag &drag, const QList<qreal> &widths,
                                    std::optional<qreal> indent)
{
    auto &table = *drag.table;
    QTextCursor transaction(&m_document);
    transaction.beginEditBlock();
    if (drag.guide.edge == DocumentLayout::TableResizeEdge::Row) {
        const int row = drag.guide.index;
        auto rule = TableRowHeightRule::Minimum;
        for (int column = 0; column < table.columns(); ++column) {
            const auto cell = table.cellAt(row, column);
            if (cell.row() == row && cell.format().intProperty(TableCellHeightRule) == int(TableRowHeightRule::Exact)) {
                rule = TableRowHeightRule::Exact;
                break;
            }
        }
        changeRowHeights(table, row, 1, drag.guide.rowHeight + drag.delta, rule);
    } else {
        auto format = table.format();
        int edits = format.intProperty(TableMetricEdits) | TableMetrics::Layout;
        format.setProperty(TableAutoFitMode, false);
        if (indent) {
            format.setAlignment(Qt::AlignLeft);
            format.setLeftMargin(*indent);
            edits |= TableMetrics::Indent | TableMetrics::Alignment;
        }
        format.setProperty(TableMetricEdits, edits);
        updateWidth(table, format, widths, false, drag.borderWidth);
    }
    transaction.endEditBlock();
    if (m_cursor.currentTable() != &table) {
        m_selection.clearFlow();
        m_cursor = table.cellAt(drag.guide.edge == DocumentLayout::TableResizeEdge::Row ? drag.guide.index : 0,
                                drag.guide.edge == DocumentLayout::TableResizeEdge::Column ? drag.guide.index : 0)
            .firstCursorPosition();
    }
    m_layout.invalidateTableGeometry();
    cursorChanged(false);
}

void PagedEditor::setTableRowHeight(qreal height, TableRowHeightRule rule)
{
    if (rule != TableRowHeightRule::Auto && (!qIsFinite(height) || height <= 0))
        return;
    editTableFormatting([=](QTextTable &table, QRect cells) {
        changeRowHeights(table, cells.top(), cells.height(), qMin(height, 2112.0), rule);
    });
}

void PagedEditor::setTableColumnWidth(qreal width)
{
    if (!qIsFinite(width) || width <= 0)
        return;
    editTableFormatting([this, width](QTextTable &table, QRect cells) {
        auto widths = m_layout.tableColumnWidths(table.firstPosition());
        const qreal limit = m_layout.tableWidthLimit(table.firstPosition()) - 5;
        if (widths.size() != table.columns() || limit < table.columns())
            return;
        const int otherCount = table.columns() - cells.width();
        const qreal requested = qBound(1.0, width, (limit - otherCount) / cells.width());
        qreal outside = 0;
        for (int col = 0; col < widths.size(); ++col)
            if (col < cells.left() || col > cells.right())
                outside += widths.at(col);
        const qreal factor = outside > 0 ? qMin(1.0, (limit - requested * cells.width()) / outside) : 1;
        for (int col = 0; col < widths.size(); ++col)
            widths[col] = cells.left() <= col && col <= cells.right() ? requested : qMax(1.0, widths.at(col) * factor);
        updateWidth(table, table.format(), widths);
    });
}

void PagedEditor::distributeTableRows()
{
    editTableFormatting([this](QTextTable &table, QRect cells) {
        const int first = cells.height() > 1 ? cells.top() : 0;
        const int count = cells.height() > 1 ? cells.height() : table.rows();
        const auto heights = m_layout.tableRowHeights(table.firstPosition(), first, count);
        if (!heights.isEmpty()) {
            // The tallest selected row keeps its content visible.
            const auto height = qMin(2112.0, *std::max_element(heights.cbegin(), heights.cend()));
            if (height > 0)
                changeRowHeights(table, first, count, height, TableRowHeightRule::Minimum);
        }
    });
}

void PagedEditor::distributeTableColumns()
{
    editTableFormatting([this](QTextTable &table, QRect cells) {
        auto widths = m_layout.tableColumnWidths(table.firstPosition());
        if (widths.size() != table.columns())
            return;
        const int first = cells.width() > 1 ? cells.left() : 0;
        const int count = cells.width() > 1 ? cells.width() : table.columns();
        const auto average = std::accumulate(widths.cbegin() + first, widths.cbegin() + first + count, 0.0) / count;
        std::fill_n(widths.begin() + first, count, average);
        updateWidth(table, table.format(), widths, true);
    });
}

void PagedEditor::autoFitTable(TableAutoFit mode)
{
    editTableFormatting([this, mode](QTextTable &table, QRect) {
        auto format = table.format();
        auto widths = m_layout.tableColumnWidths(table.firstPosition());
        if (widths.size() != table.columns())
            return;
        format.setProperty(TableAutoFitMode, mode != TableAutoFit::Fixed);
        format.setProperty(TableMetricEdits, format.intProperty(TableMetricEdits) | TableMetrics::Layout);
        if (mode == TableAutoFit::Contents) {
            widths.fill(16);
            forCells(table, QRect(0, 0, table.columns(), table.rows()), [&](const QTextTableCell &cell) {
                qreal preferred = 0;
                for (auto it = cell.begin(); !it.atEnd(); ++it) {
                    const auto block = it.currentBlock();
                    if (!block.isValid())
                        continue;
                    qreal width = 0;
                    for (auto part = block.begin(); !part.atEnd(); ++part) {
                        const auto fragment = part.fragment();
                        if (const auto picture = PictureObject::fromFormat(fragment.charFormat())) {
                            if (!picture->anchor)
                                width += picture->size.width();
                        } else {
                            const QFontMetricsF metrics(fragment.charFormat().font().resolve(m_document.defaultFont()), &m_layoutDevice);
                            width += metrics.horizontalAdvance(fragment.text());
                        }
                    }
                    preferred = qMax(preferred, width + qMax(0.0, block.blockFormat().textIndent())
                        + block.blockFormat().leftMargin() + block.blockFormat().rightMargin());
                }
                const auto margins = cellMargins(cell.format().toTableCellFormat(), format.cellPadding());
                const qreal width = (preferred + margins.left() + margins.right() + 2) / cell.columnSpan();
                for (int col = cell.column(); col < cell.column() + cell.columnSpan(); ++col)
                    widths[col] = qMax(widths.at(col), width);
            });
            const auto total = std::accumulate(widths.cbegin(), widths.cend(), 0.0);
            const qreal available = qMax(qreal(table.columns()), m_layout.tableWidthLimit(table.firstPosition()) - 5);
            if (total > available)
                for (auto &width : widths)
                    width = qMax(1.0, width * available / total);
        } else if (mode == TableAutoFit::Window) {
            format.setLeftMargin(0);
            format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
            format.setProperty(TableMetricEdits, format.intProperty(TableMetricEdits) | TableMetrics::Width);
        }
        updateWidth(table, format, widths, mode == TableAutoFit::Window);
    });
}

void PagedEditor::alignTableCells(Qt::Alignment horizontal, QTextCharFormat::VerticalAlignment vertical)
{
    editTableFormatting([=](QTextTable &table, QRect cells) {
        forCells(table, cells, [&](QTextTableCell cell) {
            auto format = cell.format().toTableCellFormat();
            format.setVerticalAlignment(vertical);
            format.setProperty(TableCellMetricEdits, format.intProperty(TableCellMetricEdits) | TableMetrics::Vertical);
            cell.setFormat(format);
            QTextBlockFormat blockFormat;
            blockFormat.setAlignment(horizontal);
            for (auto it = cell.begin(); !it.atEnd(); ++it)
                if (it.currentBlock().isValid())
                    QTextCursor(it.currentBlock()).mergeBlockFormat(blockFormat);
        });
    });
}

void PagedEditor::toggleTableHeader()
{
    editTableFormatting([](QTextTable &table, QRect cells) {
        if (cells.top() != 0)
            return;
        auto format = table.format();
        const int count = cells.bottom() + 1;
        const bool clear = count <= format.headerRowCount();
        if (!clear && !canRepeatHeader(table, count))
            return;
        format.setHeaderRowCount(clear ? 0 : count);
        format.setProperty(TableMetricEdits, format.intProperty(TableMetricEdits) | TableMetrics::Header);
        table.setFormat(format);
    });
}

void PagedEditor::setTableCellMargins(QMarginsF margins)
{
    for (const auto inset : {margins.left(), margins.right(), margins.top(), margins.bottom()})
        if (!qIsFinite(inset) || inset < 0 || inset > 96)
            return;
    editTableFormatting([=](QTextTable &table, QRect cells) {
        forCells(table, cells, [&](QTextTableCell cell) {
            auto format = cell.format().toTableCellFormat();
            format.setLeftPadding(margins.left());
            format.setRightPadding(margins.right());
            format.setTopPadding(margins.top());
            format.setBottomPadding(margins.bottom());
            format.setProperty(TableCellMetricEdits, format.intProperty(TableCellMetricEdits) | TableMetrics::Margins);
            cell.setFormat(format);
        });
    });
}

void PagedEditor::setTableProperties(std::optional<Qt::Alignment> align, std::optional<qreal> width,
                                     std::optional<TableRowHeightRule> rule, qreal height)
{
    if (!align && !width && !rule)
        return;
    editTableFormatting([=](QTextTable &table, QRect cells) {
        auto format = table.format();
        int edits = 0;
        if (align) {
            format.setAlignment(*align);
            edits |= TableMetrics::Alignment;
        }
        if (width && qIsFinite(*width) && *width > 0) {
            format.setWidth(QTextLength(QTextLength::FixedLength, *width));
            edits |= TableMetrics::Width;
        }
        if (edits) {
            format.setProperty(TableMetricEdits, format.intProperty(TableMetricEdits) | edits);
            table.setFormat(format);
        }
        if (rule && (*rule == TableRowHeightRule::Auto || (qIsFinite(height) && height > 0)))
            changeRowHeights(table, cells.top(), cells.height(), qMin(height, 2112.0), *rule);
    });
}

void PagedEditor::setTableGridlines(bool visible)
{
    m_layout.setTableGridlines(visible);
    cursorChanged(false);
}


bool PagedEditor::splitTableCell(int rows, int columns)
{
    finishComposition();
    const auto [table, cells] = tableEditTarget();
    if (!table)
        return false;
    auto widths = m_layout.tableColumnWidths(table->firstPosition());
    QTextCursor transaction(&m_document);
    transaction.beginEditBlock();
    const bool changed = TableEditor::splitInto(*table, cells, rows, columns, std::move(widths));
    if (changed) {
        m_selection.clearFlow();
        m_cursor = table->cellAt(cells.top(), cells.left()).firstCursorPosition();
    }
    transaction.endEditBlock();
    if (changed) {
        m_layout.invalidateTableGeometry();
        cursorChanged(false);
    }
    return changed;
}
