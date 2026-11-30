#pragma once

#include "io/docx/table/DocxTable.h"

struct TableWidths;

namespace Docx {

bool writeTableMetrics(QDomDocument &xml, QDomElement table, const Table &model, const TableWidths &widths,
                       const TableGrid &grid, bool fresh);

}
