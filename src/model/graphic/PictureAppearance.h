#pragma once

#include <QColor>
#include <QMarginsF>
#include <QPointF>
#include <QSizeF>
#include <optional>

enum class PictureColor { Original, Grayscale, BlackAndWhite };

struct PictureBorder
{
    QColor color;
    qreal width;
    bool operator==(const PictureBorder &) const = default;
};

struct PictureShadow
{
    QColor color = Qt::black;
    qreal opacity = 0.32;
    qreal blur = 5;
    QPointF offset{2, 4};
    bool operator==(const PictureShadow &) const = default;
};

struct PictureAppearance
{
    QMarginsF crop;
    qreal brightness = 0;
    qreal contrast = 0;
    qreal opacity = 1;
    PictureColor color = PictureColor::Original;
    bool rounded = false;
    std::optional<PictureBorder> border;
    std::optional<PictureShadow> shadow;
    bool operator==(const PictureAppearance &) const = default;
};

namespace PictureCrop {

inline QSizeF visible(const QMarginsF &crop)
{
    return {1 - crop.left() - crop.right(), 1 - crop.top() - crop.bottom()};
}

inline bool valid(const QMarginsF &crop)
{
    const auto size = visible(crop);
    return crop.left() >= 0 && crop.right() >= 0 && crop.top() >= 0 && crop.bottom() >= 0
        && size.width() >= 0.05 - 1e-9 && size.height() >= 0.05 - 1e-9;
}

inline QMarginsF centered(QSizeF size, qreal ratio)
{
    const auto left = (1 - qMin(1.0, size.height() * ratio / size.width())) / 2;
    const auto top = (1 - qMin(1.0, size.width() / (size.height() * ratio))) / 2;
    return {left, top, left, top};
}

}
