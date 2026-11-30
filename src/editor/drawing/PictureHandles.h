#pragma once

#include <QRectF>
#include <optional>

class QPainter;

enum class PictureHandle { TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left, Rotate };

namespace PictureHandles {

std::optional<PictureHandle> at(QPointF point, const QRectF &rect, qreal angle);
bool onFrame(QPointF point, const QRectF &rect, qreal angle);
Qt::CursorShape cursorShape(PictureHandle handle, qreal angle);
QRectF resize(const QRectF &rect, PictureHandle handle, QPointF delta, qreal angle, bool lockAspect, QSizeF limit);
void paint(QPainter &painter, const QRectF &rect, qreal angle);

}
