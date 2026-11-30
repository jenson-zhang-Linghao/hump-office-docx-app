#pragma once

#include "model/table/Table.h"

#include <QMarginsF>
#include <QTextFormat>
#include <optional>

enum class TableSelectionScope { Cell, Row, Column, Table };
enum class TableAutoFit { Contents, Window, Fixed };

struct TableLayoutState
{
    int rows = 0;
    int columns = 0;
    int firstRow = 0;
    int rowCount = 0;
    int columnCount = 0;
    bool merge = false;
    bool split = false;
    int splitRows = 1;
    int splitColumns = 1;
    bool repeatHeader = false;
    bool canRepeatHeader = false;
    bool gridlines = false;
    std::optional<qreal> rowHeight;
    TableRowHeightRule rowHeightRule = TableRowHeightRule::Auto;
    std::optional<qreal> columnWidth;
    std::optional<Qt::Alignment> horizontal;
    std::optional<QTextCharFormat::VerticalAlignment> vertical;
    Qt::Alignment tableAlignment = Qt::AlignLeft;
    qreal width = 0;
    QMarginsF cellMargins;
};
