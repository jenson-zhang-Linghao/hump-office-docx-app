#include "editor/drawing/PictureHandles.h"
#include "layout/drawing/PictureGeometry.h"

#include <QPainter>
#include <QtMath>
#include <array>
#include <cmath>

namespace {

constexpr std::array<QPointF, 8> Directions{{{-1, -1}, {0, -1}, {1, -1}, {1, 0},
                                            {1, 1}, {0, 1}, {-1, 1}, {-1, 0}}};
constexpr qreal HandleRadius = 4;
constexpr qreal RotationStem = 23;

QPointF handlePoint(const QRectF &rect, PictureHandle handle)
{
    if (handle == PictureHandle::Rotate)
        return {rect.center().x(), rect.top() - RotationStem};
    const auto direction = Directions.at(std::size_t(handle));
    return rect.center() + QPointF(direction.x() * rect.width() / 2, direction.y() * rect.height() / 2);
}

}

namespace PictureHandles {

std::optional<PictureHandle> at(QPointF point, const QRectF &rect, qreal angle)
{
    point = PictureGeometry::rotationAround(rect.center(), -angle).map(point);
    qreal distance = (HandleRadius + 3) * (HandleRadius + 3);
    std::optional<PictureHandle> result;
    for (int i = 0; i <= int(PictureHandle::Rotate); ++i) {
        const auto handle = PictureHandle(i);
        const auto delta = point - handlePoint(rect, handle);
        const qreal squared = QPointF::dotProduct(delta, delta);
        if (squared <= distance) {
            result = handle;
            distance = squared;
        }
    }
    return result;
}

bool onFrame(QPointF point, const QRectF &rect, qreal angle)
{
    constexpr qreal tolerance = 4;
    point = PictureGeometry::rotationAround(rect.center(), -angle).map(point);
    const auto outer = rect.adjusted(-tolerance, -tolerance, tolerance, tolerance);
    const auto inner = rect.adjusted(tolerance, tolerance, -tolerance, -tolerance);
    return outer.contains(point) && (inner.isEmpty() || !inner.contains(point));
}

Qt::CursorShape cursorShape(PictureHandle handle, qreal angle)
{
    if (handle == PictureHandle::Rotate)
        return Qt::OpenHandCursor;
    const auto direction = Directions.at(std::size_t(handle));
    const auto directionAngle = qRadiansToDegrees(std::atan2(direction.y(), direction.x())) + angle;
    const int axis = qRound(PictureGeometry::normalizedAngle(directionAngle) / 45) % 4;
    constexpr std::array shapes{Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
    return shapes.at(std::size_t(axis));
}

QRectF resize(const QRectF &rect, PictureHandle handle, QPointF delta, qreal angle, bool lockAspect, QSizeF limit)
{
    constexpr qreal minimum = 4;
    const auto direction = Directions.at(std::size_t(handle));
    const auto local = QTransform().rotate(-angle).map(delta);
    const qreal width = rect.width() + direction.x() * local.x();
    const qreal height = rect.height() + direction.y() * local.y();
    QSizeF size(qMax(minimum, width), qMax(minimum, height));
    if (lockAspect) {
        const qreal sx = width / rect.width();
        const qreal sy = height / rect.height();
        const qreal factor = qAbs(sx - 1) > qAbs(sy - 1) ? sx : sy;
        size = rect.size() * qMax(minimum / qMax(rect.width(), rect.height()), factor);
    }
    size = PictureGeometry::fittedSize(size, limit, angle);
    const auto shift = QPointF(direction.x() * (size.width() - rect.width()) / 2,
                               direction.y() * (size.height() - rect.height()) / 2);
    QRectF result(QPointF(), size);
    result.moveCenter(rect.center() + QTransform().rotate(angle).map(shift));
    return result;
}

void paint(QPainter &painter, const QRectF &rect, qreal angle)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(35, 87, 163), 1));
    const auto rotation = PictureGeometry::rotationAround(rect.center(), angle);
    painter.setBrush(Qt::NoBrush);
    painter.drawPolygon(rotation.map(QPolygonF(rect)));
    const auto rotate = rotation.map(handlePoint(rect, PictureHandle::Rotate));
    painter.drawLine(rotation.map(handlePoint(rect, PictureHandle::Top)), rotate);
    painter.setBrush(Qt::white);
    painter.drawEllipse(rotate, HandleRadius + 1, HandleRadius + 1);
    for (int i = 0; i < int(Directions.size()); ++i) {
        const auto point = rotation.map(handlePoint(rect, PictureHandle(i)));
        painter.drawRect(QRectF(point - QPointF(HandleRadius, HandleRadius), QSizeF(2 * HandleRadius, 2 * HandleRadius)));
    }
    painter.restore();
}

}
