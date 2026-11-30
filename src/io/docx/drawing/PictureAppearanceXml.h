#pragma once

#include "model/graphic/PictureAppearance.h"
#include <QDomDocument>

namespace Docx {

PictureAppearance readPictureAppearance(const QDomElement &fill, const QDomElement &properties, const QString &ns);
void writePictureAppearance(QDomDocument &xml, QDomElement fill, QDomElement properties, const QString &ns,
                            const PictureAppearance &appearance, const PictureAppearance *before = nullptr);

}
