#include "layout/drawing/ShapeGeometry.h"

#include <QPainter>
#include <QPolygonF>
#include <cmath>
#include <numbers>

namespace {

thread_local const ShapeGeometry::TextPreview *textPreview = nullptr;

QPainterPath polygon(const QRectF &rect, std::initializer_list<QPointF> vertices)
{
    QPolygonF points;
    for (auto point : vertices)
        points.append(rect.topLeft() + QPointF(point.x() * rect.width(), point.y() * rect.height()));
    QPainterPath path;
    path.addPolygon(points);
    path.closeSubpath();
    return path;
}

QPainterPath arrow(ShapePreset preset, const QRectF &rect)
{
    const auto right = polygon(QRectF(0, 0, 1, 1), {{0, .28}, {.62, .28}, {.62, 0}, {1, .5},
                                                     {.62, 1}, {.62, .72}, {0, .72}});
    qreal angle = 0;
    if (preset == ShapePreset::LeftArrow)
        angle = 180;
    else if (preset == ShapePreset::UpArrow)
        angle = -90;
    else if (preset == ShapePreset::DownArrow)
        angle = 90;
    return QTransform().translate(rect.center().x(), rect.center().y())
        .scale(rect.width(), rect.height()).rotate(angle).translate(-.5, -.5).map(right);
}

}

