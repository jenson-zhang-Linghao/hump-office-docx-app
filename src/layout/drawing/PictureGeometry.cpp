#include "layout/drawing/PictureGeometry.h"
#include "layout/drawing/ShapeGeometry.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QtMath>
#include <cmath>

namespace {

void drawPicturePixels(QPainter &painter, const QRectF &frame, const QImage &image,
                       const PictureAppearance &appearance)
{
    if (image.isNull())
        return;
    const auto &crop = appearance.crop;
    const QRectF source(QRectF(QPointF(), image.size()).marginsRemoved(
        {crop.left() * image.width(), crop.top() * image.height(),
         crop.right() * image.width(), crop.bottom() * image.height()}));
    if (appearance.color == PictureColor::Original && appearance.brightness == 0 && appearance.contrast == 0) {
        painter.drawImage(frame, image, source);
        return;
    }

    const auto mapped = painter.deviceTransform().mapRect(frame).size();
    const QSize size(qBound(1, qRound(mapped.width()), qMin(2048, qCeil(source.width()))),
                     qBound(1, qRound(mapped.height()), qMin(2048, qCeil(source.height()))));
    using namespace Qt::StringLiterals;
    const auto key = u"humpword-picture:%1:%2:%3:%4:%5:%6:%7:%8:%9:%10"_s.arg(image.cacheKey())
        .arg(size.width()).arg(size.height()).arg(source.x(), 0, 'g', 12).arg(source.y(), 0, 'g', 12)
        .arg(source.width(), 0, 'g', 12).arg(source.height(), 0, 'g', 12)
        .arg(appearance.brightness).arg(appearance.contrast).arg(int(appearance.color));
    QPixmap display;
    if (!QPixmapCache::find(key, &display)) {
        QImage pixels(size, QImage::Format_ARGB32);
        if (pixels.isNull())
            return;
        pixels.fill(Qt::transparent);
        {
            QPainter resample(&pixels);
            resample.setRenderHint(QPainter::SmoothPixmapTransform);
            resample.drawImage(QRectF(QPointF(), size), image, source);
        }
        const auto correct = [&](int channel) {
            const qreal bright = qMin<qreal>(255, channel * (1 + appearance.brightness));
            return qBound(0, qRound((bright - 127.5) * (1 + appearance.contrast) + 127.5), 255);
        };
        for (int y = 0; y < pixels.height(); ++y) {
            auto *row = reinterpret_cast<QRgb *>(pixels.scanLine(y));
            for (int x = 0; x < pixels.width(); ++x) {
                const auto pixel = row[x];
                const int red = correct(qRed(pixel)), green = correct(qGreen(pixel)), blue = correct(qBlue(pixel));
                if (appearance.color == PictureColor::Original) {
                    row[x] = qRgba(red, green, blue, qAlpha(pixel));
                } else {
                    const int gray = qRound(red * 0.2126 + green * 0.7152 + blue * 0.0722);
                    const int value = appearance.color == PictureColor::BlackAndWhite ? (gray >= 128 ? 255 : 0) : gray;
                    row[x] = qRgba(value, value, value, qAlpha(pixel));
                }
            }
        }
        display = QPixmap::fromImage(std::move(pixels));
        QPixmapCache::insert(key, display);
    }
    painter.drawPixmap(frame, display, display.rect());
}

void drawPictureAppearance(QPainter &painter, const QRectF &frame, const Picture &picture)
{
    const auto &appearance = picture.appearance;
    const qreal scale = frame.width() / picture.size.width();
    const qreal radius = appearance.rounded ? qMin(frame.width(), frame.height()) * 0.12 : 0;
    QPainterPath outline;
    if (appearance.rounded || appearance.border)
        outline.addRoundedRect(frame, radius, radius);
    if (appearance.rounded || appearance.border || appearance.shadow)
        painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (const auto &shadow = appearance.shadow) {
        const auto rect = frame.translated(shadow->offset * scale);
        auto color = shadow->color;
        const qreal blur = shadow->blur * scale;
        const int layers = blur > 0 ? 8 : 1;
        color.setAlphaF(1 - std::pow(1 - shadow->opacity, 1.0 / layers));
        for (int i = layers - 1; i >= 0; --i) {
            const qreal spread = blur * i / layers;
            QPainterPath path;
            path.addRoundedRect(rect.adjusted(-spread, -spread, spread, spread), radius + spread, radius + spread);
            painter.fillPath(path, color);
        }
    }
    painter.save();
    if (appearance.rounded)
        painter.setClipPath(outline, Qt::IntersectClip);
    painter.setOpacity(painter.opacity() * appearance.opacity);
    drawPicturePixels(painter, frame, picture.image.pixels(), appearance);
    painter.restore();
    if (const auto &border = appearance.border)
        painter.strokePath(outline, QPen(border->color, border->width * scale));
}

}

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
        drawPictureAppearance(painter, frame, picture);
    }
    painter.restore();
}

}
