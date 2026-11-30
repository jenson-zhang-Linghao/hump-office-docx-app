#include "layout/drawing/PictureGeometry.h"
#include "layout/drawing/ShapeGeometry.h"

#include <QPainter>
#include <cmath>

namespace PictureGeometry {

qreal normalizedAngle(qreal angle)
{
    if (!std::isfinite(angle))
        return 0;
    angle = std::fmod(angle, 360.0);
    return angle < 0 ? angle + 360 : angle;
}

QTransform rotationAround(QPointF center, qreal angle)
{
    return QTransform().translate(center.x(), center.y()).rotate(angle).translate(-center.x(), -center.y());
}

QRectF bounds(const QRectF &rect, qreal angle)
{
    return rotationAround(rect.center(), angle).mapRect(rect);
}

QSizeF fittedSize(QSizeF size, QSizeF limit, qreal angle)
{
    const auto extent = bounds(QRectF(QPointF(), size), angle).size();
    qreal scale = 1;
    if (limit.width() > 0 && extent.width() > limit.width())
        scale = limit.width() / extent.width();
    if (limit.height() > 0 && extent.height() > limit.height())
        scale = qMin(scale, limit.height() / extent.height());
    return size * scale;
}

void paint(QPainter &painter, const QRectF &rect, const Picture &picture)
{
    if (picture.hidden || rect.isEmpty())
        return;
    painter.save();
    painter.translate(rect.center());
    painter.rotate(picture.rotation);
    painter.scale(picture.flipHorizontal ? -1 : 1, picture.flipVertical ? -1 : 1);
    const QRectF frame(-rect.width() / 2, -rect.height() / 2, rect.width(), rect.height());
    if (picture.shape) {
        ShapeGeometry::paint(painter, frame, *picture.shape);
    } else {
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(frame, picture.image);
    }
    painter.restore();
}

}
