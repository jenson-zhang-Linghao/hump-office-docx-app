#pragma once

#include <array>

class QAction;
class QDoubleSpinBox;
class QMenu;
class PagedEditor;
class QWidget;

struct TableRibbonCommands
{
    QMenu *selection;
    QMenu *deleteMenu;
    std::array<QAction *, 4> insert;
    QAction *merge;
    QAction *split;
    QMenu *autoFit;
    QDoubleSpinBox *height;
    QDoubleSpinBox *width;
    QAction *distributeRows;
    QAction *distributeColumns;
    std::array<QAction *, 9> alignment;
    QAction *repeatHeader;
    QMenu *more;
};

TableRibbonCommands createTableRibbon(QWidget &window, PagedEditor &editor, QAction &sort);
