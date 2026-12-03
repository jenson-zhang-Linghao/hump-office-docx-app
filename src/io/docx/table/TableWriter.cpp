#include "io/docx/table/DocxTable.h"
#include "io/docx/table/TableMetricsXml.h"
#include "io/docx/DocxXml.h"
#include "layout/table/TableWidths.h"
#include "model/table/CellBorders.h"

namespace Docx {
using namespace Qt::StringLiterals;

static QList<QDomElement> wordChildren(const QDomElement &parent, QStringView name)
{
    QList<QDomElement> elements;
    for (auto element = parent.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        if (isWord(element, name))
            elements.append(element);
    }
    return elements;
}

static QList<QDomElement> cellContents(const QDomElement &cell)
{
    QList<QDomElement> contents;
    for (auto item = cell.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, u"p") || isWord(item, u"tbl"))
            contents.append(item);
    }
    return contents;
}

static QDomElement createTable(QDomDocument &xml, const Table &table, const TableWidths &widths, const TableGrid &cells)
{
    auto result = createWord(xml, u"tbl");
    auto properties = createWord(xml, u"tblPr");
    result.appendChild(properties);
    auto width = createWord(xml, u"tblW");
    setAttr(width, u"w", u"5000"_s);
    setAttr(width, u"type", u"pct"_s);
    properties.appendChild(width);
    auto borders = createWord(xml, u"tblBorders");
    const auto &cellFormat = table.rows.first().cells.first().format;
    const int borderSize = qMax(1, qRound(cellFormat.topBorder() * 6));
    const auto borderColor = cellFormat.topBorderBrush().color().name().mid(1).toUpper();
    for (const auto edge : {u"top", u"left", u"bottom", u"right", u"insideH", u"insideV"}) {
        auto border = createWord(xml, edge);
        setAttr(border, u"val", u"single"_s);
        setAttr(border, u"sz", QString::number(borderSize));
        setAttr(border, u"color", borderColor);
        borders.appendChild(border);
    }
    properties.appendChild(borders);
    auto layout = createWord(xml, u"tblLayout");
    setAttr(layout, u"type", u"fixed"_s);
    properties.appendChild(layout);
    auto margins = createWord(xml, u"tblCellMar");
    for (const auto edge : {u"top", u"left", u"bottom", u"right"}) {
        auto margin = createWord(xml, edge);
        setAttr(margin, u"w", QString::number(qRound(table.format.cellPadding() / Twip)));
        setAttr(margin, u"type", u"dxa"_s);
        margins.appendChild(margin);
    }
    properties.appendChild(margins);
    auto grid = createWord(xml, u"tblGrid");
    for (const auto column : widths.columns) {
        auto columnNode = createWord(xml, u"gridCol");
        setAttr(columnNode, u"w", QString::number(qMax(1, qRound(column.rawValue() / Twip))));
        grid.appendChild(columnNode);
    }
    result.appendChild(grid);
    for (qsizetype row = 0; row < cells.size(); ++row) {
        auto rowNode = createWord(xml, u"tr");
        for (const auto &slot : cells.at(row)) {
            const auto &cell = table.rows.at(slot.row).cells.at(slot.index);
            const bool continuation = slot.row != row;
            auto cellNode = createWord(xml, u"tc");
            auto properties = createWord(xml, u"tcPr");
            if (cell.columnSpan > 1) {
                auto span = createWord(xml, u"gridSpan");
                setAttr(span, u"val", QString::number(cell.columnSpan));
                properties.appendChild(span);
            }
            if (cell.rowSpan > 1) {
                auto merge = createWord(xml, u"vMerge");
                if (!continuation)
                    setAttr(merge, u"val", u"restart"_s);
                properties.appendChild(merge);
            }
            if (cell.format.boolProperty(TableHideEndMark))
                properties.appendChild(createWord(xml, u"hideMark"));
            if (properties.hasChildNodes())
                cellNode.appendChild(properties);
            if (continuation)
                cellNode.appendChild(createWord(xml, u"p"));
            rowNode.appendChild(cellNode);
        }
        result.appendChild(rowNode);
    }
    return result;
}

