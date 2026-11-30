#pragma once

#include "io/docx/DocxParagraph.h"
#include "model/table/Table.h"

#include <functional>
#include <optional>

namespace Docx {

struct TableSource
{
    QDomElement element;
    int rows;
    int columns;
};

struct TableGridCell
{
    qsizetype row;
    qsizetype index;
};

using TableGrid = QList<QList<TableGridCell>>;
std::optional<TableGrid> tableGrid(const Table &table);
bool matchesGridCell(const QDomElement &element, const TableCell &cell, bool continuation);

Table readTable(const QDomElement &element, const Styles &styles, const QString &partName);
bool isEditableTable(const QDomElement &element, const Table &table, const Styles &styles);
void bindEditableTable(Table &table, const QDomElement &element, const Styles &styles,
                       QList<TableSource> &tables, QList<BlockSource> &paragraphs, QList<RunSource> &runs);

using CellParagraphWriter = std::function<WrittenBlock(const Paragraph &)>;
WrittenBlock writeTable(QDomDocument &xml, const Table &table, const QList<TableSource> &sources, qreal width,
                        const CellParagraphWriter &writeCellParagraph);

}
