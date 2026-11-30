#pragma once

#include <QColor>
#include <functional>

class QMenu;

enum class RibbonColorPalette { Highlight, Shading, Font, Border };

void populateRibbonColors(QMenu &menu, RibbonColorPalette kind,
                          std::function<void(QColor)> apply, std::function<QColor()> current);
