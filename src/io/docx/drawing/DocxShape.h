#pragma once

#include "model/graphic/Shape.h"

#include <QDomDocument>

namespace Docx {

struct Styles;
class PictureWriter;

inline constexpr auto WordShapeNs = u"http://schemas.microsoft.com/office/word/2010/wordprocessingShape";

QDomElement findDrawingChild(const QDomElement &parent, QStringView name, QStringView ns);
std::optional<GraphicShape> readShape(const QDomElement &node, const QString &drawingNs, const Styles &styles);
void writeShapeStyle(QDomDocument &xml, QDomElement properties, const QString &drawingNs,
                     const GraphicShape &shape, const GraphicShape *before = nullptr);
bool writeShapeText(QDomDocument &xml, QDomElement node, const ShapeText &text,
                    PictureWriter &pictures, const ShapeText *before = nullptr);
void writeShapeTextProperties(QDomElement body, const ShapeText &text, const ShapeText *before = nullptr);

}
