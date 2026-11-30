#pragma once

#include "model/graphic/Shape.h"

#include <QPainterPath>

class QPainter;

namespace ShapeGeometry {

QPainterPath path(ShapePreset preset, const QRectF &rect);
void paint(QPainter &painter, const QRectF &rect, const GraphicShape &shape);

}
