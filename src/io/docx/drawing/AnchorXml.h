#pragma once

#include "model/inline/PictureAnchor.h"
#include <QDomDocument>

namespace Docx {

PictureAnchor readAnchor(const QDomElement &element);
void writeAnchor(QDomDocument &xml, QDomElement &element, const PictureAnchor &anchor,
                 const QDomElement &extent, const QString &ns);

}
