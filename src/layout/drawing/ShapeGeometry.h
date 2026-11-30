#pragma once

#include "layout/drawing/ShapeTextLayout.h"

#include <QPainterPath>

class QPainter;

namespace ShapeGeometry {

struct TextPreview
{
    const GraphicShape *shape;
    ShapeText text;
    ShapeTextLayout::Selection selection;
};

class ScopedTextPreview
{
public:
    explicit ScopedTextPreview(const TextPreview *preview);
    ~ScopedTextPreview();
    ScopedTextPreview(const ScopedTextPreview &) = delete;
    ScopedTextPreview &operator=(const ScopedTextPreview &) = delete;

private:
    const TextPreview *m_previous;
};

QPainterPath path(ShapePreset preset, const QRectF &rect);
QRectF textRect(ShapePreset preset, const QRectF &frame, const ShapeText &text);
void paint(QPainter &painter, const QRectF &rect, const GraphicShape &shape);

}
