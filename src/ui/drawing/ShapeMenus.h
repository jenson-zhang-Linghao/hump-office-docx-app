#pragma once

class QAction;
class PagedEditor;
class QMenu;
class QWidget;

namespace ShapeMenus {

struct Commands
{
    QMenu *preset;
    QMenu *styles;
    QMenu *fill;
    QMenu *outline;
    QMenu *direction;
    QMenu *alignment;
    QAction *text;
};

void populateInsertMenu(QMenu &menu, PagedEditor &editor);
void populateTextBoxMenu(QMenu &menu, PagedEditor &editor);
void populatePaintMenu(QMenu &menu, PagedEditor &editor, bool outline);
Commands create(QWidget &parent, PagedEditor &editor);

}
