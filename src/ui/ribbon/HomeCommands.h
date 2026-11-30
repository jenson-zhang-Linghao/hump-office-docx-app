#pragma once

#include <QList>

class QAction;
class QMenu;
class PagedEditor;
class QWidget;

struct HomeCommands
{
    QAction *painter;
    QAction *continuousPainter;
    QAction *clearFormat;
    QAction *enclosed;
    QAction *sort;
    QAction *marks;
    QAction *toggleBullets;
    QAction *toggleNumbering;
    QMenu *letterCase;
    QMenu *highlight;
    QMenu *fontPalette;
    QMenu *textShading;
    QMenu *paragraphShading;
    QMenu *bullets;
    QMenu *numbering;
    QMenu *multilevel;
    QMenu *asian;
    QMenu *borders;
    QMenu *styles;
    QList<QAction *> styleCards;
};

HomeCommands createHomeCommands(QWidget &window, PagedEditor &editor);
