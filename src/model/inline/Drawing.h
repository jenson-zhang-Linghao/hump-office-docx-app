#pragma once

#include "model/graphic/Shape.h"
#include "model/graphic/PictureAppearance.h"
#include "model/inline/DrawingImage.h"
#include "model/inline/PictureAnchor.h"

#include <QSizeF>
#include <QString>
#include <memory>

struct Drawing
{
    DrawingImage image;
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
    PictureAppearance appearance = {};
};

using DrawingRef = std::shared_ptr<const Drawing>;
