#include "io/docx/table/DocxTable.h"
#include "io/docx/DocxXml.h"
#include "model/table/CellBorders.h"

#include <QHash>
#include <array>

namespace Docx {
using namespace Qt::StringLiterals;

static QTextLength tableLength(const QDomElement &element)
{
    const auto type = attr(element, u"type");
    if (type == u"pct") {
        const qreal percent = tablePercentage(element, u"w");
        if (percent > 0)
            return QTextLength(QTextLength::PercentageLength, percent);
    } else if (type == u"dxa" || type.isEmpty()) {
        const qreal width = twips(element, u"w");
        if (width > 0)
            return QTextLength(QTextLength::FixedLength, width * Twip);
    }
    return {};
}

static AnchorAxis tableAxis(const QDomElement &position, bool horizontal)
{
    const auto anchor = attr(position, horizontal ? u"horzAnchor" : u"vertAnchor");
    const auto reference = anchor == u"page" ? AnchorReference::Page
        : anchor == u"margin" ? AnchorReference::Margin
        : horizontal ? AnchorReference::Column
        : anchor == u"text" ? AnchorReference::Paragraph : AnchorReference::Margin;
    const auto spec = attr(position, horizontal ? u"tblpXSpec" : u"tblpYSpec");
    const auto alignment = spec == u"center" ? AnchorAlignment::Center
        : spec == u"left" || spec == u"top" ? AnchorAlignment::Start
        : spec == u"right" || spec == u"bottom" ? AnchorAlignment::End
        : spec == u"inside" ? AnchorAlignment::Inside
        : spec == u"outside" ? AnchorAlignment::Outside : AnchorAlignment::Offset;
    const int saved = integer(position, horizontal ? u"tblpX" : u"tblpY", 0);
    // Word stores the offset with one extra twip and uses 0 for an omitted position.
    return {reference, alignment, qBound(0, saved - (saved > 0), 32766) * Twip};
}

static QDomElement tableEdge(const QDomElement &parent, QStringView edge)
{
    if (edge == u"left" || edge == u"right") {
        const auto logical = child(parent, edge == u"left" ? u"start" : u"end");
        if (!logical.isNull())
            return logical;
    }
    return child(parent, edge);
}

static qreal marginTwips(const QDomElement &margins, QStringView side, qreal inherited)
{
    const auto edge = tableEdge(margins, side);
    const auto type = attr(edge, u"type");
    if (type == u"nil")
        return 0;
    return type.isEmpty() || type == u"dxa" ? twips(edge, u"w", inherited) : inherited;
}

static void setTableCellBorder(QTextTableCellFormat &format, int edge, const QDomElement &border)
{
    const auto value = attr(border, u"val");
    const bool show = border.isNull() || (value != u"none" && value != u"nil");
    const auto style = !show ? QTextFrameFormat::BorderStyle_None
        : value == u"double" ? QTextFrameFormat::BorderStyle_Double
        : value == u"dashed" ? QTextFrameFormat::BorderStyle_Dashed
        : value == u"dotted" ? QTextFrameFormat::BorderStyle_Dotted : QTextFrameFormat::BorderStyle_Solid;
    const qreal width = show ? qBound(1, integer(border, u"sz", 4), 96) / 6.0 : 0;
    const auto color = wordColor(attr(border, u"color"));
    static constexpr auto widths = std::array{&QTextTableCellFormat::setTopBorder, &QTextTableCellFormat::setRightBorder,
                                              &QTextTableCellFormat::setBottomBorder, &QTextTableCellFormat::setLeftBorder};
    static constexpr auto styles = std::array{&QTextTableCellFormat::setTopBorderStyle, &QTextTableCellFormat::setRightBorderStyle,
                                              &QTextTableCellFormat::setBottomBorderStyle, &QTextTableCellFormat::setLeftBorderStyle};
    static constexpr auto brushes = std::array{&QTextTableCellFormat::setTopBorderBrush, &QTextTableCellFormat::setRightBorderBrush,
                                               &QTextTableCellFormat::setBottomBorderBrush, &QTextTableCellFormat::setLeftBorderBrush};
    (format.*widths[edge])(width);
    (format.*styles[edge])(style);
    (format.*brushes[edge])(QBrush(color.isValid() ? color : QColor(Qt::black)));
}

static Table readTable(const QDomElement &element, const Styles &styles, const QString &partName, int depth)
{
    Table result;
    const auto properties = child(element, u"tblPr");
    const auto grid = child(element, u"tblGrid");
    for (auto column = grid.firstChildElement(); !column.isNull(); column = column.nextSiblingElement()) {
        if (!isWord(column, u"gridCol"))
            continue;
        if (result.columns.size() == MaxTableColumns)
            return {};
        result.columns.append(TableColumn{qMax(0.0, twips(column, u"w")) * Twip, {}});
    }
    result.styleId = attr(child(properties, u"tblStyle"), u"val");
    QList<QDomElement> inherited;
    QSet<QString> seen;
    for (auto id = result.styleId; !id.isEmpty() && !seen.contains(id);) {
        seen.insert(id);
        const auto style = styles.byId.value(id);
        if (attr(style, u"type") != u"table")
            break;
        inherited.prepend(child(style, u"tblPr"));
        id = attr(child(style, u"basedOn"), u"val");
    }
    const auto property = [&](QStringView name) {
        auto node = child(properties, name);
        for (auto layer = inherited.crbegin(); node.isNull() && layer != inherited.crend(); ++layer)
            node = child(*layer, name);
        return node;
    };
    const auto borderFor = [&](QStringView edge) {
        auto node = tableEdge(child(properties, u"tblBorders"), edge);
        for (auto layer = inherited.crbegin(); node.isNull() && layer != inherited.crend(); ++layer)
            node = tableEdge(child(*layer, u"tblBorders"), edge);
        return node;
    };
    const auto tableMargins = child(properties, u"tblCellMar");
    const auto alignment = attr(property(u"jc"), u"val");
    result.format.setAlignment(alignment == u"center" ? Qt::AlignHCenter
        : alignment == u"right" || alignment == u"end" ? Qt::AlignRight : Qt::AlignLeft);
    result.format.setWidth(tableLength(property(u"tblW")));
    const auto indent = property(u"tblInd");
    if (const auto type = attr(indent, u"type"); !indent.isNull() && (type == u"dxa" || type.isEmpty()))
        result.indent = QTextLength(QTextLength::FixedLength, qBound(-31680.0, twips(indent, u"w"), 31680.0) * Twip);
    if (attr(property(u"tblLayout"), u"type") == u"fixed")
        result.format.setProperty(TableAutoFitMode, false);
    const auto position = child(properties, u"tblpPr");
    if (position.hasAttributes()) {
        const auto x = tableAxis(position, true);
        const auto y = tableAxis(position, false);
        if (x.reference != AnchorReference::Column || y.reference == AnchorReference::Paragraph
            || x.offset || y.offset || x.alignment != AnchorAlignment::Offset || y.alignment != AnchorAlignment::Offset) {
            const auto distance = [&](QStringView side) {
                return qBound(0, integer(position, side, 0), 32767) * Twip;
            };
            result.placement = Table::Placement{x, y, {distance(u"leftFromText"), distance(u"topFromText"),
                distance(u"rightFromText"), distance(u"bottomFromText")}};
        }
    }

    using CellIndex = QPair<int, qsizetype>;
    QHash<int, CellIndex> verticalMerges;
    QList<QList<QDomElement>> cellProperties;
    QList<QDomElement> rowMargins;
    int cellCount = 0;
    for (auto row = element.firstChildElement(); !row.isNull(); row = row.nextSiblingElement()) {
        if (!isWord(row, u"tr"))
            continue;
        const int rowIndex = int(result.rows.size());
        const auto rowProperties = child(row, u"trPr");
        const auto rowHeight = child(rowProperties, u"trHeight");
        const auto rule = attr(rowHeight, u"hRule");
        TableRow parsedRow;
        parsedRow.height = qBound(0.0, twips(rowHeight, u"val"), 31680.0) * Twip;
        if (parsedRow.height > 0 && rule == u"exact")
            parsedRow.heightRule = TableRowHeightRule::Exact;
        else if (parsedRow.height > 0 && rule == u"atLeast")
            parsedRow.heightRule = TableRowHeightRule::Minimum;
        parsedRow.keepOnPage = enabled(child(rowProperties, u"cantSplit"));
        parsedRow.header = enabled(child(rowProperties, u"tblHeader"));
        if (result.headerRows == rowIndex && parsedRow.header)
            ++result.headerRows;
        int column = qMax(0, integer(child(rowProperties, u"gridBefore"), u"val", 0));
        QHash<int, CellIndex> continued;
        QList<QDomElement> parsedProperties;
        for (auto cell = row.firstChildElement(); !cell.isNull(); cell = cell.nextSiblingElement()) {
            if (!isWord(cell, u"tc"))
                continue;
            const auto cellPr = child(cell, u"tcPr");
            const int span = qMax(1, integer(child(cellPr, u"gridSpan"), u"val", 1));
            if (column >= MaxTableColumns || span > MaxTableColumns - column || cellCount >= MaxTableCells)
                return {};
            if (column + span > result.columns.size())
                result.columns.resize(column + span);
            const auto width = tableLength(child(cellPr, u"tcW"));
            if (span == 1 && width.type() != QTextLength::VariableLength)
                result.columns[column].preferredWidth = width;

            const auto merge = child(cellPr, u"vMerge");
            const auto previous = verticalMerges.constFind(column);
            if (!merge.isNull() && attr(merge, u"val") != u"restart" && previous != verticalMerges.cend()
                && result.rows.at(previous->first).cells.at(previous->second).columnSpan == span) {
                ++result.rows[previous->first].cells[previous->second].rowSpan;
                continued.insert(column, *previous);
            } else {
                if (!merge.isNull())
                    continued.insert(column, {rowIndex, parsedRow.cells.size()});
                TableCell entry;
                entry.column = column;
                entry.columnSpan = span;
                entry.preferredWidth = width;
                entry.content.partName = partName;
                const auto shade = wordColor(attr(child(cellPr, u"shd"), u"fill"));
                if (shade.isValid())
                    entry.format.setBackground(shade);
                if (enabled(child(cellPr, u"hideMark")))
                    entry.format.setProperty(TableHideEndMark, true);
                const auto vertical = attr(child(cellPr, u"vAlign"), u"val");
                if (vertical == u"center")
                    entry.format.setVerticalAlignment(QTextCharFormat::AlignMiddle);
                else if (vertical == u"bottom")
                    entry.format.setVerticalAlignment(QTextCharFormat::AlignBottom);

                for (auto item = cell.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
                    Paragraph paragraph;
                    if (isWord(item, u"p")) {
                        readParagraphStyle(styles, child(item, u"pPr"), paragraph);
                        paragraph.format.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
                        paragraph.runs = readDisplayRuns(item, styles, paragraph.textFormat);
                    } else if (isWord(item, u"tbl")) {
                        if (depth < MaxTableDepth) {
                            auto nested = readTable(item, styles, partName, depth + 1);
                            if (!nested.isEmpty()) {
                                entry.content.blocks.append(std::make_shared<const Table>(std::move(nested)));
                                continue;
                            }
                        }
                        QString summary;
                        previewText(item, summary);
                        paragraph.runs.append({u"［表格］"_s + summary, {}});
                    } else {
                        continue;
                    }
                    entry.content.blocks.append(std::move(paragraph));
                }
                parsedRow.cells.append(std::move(entry));
                parsedProperties.append(cellPr);
                ++cellCount;
            }
            column += span;
        }
        const int after = qMax(0, integer(child(rowProperties, u"gridAfter"), u"val", 0));
        if (column > MaxTableColumns || after > MaxTableColumns - column)
            return {};
        if (column + after > result.columns.size())
            result.columns.resize(column + after);
        if (rowIndex + 1 > MaxTableCells / qMax(1, int(result.columns.size())))
            return {};
        result.rows.append(std::move(parsedRow));
        cellProperties.append(std::move(parsedProperties));
        rowMargins.append(child(child(row, u"tblPrEx"), u"tblCellMar"));
        verticalMerges = std::move(continued);
    }
    if (!cellCount || result.columns.isEmpty())
        return {};

    result.format.setBorderCollapse(true);
    result.format.setBorder(0);
    constexpr std::array<QStringView, 4> edges{u"top", u"right", u"bottom", u"left"};
    constexpr std::array defaultMargins{0, 108, 0, 108};
    std::array<qreal, 4> tablePadding;
    for (size_t side = 0; side < edges.size(); ++side) {
        qreal padding = defaultMargins[side];
        for (const auto &layer : inherited)
            padding = marginTwips(child(layer, u"tblCellMar"), edges[side], padding);
        tablePadding[side] = marginTwips(tableMargins, edges[side], padding);
    }
    for (qsizetype row = 0; row < result.rows.size(); ++row) {
        const auto &margins = rowMargins.at(row);
        std::array<qreal, 4> rowPadding;
        for (size_t side = 0; side < edges.size(); ++side)
            rowPadding[side] = marginTwips(margins, edges[side], tablePadding[side]);
        auto &cells = result.rows[row].cells;
        for (qsizetype i = 0; i < cells.size(); ++i) {
            auto &cell = cells[i];
            if (row < result.headerRows && row + cell.rowSpan > result.headerRows)
                result.headerRows = 0;
            const auto cellMargins = child(cellProperties.at(row).at(i), u"tcMar");
            const auto border = child(cellProperties.at(row).at(i), u"tcBorders");
            const auto cellPadding = [&](size_t side) {
                return qBound(0.0, marginTwips(cellMargins, edges[side], rowPadding[side]), 1440.0) * Twip;
            };
            cell.format.setTopPadding(cellPadding(0));
            cell.format.setRightPadding(cellPadding(1));
            cell.format.setBottomPadding(cellPadding(2));
            cell.format.setLeftPadding(cellPadding(3));
            const std::array outer{
                row == 0, cell.column + cell.columnSpan == result.columns.size(),
                row + cell.rowSpan == result.rows.size(), cell.column == 0
            };
            for (int edge = 4; edge < 6; ++edge) {
                auto diagonal = child(border, CellBorders::Names[edge]);
                if (diagonal.isNull())
                    diagonal = borderFor(CellBorders::Names[edge]);
                if (!diagonal.isNull()) {
                    QTextTableCellFormat panel;
                    setTableCellBorder(panel, 0, diagonal);
                    CellBorders::set(cell.format, edge, CellBorders::pen(panel, 0));
                }
            }
            for (int edge = 0; edge < 4; ++edge) {
                auto side = tableEdge(border, edges[edge]);
                if (side.isNull())
                    side = borderFor(outer[edge] ? edges[edge] : edge % 2 == 0 ? u"insideH" : u"insideV");
                setTableCellBorder(cell.format, edge, side);
            }
        }
    }
    result.format.setHeaderRowCount(result.headerRows);
    return result;
}

Table readTable(const QDomElement &element, const Styles &styles, const QString &partName)
{
    return readTable(element, styles, partName, 1);
}

bool isEditableTable(const QDomElement &element, const Table &table, const Styles &styles)
{
    const bool inBody = isWord(element.parentNode().toElement(), u"body");
    if (table.placement && !inBody)
        return false;
    const auto grid = tableGrid(table);
    if (!grid)
        return false;
    qsizetype rowIndex = 0;
    for (auto row = element.firstChildElement(); !row.isNull(); row = row.nextSiblingElement()) {
        if (isWord(row, u"tblPr") || isWord(row, u"tblGrid"))
            continue;
        if (!isWord(row, u"tr") || rowIndex >= table.rows.size())
            return false;
        const auto &sourceRow = table.rows.at(rowIndex);
        if (sourceRow.keepOnPage && (!inBody || sourceRow.heightRule == TableRowHeightRule::Minimum))
            return false;
        const auto &gridRow = grid->at(rowIndex);
        qsizetype cellIndex = 0;
        for (auto cell = row.firstChildElement(); !cell.isNull(); cell = cell.nextSiblingElement()) {
            if (isWord(cell, u"trPr") || isWord(cell, u"tblPrEx"))
                continue;
            if (!isWord(cell, u"tc") || cellIndex >= gridRow.size())
                return false;
            const auto &slot = gridRow.at(cellIndex++);
            const auto &sourceCell = table.rows.at(slot.row).cells.at(slot.index);
            const bool continuation = slot.row != rowIndex;
            if (!matchesGridCell(cell, sourceCell, continuation))
                return false;
            if (continuation) {
                // The editable cell owns the text at the start of the merge.
                // Only empty continuation cells can share that position.
                for (auto item = cell.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
                    if (isWord(item, u"tcPr"))
                        continue;
                    if (!isWord(item, u"p"))
                        return false;
                    for (auto part = item.firstChildElement(); !part.isNull(); part = part.nextSiblingElement()) {
                        if (!isWord(part, u"pPr") || !child(part, u"sectPr").isNull())
                            return false;
                    }
                }
                continue;
            }
            const auto &contents = sourceCell.content.blocks;
            qsizetype index = 0;
            for (auto item = cell.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
                if (isWord(item, u"tcPr"))
                    continue;
                if (index >= contents.size())
                    return false;
                const auto &content = contents.at(index++);
                if (isWord(item, u"tbl")) {
                    const auto *nested = std::get_if<std::shared_ptr<const Table>>(&content);
                    if (!nested || !isEditableTable(item, **nested, styles))
                        return false;
                } else if (!isWord(item, u"p") || !simpleParagraph(item, styles)
                           || !child(child(item, u"pPr"), u"sectPr").isNull()) {
                    return false;
                }
            }
            if (!index)
                return false;
        }
        if (cellIndex != gridRow.size())
            return false;
        ++rowIndex;
    }
    return rowIndex == table.rows.size();
}

void bindEditableTable(Table &table, const QDomElement &element, const Styles &styles,
                       QList<TableSource> &tables, QList<BlockSource> &paragraphs, QList<RunSource> &runs)
{
    table.sourceIndex = int(tables.size());
    tables.append({element, int(table.rows.size()), int(table.columns.size())});
    qsizetype rowIndex = 0;
    for (auto row = element.firstChildElement(); !row.isNull(); row = row.nextSiblingElement()) {
        if (!isWord(row, u"tr"))
            continue;
        auto &cells = table.rows[rowIndex].cells;
        int cellIndex = 0;
        int sourceIndex = -1;
        for (auto sourceCell = row.firstChildElement(); !sourceCell.isNull(); sourceCell = sourceCell.nextSiblingElement()) {
            if (!isWord(sourceCell, u"tc"))
                continue;
            ++sourceIndex;
            const auto merge = child(child(sourceCell, u"tcPr"), u"vMerge");
            if (!merge.isNull() && attr(merge, u"val") != u"restart")
                continue;
            auto &entry = cells[cellIndex++];
            entry.format.setProperty(TableSourceRow, int(rowIndex));
            entry.format.setProperty(TableSourceCell, sourceIndex);
            auto &blocks = entry.content.blocks;
            qsizetype index = 0;
            for (auto item = sourceCell.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
                if (isWord(item, u"tcPr"))
                    continue;
                auto &block = blocks[index++];
                if (auto *nested = std::get_if<std::shared_ptr<const Table>>(&block)) {
                    auto inner = std::make_shared<Table>(**nested);
                    bindEditableTable(*inner, item, styles, tables, paragraphs, runs);
                    *nested = std::move(inner);
                } else {
                    auto &paragraph = std::get<Paragraph>(block);
                    paragraph.sourceIndex = int(paragraphs.size());
                    paragraph.runs = readEditableRuns(item, styles, paragraph.textFormat, runs);
                    paragraphs.append({item, {}});
                }
            }
        }
        ++rowIndex;
    }
}

}
