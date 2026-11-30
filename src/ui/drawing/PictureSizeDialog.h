#pragma once

#include "model/inline/Picture.h"

class QWidget;

struct PictureSizeSettings
{
    QSizeF size;
    bool lockAspect;
};

std::optional<PictureSizeSettings> editPictureSize(QWidget *parent, const Picture &picture);
