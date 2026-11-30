#pragma once

#include "model/graphic/Shape.h"

#include <QDomDocument>

namespace Docx {

inline constexpr auto WordShapeNs = u"http://schemas.microsoft.com/office/word/2010/wordprocessingShape";

QDomElement findDrawingChild(const QDomElement &parent, QStringView name, QStringView ns);
std::optional<GraphicShape> readShape(const QDomElement &node, const QString &drawingNs);
void writeShapeStyle(QDomDocument &xml, QDomElement properties, const QString &drawingNs,
                     const GraphicShape &shape, const GraphicShape *before = nullptr);
void writeShapeText(QDomDocument &xml, QDomElement node, const ShapeText &text);

}
