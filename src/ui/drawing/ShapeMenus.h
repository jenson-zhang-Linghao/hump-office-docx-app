#pragma once

class PagedEditor;
class QMenu;

namespace ShapeMenus {

void populateInsertMenu(QMenu &menu, PagedEditor &editor);
void populatePaintMenu(QMenu &menu, PagedEditor &editor, bool outline);

}
