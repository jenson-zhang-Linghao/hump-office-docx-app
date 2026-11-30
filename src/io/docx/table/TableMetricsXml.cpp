#include "io/docx/table/TableMetricsXml.h"
#include "io/docx/DocxXml.h"
#include "layout/table/TableWidths.h"

namespace Docx {
using namespace Qt::StringLiterals;

namespace {

const QString TableOrder = u"|tblStyle|tblpPr|tblOverlap|bidiVisual|tblStyleRowBandSize|tblStyleColBandSize|tblW|jc|tblCellSpacing|tblInd|tblBorders|shd|tblLayout|tblCellMar|tblLook|tblCaption|tblDescription|tblPrChange|"_s;
const QString RowOrder = u"|cnfStyle|divId|gridBefore|gridAfter|wBefore|wAfter|cantSplit|trHeight|tblHeader|tblCellSpacing|jc|hidden|ins|del|trPrChange|"_s;
const QString CellOrder = u"|cnfStyle|tcW|gridSpan|hMerge|vMerge|tcBorders|shd|noWrap|tcMar|textDirection|tcFitText|vAlign|hideMark|headers|cellIns|cellDel|cellMerge|tcPrChange|"_s;

QDomElement property(QDomDocument &xml, QDomElement parent, QStringView name, QStringView order)
{
    if (const auto found = child(parent, name); !found.isNull())
        return found;
    auto node = createWord(xml, name);
    const auto index = [&](QStringView tag) { return order.indexOf(u'|' + tag.toString() + u'|'); };
    for (auto after = parent.firstChildElement(); !after.isNull(); after = after.nextSiblingElement()) {
        if (index(localName(after.tagName())) > index(name)) {
            parent.insertBefore(node, after);
            return node;
        }
    }
    parent.appendChild(node);
    return node;
}

QDomElement container(QDomDocument &xml, QDomElement parent, QStringView name)
{
    if (const auto node = child(parent, name); !node.isNull())
        return node;
    auto node = createWord(xml, name);
    if (const auto exception = child(parent, u"tblPrEx"); !exception.isNull())
        parent.insertAfter(node, exception);
    else
        parent.insertBefore(node, parent.firstChild());
    return node;
}

QString twips(qreal pixels)
{
    return QString::number(qRound(pixels / Twip));
}

bool writeTableProperties(QDomDocument &xml, QDomElement table, const Table &model, const TableWidths &widths)
{
    const auto &format = model.format;
    const int edits = format.intProperty(TableMetricEdits);
    if (!edits)
        return false;
    auto properties = container(xml, table, u"tblPr");
    if (edits & TableMetrics::Width) {
        auto width = property(xml, properties, u"tblW", TableOrder);
        const auto length = format.width();
        const bool percentage = length.type() == QTextLength::PercentageLength;
        setAttr(width, u"type", percentage ? u"pct"_s : u"dxa"_s);
        setAttr(width, u"w", percentage ? QString::number(qRound(length.rawValue() * 50)) : twips(widths.content));
        if (percentage && !format.leftMargin())
            properties.removeChild(child(properties, u"tblInd"));
    }
    if (edits & TableMetrics::Alignment) {
        auto alignment = property(xml, properties, u"jc", TableOrder);
        setAttr(alignment, u"val", format.alignment().testFlag(Qt::AlignRight) ? u"right"_s
            : format.alignment().testFlag(Qt::AlignHCenter) ? u"center"_s : u"left"_s);
    }
    if (edits & TableMetrics::Indent) {
        auto indent = property(xml, properties, u"tblInd", TableOrder);
        setAttr(indent, u"type", u"dxa"_s);
        setAttr(indent, u"w", twips(format.leftMargin()));
    }
    if (edits & TableMetrics::Layout) {
        auto layout = property(xml, properties, u"tblLayout", TableOrder);
        setAttr(layout, u"type", format.boolProperty(TableAutoFitMode) ? u"autofit"_s : u"fixed"_s);
    }
    if (edits & (TableMetrics::Width | TableMetrics::Columns)) {
        auto grid = createWord(xml, u"tblGrid");
        for (const auto &column : widths.columns) {
            auto node = createWord(xml, u"gridCol");
            setAttr(node, u"w", twips(column.rawValue()));
            grid.appendChild(node);
        }
        const auto previous = child(table, u"tblGrid");
        if (previous.isNull())
            table.insertAfter(grid, properties);
        else
            table.replaceChild(grid, previous);
    }
    return true;
}

void writeRowMetrics(QDomDocument &xml, QDomElement row, const TableRow &data, bool headerChanged, bool repeat)
{
    if (headerChanged) {
        auto properties = container(xml, row, u"trPr");
        if (repeat) {
            auto header = property(xml, properties, u"tblHeader", RowOrder);
            setAttr(header, u"val", u"1"_s);
        } else {
            properties.removeChild(child(properties, u"tblHeader"));
        }
    }
    for (const auto &cell : data.cells) {
        if (!(cell.format.intProperty(TableCellMetricEdits) & TableMetrics::Height))
            continue;
        auto properties = container(xml, row, u"trPr");
        const auto rule = TableRowHeightRule(cell.format.intProperty(TableCellHeightRule));
        if (rule == TableRowHeightRule::Auto) {
            properties.removeChild(child(properties, u"trHeight"));
        } else {
            auto height = property(xml, properties, u"trHeight", RowOrder);
            setAttr(height, u"val", twips(cell.format.doubleProperty(TableCellMinimumHeight)));
            setAttr(height, u"hRule", rule == TableRowHeightRule::Exact ? u"exact"_s : u"atLeast"_s);
        }
        break;
    }
}

void writeCellMetrics(QDomDocument &xml, QDomElement cell, const QTextTableCellFormat &format,
                      const TableWidths &widths, int column, int span, bool writeWidth)
{
    const int edits = format.intProperty(TableCellMetricEdits);
    if (!writeWidth && !(edits & (TableMetrics::Margins | TableMetrics::Vertical)))
        return;
    auto properties = container(xml, cell, u"tcPr");
    if (writeWidth) {
        auto width = property(xml, properties, u"tcW", CellOrder);
        setAttr(width, u"type", u"dxa"_s);
        setAttr(width, u"w", twips(widths.widthOf(column, span)));
    }
    if (edits & TableMetrics::Margins) {
        auto margins = property(xml, properties, u"tcMar", CellOrder);
        while (!margins.firstChild().isNull())
            margins.removeChild(margins.firstChild());
        for (const auto &[side, value] : {std::pair{u"top", format.topPadding()}, {u"left", format.leftPadding()},
                                         {u"bottom", format.bottomPadding()}, {u"right", format.rightPadding()}}) {
            auto margin = createWord(xml, side);
            setAttr(margin, u"type", u"dxa"_s);
            setAttr(margin, u"w", twips(value));
            margins.appendChild(margin);
        }
    }
    if (edits & TableMetrics::Vertical) {
        auto alignment = property(xml, properties, u"vAlign", CellOrder);
        setAttr(alignment, u"val", format.verticalAlignment() == QTextCharFormat::AlignBottom ? u"bottom"_s
            : format.verticalAlignment() == QTextCharFormat::AlignMiddle ? u"center"_s : u"top"_s);
    }
}

}

bool writeTableMetrics(QDomDocument &xml, QDomElement table, const Table &model, const TableWidths &widths,
                       const TableGrid &grid, bool fresh)
{
    const int edits = model.format.intProperty(TableMetricEdits);
    const bool headerChanged = (edits & TableMetrics::Header) || (fresh && model.headerRows > 0);
    const bool writeWidths = edits & (TableMetrics::Width | TableMetrics::Columns);
    bool changed = writeTableProperties(xml, table, model, widths) || headerChanged;
    int row = 0;
    for (auto element = table.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        if (!isWord(element, u"tr"))
            continue;
        writeRowMetrics(xml, element, model.rows.at(row), headerChanged, row < model.headerRows);
        int index = 0;
        for (auto item = element.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (!isWord(item, u"tc"))
                continue;
            const auto slot = grid.at(row).at(index++);
            const auto &cell = model.rows.at(slot.row).cells.at(slot.index);
            changed |= cell.format.intProperty(TableCellMetricEdits) != 0;
            writeCellMetrics(xml, item, cell.format, widths, cell.column, cell.columnSpan, writeWidths);
        }
        ++row;
    }
    return changed;
}

}
