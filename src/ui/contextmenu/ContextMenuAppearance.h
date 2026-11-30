#pragma once

#include <QIcon>
#include <QStringView>

class QMenu;

namespace ContextMenuAppearance {
enum class Symbol { Delete, Font, Row, Column, Merge, Split, Wrap, Crop };

void style(QMenu &menu);
QIcon icon(QStringView name);
QIcon icon(Symbol symbol);
}