namespace ShapeGeometry {

ScopedTextPreview::ScopedTextPreview(const TextPreview *preview) : m_previous(textPreview)
{
    textPreview = preview;
}

ScopedTextPreview::~ScopedTextPreview()
{
    textPreview = m_previous;
}

QPainterPath path(ShapePreset preset, const QRectF &rect)
{
    QPainterPath result;
    switch (preset) {
    case ShapePreset::Rectangle:
        result.addRect(rect);
        break;
    case ShapePreset::RoundedRectangle: {
        const auto radius = qMin(rect.width(), rect.height()) / 6;
        result.addRoundedRect(rect, radius, radius);
        break;
    }
    case ShapePreset::Ellipse:
        result.addEllipse(rect);
        break;
    case ShapePreset::Triangle:
        return polygon(rect, {{.5, 0}, {1, 1}, {0, 1}});
    case ShapePreset::Diamond:
        return polygon(rect, {{.5, 0}, {1, .5}, {.5, 1}, {0, .5}});
    case ShapePreset::Parallelogram:
        return polygon(rect, {{.22, 0}, {1, 0}, {.78, 1}, {0, 1}});
    case ShapePreset::Trapezoid:
        return polygon(rect, {{.2, 0}, {.8, 0}, {1, 1}, {0, 1}});
    case ShapePreset::Pentagon:
        return polygon(rect, {{.5, 0}, {1, .38}, {.81, 1}, {.19, 1}, {0, .38}});
    case ShapePreset::Hexagon:
        return polygon(rect, {{.22, 0}, {.78, 0}, {1, .5}, {.78, 1}, {.22, 1}, {0, .5}});
    case ShapePreset::Octagon:
        return polygon(rect, {{.29, 0}, {.71, 0}, {1, .29}, {1, .71}, {.71, 1}, {.29, 1}, {0, .71}, {0, .29}});
    case ShapePreset::Line:
        result.moveTo(rect.topLeft());
        result.lineTo(rect.bottomRight());
        break;
    case ShapePreset::RightArrow:
    case ShapePreset::LeftArrow:
    case ShapePreset::UpArrow:
    case ShapePreset::DownArrow:
        return arrow(preset, rect);
    case ShapePreset::Chevron:
        return polygon(rect, {{0, 0}, {.72, 0}, {1, .5}, {.72, 1}, {0, 1}, {.28, .5}});
    case ShapePreset::Plus:
        return polygon(rect, {{.33, 0}, {.67, 0}, {.67, .33}, {1, .33}, {1, .67}, {.67, .67},
                              {.67, 1}, {.33, 1}, {.33, .67}, {0, .67}, {0, .33}, {.33, .33}});
    case ShapePreset::Star:
        for (int point = 0; point < 10; ++point) {
            const auto angle = std::numbers::pi * (point / 5.0 - .5);
            const auto radius = point % 2 ? .2 : .5;
            const auto vertex = rect.center() + QPointF(rect.width() * radius * std::cos(angle),
                                                        rect.height() * radius * std::sin(angle));
            if (point == 0)
                result.moveTo(vertex);
            else
                result.lineTo(vertex);
        }
        result.closeSubpath();
        break;
    case ShapePreset::Callout:
        return polygon(rect, {{0, 0}, {1, 0}, {1, .8}, {.42, .8}, {.22, 1}, {.26, .8}, {0, .8}});
    }
    return result;
}

QRectF textRect(ShapePreset preset, const QRectF &frame, const ShapeText &text)
{
    if (frame.isEmpty() || preset == ShapePreset::Line)
        return {};

    // The text rectangle follows the path's usable interior before the DOCX insets.
    const auto region = [&]() -> QRectF {
        switch (preset) {
        case ShapePreset::Rectangle: return {0, 0, 1, 1};
        case ShapePreset::RoundedRectangle: {
            const qreal inset = qMin(frame.width(), frame.height()) / 6 * (1 - 1 / std::numbers::sqrt2);
            const qreal x = inset / frame.width();
            const qreal y = inset / frame.height();
            return {x, y, 1 - 2 * x, 1 - 2 * y};
        }
        case ShapePreset::Ellipse: {
            constexpr qreal side = 1 / std::numbers::sqrt2;
            return {(1 - side) / 2, (1 - side) / 2, side, side};
        }
        case ShapePreset::Triangle: return {0.25, 0.5, 0.5, 0.5};
        case ShapePreset::Diamond: return {0.25, 0.25, 0.5, 0.5};
        case ShapePreset::Parallelogram:
        case ShapePreset::Hexagon: return {0.22, 0, 0.56, 1};
        case ShapePreset::Trapezoid: return {0.2, 0, 0.6, 1};
        case ShapePreset::Pentagon: return {0.25, 0.19, 0.5, 0.81};
        case ShapePreset::Octagon: return {0.145, 0.145, 0.71, 0.71};
        case ShapePreset::RightArrow: return {0, 0.28, 0.62, 0.44};
        case ShapePreset::LeftArrow: return {0.38, 0.28, 0.62, 0.44};
        case ShapePreset::UpArrow: return {0.28, 0.38, 0.44, 0.62};
        case ShapePreset::DownArrow: return {0.28, 0, 0.44, 0.62};
        case ShapePreset::Chevron: return {0.28, 0, 0.44, 1};
        case ShapePreset::Plus:
            return text.direction == TextBoxDirection::Vertical ? QRectF(0.33, 0, 0.34, 1) : QRectF(0, 0.33, 1, 0.34);
        case ShapePreset::Star: return {0.348, 0.36, 0.304, 0.272};
        case ShapePreset::Callout: return {0, 0, 1, 0.8};
        case ShapePreset::Line: return {};
        }
        return {};
    }();
    const QRectF inside(frame.left() + region.left() * frame.width(), frame.top() + region.top() * frame.height(),
                        region.width() * frame.width(), region.height() * frame.height());
    return inside.intersected(inside.marginsRemoved(text.insets));
}

void paint(QPainter &painter, const QRectF &rect, const GraphicShape &shape)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(shape.fill.isValid() && shape.preset != ShapePreset::Line ? QBrush(shape.fill) : Qt::NoBrush);
    painter.setPen(shape.outline.isValid() && shape.outlineWidth > 0
                       ? QPen(shape.outline, shape.outlineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin) : Qt::NoPen);
    painter.drawPath(path(shape.preset, rect));
    const auto *preview = textPreview && textPreview->shape == &shape ? textPreview : nullptr;
    const auto *text = preview ? &preview->text : shape.text ? &*shape.text : nullptr;
    if (text && shape.preset != ShapePreset::Line && (preview || !text->plainText().isEmpty())) {
        painter.setClipRect(rect, Qt::IntersectClip);
        const ShapeTextLayout layout(shape.preset, *text, rect, ShapeTextLayout::font());
        layout.paint(painter, ShapeTextLayout::foreground(shape), preview ? &preview->selection : nullptr);
    }
    painter.restore();
}

}
