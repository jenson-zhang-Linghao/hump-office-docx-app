#pragma once

#include "model/document/Story.h"
#include "model/inline/PictureAnchor.h"

inline constexpr int MaxTableDepth = 32;
inline constexpr int MaxTableColumns = 256;
inline constexpr int MaxTableCells = 100'000;
inline constexpr int TableStructureChanged = QTextFormat::UserProperty + 34;
inline constexpr int TableSourceRow = QTextFormat::UserProperty + 35;
inline constexpr int TableSourceCell = QTextFormat::UserProperty + 36;
inline constexpr int TableMetricEdits = QTextFormat::UserProperty + 37;
inline constexpr int TableCellMetricEdits = QTextFormat::UserProperty + 38;
inline constexpr int TableCellHeightRule = QTextFormat::UserProperty + 39;
inline constexpr int TableAutoFitMode = QTextFormat::UserProperty + 40;
inline constexpr int TableCellMinimumHeight = QTextFormat::UserProperty + 22;
inline constexpr int TableFloatingPlacement = QTextFormat::UserProperty + 56;
inline constexpr int TableSplitTopPadding = QTextFormat::UserProperty + 59;
inline constexpr int TableHideEndMark = QTextFormat::UserProperty + 63;

enum class TableRowHeightRule { Auto, Minimum, Exact };

namespace TableMetrics {
enum TableEditFlag { Width = 1, Columns = 2, Alignment = 4, Header = 8, Layout = 16, Indent = 32 };
enum CellEditFlag { Height = 1, Margins = 2, Vertical = 4 };
}

struct TableColumn
{
    qreal gridWidth = 0;
    // The last explicit single-column cell width in the DOCX grid.
    QTextLength preferredWidth;
};

struct TableCell
{
    int column = 0;
    int columnSpan = 1;
    int rowSpan = 1;
    QTextTableCellFormat format;
    QTextLength preferredWidth;
    Story content{StoryKind::Cell};
};

struct TableRow
{
    QList<TableCell> cells;
    TableRowHeightRule heightRule = TableRowHeightRule::Auto;
    qreal height = 0;
    bool keepOnPage = false;
    bool header = false;
};

struct Table
{
    struct Placement
    {
        AnchorAxis horizontal{AnchorReference::Column};
        AnchorAxis vertical{AnchorReference::Margin};
        QMarginsF distance;

        bool operator==(const Placement &) const = default;
    };

    QList<TableColumn> columns;
    QList<TableRow> rows;
    QTextTableFormat format;
    QTextLength indent;
    QString styleId;
    int headerRows = 0;
    int sourceIndex = -1;
    std::optional<Placement> placement;

    bool isEmpty() const { return rows.isEmpty() || columns.isEmpty(); }
};

Q_DECLARE_METATYPE(Table::Placement)
