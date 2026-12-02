#include "io/doc/DocTable.h"
#include "io/doc/DocFormatting.h"
#include "io/doc/DocXml.h"

#include <QSet>
#include <array>
#include <cmath>

namespace LegacyDoc {
namespace {

void writeBorders(QDomElement target, Bytes data, int count, bool modern)
{
    const std::array names{u"top", u"left", u"bottom", u"right", u"insideH", u"insideV"};
    const QStringList kinds{u"nil"_s,u"single"_s,u"thick"_s,u"double"_s,u"single"_s,u"hair"_s,
        u"dotted"_s,u"dashed"_s,u"dotDash"_s,u"dotDotDash"_s,u"triple"_s};
    const int step = modern ? 8 : 4;
    for (int i = 0; i < count && data.has(i * step, step); ++i) {
        const int offset = i * step;
        const int format = offset + (modern ? 4 : 0);
        const auto type = data.u8(format + 1);
        auto line = wordElement(target, names[i]);
        wordAttr(line, u"val", kinds.value(type, type == 255 ? u"nil"_s : u"single"_s));
        wordAttr(line, u"sz", data.u8(format));
        wordAttr(line, u"color", modern ? colorRef(data, offset) : indexedColor(data.u8(offset + 2)));
    }
}

void insertCellProperties(QDomElement cell, QDomElement properties)
{
    if (cell.firstChild().isNull())
        cell.appendChild(properties);
    else
        cell.insertBefore(properties, cell.firstChild());
    if (cell.lastChildElement().tagName() != u"w:p")
        wordElement(cell, u"p");
}

}

bool hasParagraphContent(QDomElement paragraph)
{
    for (auto node = paragraph.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (node.tagName() != u"w:pPr")
            return true;
    }
    return false;
}

DocTable::DocTable(QDomElement parent) : m_table(wordElement(parent, u"tbl")) {}

QDomElement DocTable::activeCell()
{
    if (m_cell.isNull())
        m_cell = m_table.ownerDocument().createElement(u"w:tc"_s);
    return m_cell;
}

void DocTable::endCell()
{
    m_cells.append(activeCell());
    m_cell = {};
}

void DocTable::endRow(Properties properties)
{
    if (!m_cell.isNull())
        endCell();
    Row row;
    row.cells = std::exchange(m_cells, {});
    row.properties = std::move(properties);
    auto definition = property(row.properties, 0xd608);
    const int count = definition.has(0, 3) ? definition.u8(0) : 0;
    row.edges.append(0);
    const int descriptor = 1 + (count + 1) * 2;
    if (count > 0 && count <= 63 && definition.has(0, descriptor)) {
        const int origin = definition.i16(1);
        for (int i = 0; i < count; ++i) {
            row.edges.append(qMax(row.edges.last() + 1, definition.i16(3 + 2 * i) - origin));
            if (definition.has(descriptor + i * 20, 20)) {
                row.flags.insert(i, definition.u16(descriptor + i * 20));
                row.borders.insert(i, definition.slice(descriptor + i * 20 + 4, 16));
            }
        }
    }
    while (row.edges.size() <= row.cells.size())
        row.edges.append(row.edges.last() + 1440);
    while (row.cells.size() + 1 < row.edges.size())
        row.cells.append(m_table.ownerDocument().createElement(u"w:tc"_s));
    for (const auto &[code, data] : std::as_const(row.properties)) {
        if (code == 0xd62b && data.size() == 2) {
            auto &flag = row.flags[data.u8(0)];
            flag = (flag & ~0x60) | ((data.u8(1) & 3) << 5);
        }
        if (code == 0xd62c && data.size() == 3) {
            const auto end = qMin<int>(data.u8(1), row.cells.size());
            for (int i = data.u8(0); i < end; ++i) {
                auto &flag = row.flags[i];
                flag = (flag & ~0x180) | ((data.u8(2) & 3) << 7);
            }
        }
    }
    if (!row.cells.isEmpty())
        m_rows.append(std::move(row));
}

void DocTable::finish()
{
    if (!m_cell.isNull() || !m_cells.isEmpty())
        endRow({});
    if (m_rows.isEmpty()) {
        m_table.parentNode().removeChild(m_table);
        return;
    }
    QSet<int> allEdges;
    for (const auto &row : std::as_const(m_rows))
        for (const int edge : row.edges)
            allEdges.insert(edge);
    auto grid = allEdges.values();
    std::sort(grid.begin(), grid.end());
    const auto &first = m_rows.first().properties;
    auto properties = wordElement(m_table, u"tblPr");
    auto width = wordElement(properties, u"tblW");
    wordAttr(width, u"type", u"dxa"_s);
    wordAttr(width, u"w", grid.last());
    const auto indent = property(first, 0x9601);
    if (indent.has(0, 2)) {
        const auto gap = property(first, 0x9602);
        auto node = wordElement(properties, u"tblInd");
        wordAttr(node, u"type", u"dxa"_s);
        wordAttr(node, u"w", indent.i16(0) + (gap.has(0, 2) ? gap.i16(0) : 0));
    }
    const auto modern = property(first, 0xd613);
    const auto old = property(first, 0xd605);
    if (!modern.empty() || !old.empty())
        writeBorders(wordElement(properties, u"tblBorders"), modern.empty() ? old : modern, 6, !modern.empty());
    auto layout = wordElement(properties, u"tblLayout");
    wordAttr(layout, u"type", u"fixed"_s);
    auto gridNode = wordElement(m_table, u"tblGrid");
    for (qsizetype i = 1; i < grid.size(); ++i)
        wordAttr(wordElement(gridNode, u"gridCol"), u"w", grid[i] - grid[i - 1]);

    QSet<QPair<int, int>> merging;
    for (const auto &row : std::as_const(m_rows)) {
        QSet<QPair<int, int>> continued;
        auto tr = wordElement(m_table, u"tr");
        auto trPr = wordElement(tr, u"trPr");
        const auto height = property(row.properties, 0x9407);
        const bool fixedHeight = height.has(0, 2) && height.i16(0);
        if (!fixedHeight && m_table.parentNode().toElement().tagName() == u"w:body"
            && byteProperty(row.properties, 0x3466, byteProperty(row.properties, 0x3403)) == 1)
            wordElement(trPr, u"cantSplit");
        if (fixedHeight) {
            auto node = wordValue(trPr, u"trHeight", std::abs(int(height.i16(0))));
            wordAttr(node, u"hRule", height.i16(0) < 0 ? u"exact"_s : u"atLeast"_s);
        }
        if (byteProperty(row.properties, 0x3404) == 1)
            wordElement(trPr, u"tblHeader");
        for (qsizetype i = 0; i < row.cells.size(); ++i) {
            const auto left = int(std::lower_bound(grid.cbegin(), grid.cend(), row.edges[i]) - grid.cbegin());
            const auto right = int(std::lower_bound(grid.cbegin(), grid.cend(), row.edges[i + 1]) - grid.cbegin());
            const auto key = qMakePair(left, right);
            const auto flags = row.flags.value(i);
            auto cell = row.cells.at(i);
            const auto cellPr = cell.ownerDocument().createElement(u"w:tcPr"_s);
            auto width = wordElement(cellPr, u"tcW");
            wordAttr(width, u"type", u"dxa"_s);
            wordAttr(width, u"w", row.edges[i + 1] - row.edges[i]);
            if (right - left > 1)
                wordValue(cellPr, u"gridSpan", right - left);
            const bool empty = cell.elementsByTagName(u"w:drawing"_s).isEmpty()
                && cell.elementsByTagName(u"w:tbl"_s).isEmpty() && cell.text().isEmpty();
            if ((flags & 0x60) == 0x60 || ((flags & 0x60) == 0x20 && merging.contains(key) && empty)) {
                wordValue(cellPr, u"vMerge", (flags & 0x60) == 0x60 ? u"restart"_s : u"continue"_s);
                continued.insert(key);
            }
            const auto borders = row.borders.value(i);
            if (!borders.empty())
                writeBorders(wordElement(cellPr, u"tcBorders"), borders, 4, false);
            const auto vertical = (flags >> 7) & 3;
            if (vertical == 1 || vertical == 2)
                wordValue(cellPr, u"vAlign", vertical == 1 ? u"center"_s : u"bottom"_s);
            insertCellProperties(cell, cellPr);
            tr.appendChild(cell);
        }
        if (row.edges.last() < grid.last()) {
            // Binary rows may stop at different right edges. The Qt editor needs a complete grid.
            // A borderless trailing cell preserves the shorter row's visible width.
            const auto start = std::lower_bound(grid.cbegin(), grid.cend(), row.edges.last());
            const auto span = grid.cend() - start - 1;
            auto cell = wordElement(tr, u"tc");
            auto properties = wordElement(cell, u"tcPr");
            auto width = wordElement(properties, u"tcW");
            wordAttr(width, u"type", u"dxa"_s);
            wordAttr(width, u"w", grid.last() - row.edges.last());
            if (span > 1)
                wordValue(properties, u"gridSpan", span);
            auto borders = wordElement(properties, u"tcBorders");
            for (const auto side : {u"top", u"right", u"bottom", u"left"})
                wordAttr(wordElement(borders, side), u"val", u"nil"_s);
            wordElement(cell, u"p");
        }
        merging = std::move(continued);
    }
}

}
