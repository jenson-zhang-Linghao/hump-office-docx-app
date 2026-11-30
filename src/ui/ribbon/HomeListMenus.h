#pragma once

class QAction;
class QMenu;
class PagedEditor;
class QWidget;

void populateHomeLists(QWidget &window, PagedEditor &editor, QMenu &bullets, QMenu &numbering, QMenu &multilevel,
                       QAction &toggleBullets, QAction &toggleNumbering);