static void rewriteCellBorders(QDomDocument &xml, QDomElement cell, const QTextTableCellFormat &format, int mask)
{
    auto properties = child(cell, u"tcPr");
    if (properties.isNull()) {
        properties = createWord(xml, u"tcPr");
        cell.insertBefore(properties, cell.firstChild());
    }
    auto borders = child(properties, u"tcBorders");
    if (borders.isNull()) {
        borders = createWord(xml, u"tcBorders");
        auto after = properties.firstChildElement();
        while (!after.isNull() && (isWord(after, u"cnfStyle") || isWord(after, u"tcW")
               || isWord(after, u"gridSpan") || isWord(after, u"hMerge") || isWord(after, u"vMerge")))
            after = after.nextSiblingElement();
        if (after.isNull())
            properties.appendChild(borders);
        else
            properties.insertBefore(borders, after);
    }
    for (int edge = 0; edge < 6; ++edge) {
        if (!(mask & (1 << edge)))
            continue;
        auto name = CellBorders::Names[edge];
        if (edge == 1 && !child(borders, u"end").isNull())
            name = u"end";
        if (edge == 3 && !child(borders, u"start").isNull())
            name = u"start";
        const auto original = child(borders, name);
        auto node = createWord(xml, name);
        const auto pen = CellBorders::pen(format, edge);
        setAttr(node, u"val", pen.style() == Qt::NoPen ? u"nil"_s : pen.style() == Qt::DashLine ? u"dashed"_s
            : pen.style() == Qt::DotLine ? u"dotted"_s : u"single"_s);
        if (pen.style() != Qt::NoPen) {
            setAttr(node, u"sz", QString::number(qMax(1, qRound(pen.widthF() * 6))));
            setAttr(node, u"color", pen.color().name().mid(1).toUpper());
        }
        if (original.isNull())
            borders.appendChild(node);
        else
            borders.replaceChild(node, original);
    }
}

static void copyStructuralProperties(QDomDocument &xml, QDomElement &table, const Table &model,
                                     const TableGrid &grid, const TableWidths &widths, const TableSource &source)
{
    auto imported = xml.importNode(source.element, false).toElement();
    for (auto node = table.firstChild(); !node.isNull();) {
        const auto next = node.nextSibling();
        imported.appendChild(node);
        node = next;
    }
    table = imported;

    const auto tblPr = child(source.element, u"tblPr");
    if (!tblPr.isNull())
        table.replaceChild(xml.importNode(tblPr, true), child(table, u"tblPr"));
    const auto oldRows = wordChildren(source.element, u"tr");
    QList<QList<QDomElement>> oldCells;
    for (const auto &row : oldRows)
        oldCells.append(wordChildren(row, u"tc"));
    const auto rows = wordChildren(table, u"tr");
    for (qsizetype row = 0; row < rows.size(); ++row) {
        auto rowNode = rows.at(row);
        int originalRow = -1;
        for (const auto &cell : model.rows.at(row).cells) {
            if (cell.format.hasProperty(TableSourceRow)) {
                originalRow = cell.format.intProperty(TableSourceRow);
                break;
            }
        }
        if (const auto exceptions = child(oldRows.value(originalRow), u"tblPrEx"); !exceptions.isNull())
            rowNode.insertBefore(xml.importNode(exceptions, true), rowNode.firstChild());
        auto rowProperties = xml.importNode(child(oldRows.value(originalRow), u"trPr"), true).toElement();
        if (rowProperties.isNull())
            rowProperties = createWord(xml, u"trPr");
        auto header = child(rowProperties, u"tblHeader");
        if (row < model.headerRows) {
            if (header.isNull()) {
                header = createWord(xml, u"tblHeader");
                rowProperties.appendChild(header);
            }
            setAttr(header, u"val", u"1"_s);
        } else if (!header.isNull()) {
            rowProperties.removeChild(header);
        }
        const auto cells = wordChildren(rowNode, u"tc");
        if (rowProperties.hasChildNodes())
            rowNode.insertBefore(rowProperties, cells.first());
        for (qsizetype i = 0; i < cells.size(); ++i) {
            const auto slot = grid.at(row).at(i);
            const auto &cell = model.rows.at(slot.row).cells.at(slot.index);
            const auto &format = cell.format;
            if (!format.hasProperty(TableSourceRow) || !format.hasProperty(TableSourceCell))
                continue;
            auto cellNode = cells.at(i);
            const auto old = oldCells.value(format.intProperty(TableSourceRow)).value(format.intProperty(TableSourceCell));
            auto properties = xml.importNode(child(old, u"tcPr"), true).toElement();
            if (properties.isNull())
                continue;
            for (const auto tag : {u"tcW", u"gridSpan", u"hMerge", u"vMerge"})
                properties.removeChild(child(properties, tag));
            auto generated = child(cellNode, u"tcPr");
            auto cellWidth = createWord(xml, u"tcW");
            setAttr(cellWidth, u"type", u"dxa"_s);
            setAttr(cellWidth, u"w", QString::number(qRound(widths.widthOf(cell.column, cell.columnSpan) / Twip)));
            auto before = properties.firstChildElement();
            if (isWord(before, u"cnfStyle"))
                before = before.nextSiblingElement();
            properties.insertBefore(cellWidth, before);
            for (const auto tag : {u"gridSpan", u"vMerge"}) {
                const auto span = child(generated, tag);
                if (!span.isNull())
                    properties.insertBefore(span, before);
            }
            if (generated.isNull())
                cellNode.insertBefore(properties, cellNode.firstChild());
            else
                cellNode.replaceChild(properties, generated);
        }
    }
}

