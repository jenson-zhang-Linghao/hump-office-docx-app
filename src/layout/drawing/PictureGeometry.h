#pragma once

#include "model/inline/Picture.h"
#include <QTransform>

class QPainter;

namespace PictureGeometry {

qreal normalizedAngle(qreal angle);
QTransform rotationAround(QPointF center, qreal angle);
QRectF bounds(const QRectF &rect, qreal angle);
QSizeF fittedSize(QSizeF size, QSizeF limit, qreal angle = 0);
void paint(QPainter &painter, const QRectF &rect, const Picture &picture);

}
