#pragma once

#include "io/docx/table/DocxTable.h"

namespace Docx {

class SourceIndex
{
public:
    bool detach(QList<BlockSource> &blocks, QList<RunSource> &runs, QList<TableSource> &tables);
    bool restore(const QDomElement &body, QList<BlockSource> &blocks, QList<RunSource> &runs,
                 QList<TableSource> &tables) const;

private:
    // Locations refer to the original, unmodified XML part.
    QList<QPair<int, int>> m_positions;
};

}