WrittenBlock writeTable(QDomDocument &xml, const Table &table, const QList<TableSource> &sources, qreal width,
                        const CellParagraphWriter &writeCellParagraph)
{
    const auto &format = table.format;
    const int index = table.sourceIndex;
    const auto *original = index >= 0 && index < sources.size() ? &sources.at(index) : nullptr;
    const auto *source = table.format.boolProperty(TableStructureChanged) ? nullptr : original;
    const auto grid = tableGrid(table);
    if (!grid || (source && (table.rows.size() != source->rows || table.columns.size() != source->columns)))
        return {};
    const auto widths = TableWidths::fit(table, width);
    auto result = source ? xml.importNode(source->element, true).toElement() : createTable(xml, table, widths, *grid);
    if (!source && original)
        copyStructuralProperties(xml, result, table, *grid, widths, *original);
    const auto originalRows = source ? wordChildren(source->element, u"tr") : QList<QDomElement>();
    const auto rows = wordChildren(result, u"tr");
    bool unchanged = source != nullptr;
    for (int row = 0; row < table.rows.size(); ++row) {
        const auto originalCells = source ? wordChildren(originalRows.at(row), u"tc") : QList<QDomElement>();
        const auto cells = wordChildren(rows.at(row), u"tc");
        const auto &rowCells = grid->at(row);
        if (cells.size() != rowCells.size())
            return {};
        for (qsizetype i = 0; i < rowCells.size(); ++i) {
            const auto &slot = rowCells.at(i);
            const auto &cell = table.rows.at(slot.row).cells.at(slot.index);
            const bool continuation = slot.row != row;
            if (source && !matchesGridCell(originalCells.at(i), cell, continuation))
                return {};
            int editedBorders = cell.format.intProperty(CellBorders::Edited);
            if (table.format.boolProperty(TableStructureChanged) && (!original || !cell.format.hasProperty(TableSourceCell))) {
                editedBorders |= 15;
                for (const int edge : {4, 5})
                    if (CellBorders::pen(cell.format, edge).style() != Qt::NoPen)
                        editedBorders |= 1 << edge;
            }
            if (editedBorders) {
                rewriteCellBorders(xml, cells.at(i), cell.format, continuation ? editedBorders & 15 : editedBorders);
                unchanged = false;
            }
            if (continuation)
                continue;
            const auto originals = source ? cellContents(originalCells.at(i)) : QList<QDomElement>();
            QList<QDomElement> contents;
            bool cellUnchanged = source != nullptr;
            for (const auto &block : cell.content.blocks) {
                WrittenBlock written;
                if (const auto *nested = std::get_if<std::shared_ptr<const Table>>(&block)) {
                    const auto &style = cell.format;
                    const auto padding = [&](int property) {
                        return style.hasProperty(property) ? style.doubleProperty(property) : format.cellPadding();
                    };
                    const qreal usable = widths.widthOf(cell.column, cell.columnSpan) - padding(QTextFormat::TableCellLeftPadding)
                        - padding(QTextFormat::TableCellRightPadding) - (style.leftBorder() + style.rightBorder()) / 2;
                    written = writeTable(xml, **nested, sources, qMax(1.0, usable), writeCellParagraph);
                } else {
                    const auto *protect = std::get_if<ProtectedBlock>(&block);
                    written = writeCellParagraph(protect ? protect->placeholder : std::get<Paragraph>(block));
                }
                if (written.element.isNull())
                    return {};
                cellUnchanged = cellUnchanged && !written.unchangedSource.isNull()
                    && written.unchangedSource == originals.value(contents.size());
                contents.append(written.element);
            }
            if (cellUnchanged && contents.size() == originals.size())
                continue;
            if (contents.isEmpty() || isWord(contents.last(), u"tbl"))
                contents.append(createWord(xml, u"p"));
            unchanged = false;
            auto output = cells.at(i);
            for (const auto &old : cellContents(output))
                output.removeChild(old);
            for (const auto &item : contents)
                output.appendChild(item);
        }
    }
    if (writeTableMetrics(xml, result, table, widths, *grid, !source))
        unchanged = false;
    return {result, unchanged ? source->element : QDomElement()};
}

}
