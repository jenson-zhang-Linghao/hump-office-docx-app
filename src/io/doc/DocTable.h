#pragma once

#include "io/doc/BinaryWord.h"
#include <QDomDocument>

namespace LegacyDoc {

class DocTable
{
public:
    explicit DocTable(QDomElement parent);
    QDomElement activeCell();
    void endCell();
    void endRow(Properties properties);
    void finish();

private:
    struct Row {
        QList<QDomElement> cells;
        Properties properties;
        QList<int> edges;
        QHash<int, quint16> flags;
        QHash<int, Bytes> borders;
    };

    QDomElement m_table, m_cell;
    QList<Row> m_rows;
    QList<QDomElement> m_cells;
};

bool hasParagraphContent(QDomElement paragraph);

}
