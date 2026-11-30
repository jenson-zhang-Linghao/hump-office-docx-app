#pragma once

#include "model/graphic/Shape.h"
#include "model/inline/PictureAnchor.h"

#include <QImage>
#include <QSizeF>
#include <QString>
#include <memory>

struct Drawing
{
    QImage image;
    QSizeF size; // Logical pixels at 96 dpi.
    QString name;
    QString description;
    std::optional<PictureAnchor> anchor = {};
    bool hidden = false;
    bool lockAspect = true;
    qreal rotation = 0; // Clockwise degrees.
    bool flipHorizontal = false;
    bool flipVertical = false;
    std::optional<GraphicShape> shape = {};
};

using DrawingRef = std::shared_ptr<const Drawing>;
