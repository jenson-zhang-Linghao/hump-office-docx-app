#include "layout/anchor/AnchorLayout.h"
#include "layout/drawing/PictureGeometry.h"

#include <QPainter>
#include <algorithm>

namespace AnchorLayout {
namespace {

qreal coordinate(const AnchorAxis &axis, qreal start, qreal extent, qreal size, bool insideAtStart)
{
    switch (axis.alignment) {
    case AnchorAlignment::Start: return start;
    case AnchorAlignment::Center: return start + (extent - size) / 2;
    case AnchorAlignment::End: return start + extent - size;
    case AnchorAlignment::Inside: return insideAtStart ? start : start + extent - size;
    case AnchorAlignment::Outside: return insideAtStart ? start + extent - size : start;
    case AnchorAlignment::Offset: return start + axis.offset;
    }
    return start;
}

using Span = std::pair<qreal, qreal>;

QPolygonF wrapPolygon(const PlacedPicture &placed)
{
    const auto &picture = *placed.picture;
    const auto &rect = placed.rect;
    QPolygonF outline;
    for (const auto &point : picture.anchor->polygon) {
        const auto x = picture.flipHorizontal ? 21600 - point.x() : point.x();
        const auto y = picture.flipVertical ? 21600 - point.y() : point.y();
        outline.append(rect.topLeft() + QPointF(x * rect.width() / 21600, y * rect.height() / 21600));
    }
    if (outline.size() < 3)
        outline = QPolygonF(rect);
    return PictureGeometry::rotationAround(rect.center(), picture.rotation).map(outline);
}

QList<Span> polygonSpans(const QPolygonF &polygon, const QRectF &band, const QMarginsF &distance)
{
    constexpr qreal epsilon = 0.001;
    const qreal top = band.top() - distance.bottom();
    const qreal bottom = band.bottom() + distance.top();
    QList<qreal> levels{top + epsilon, bottom - epsilon};
    for (const auto &point : polygon) {
        if (point.y() > top && point.y() < bottom) {
            levels.append(qMax(top, point.y() - epsilon));
            levels.append(qMin(bottom, point.y() + epsilon));
        }
    }
    QList<Span> spans;
    for (const qreal y : levels) {
        QList<qreal> edges;
        auto previous = polygon.last();
        for (const auto &next : polygon) {
            if ((previous.y() > y) != (next.y() > y))
                edges.append(previous.x() + (next.x() - previous.x()) * (y - previous.y()) / (next.y() - previous.y()));
            previous = next;
        }
        std::ranges::sort(edges);
        for (qsizetype i = 1; i < edges.size(); i += 2)
            spans.append({edges.at(i - 1) - distance.left(), edges.at(i) + distance.right()});
    }
    return spans;
}

}

QRectF place(const Picture &picture, const ReferenceGeometry &g)
{
    const auto &anchor = *picture.anchor;
    if (anchor.simplePosition)
        return {g.paper.topLeft() + *anchor.simplePosition, picture.size};
    return place(picture.size, anchor.horizontal, anchor.vertical, g);
}

QRectF place(QSizeF size, const AnchorAxis &horizontal, const AnchorAxis &vertical, const ReferenceGeometry &g)
{
    qreal x = g.column.left();
    qreal w = g.column.width();
    auto reference = horizontal.reference;
    if (reference == AnchorReference::InsideMargin || reference == AnchorReference::OutsideMargin) {
        reference = (reference == AnchorReference::InsideMargin) == g.insideLeft
            ? AnchorReference::LeftMargin : AnchorReference::RightMargin;
    }
    switch (reference) {
    case AnchorReference::Page: x = g.paper.left(); w = g.paper.width(); break;
    case AnchorReference::Margin: x = g.body.left(); w = g.body.width(); break;
    case AnchorReference::LeftMargin: x = g.paper.left(); w = g.body.left() - x; break;
    case AnchorReference::RightMargin: x = g.body.right(); w = g.paper.right() - x; break;
    case AnchorReference::Character: x = g.characterX; w = 0; break;
    case AnchorReference::Paragraph: x = g.paragraph.left(); w = g.paragraph.width(); break;
    default: break;
    }

    qreal y = g.paragraph.top();
    qreal h = 0;
    switch (vertical.reference) {
    case AnchorReference::Page: y = g.paper.top(); h = g.paper.height(); break;
    case AnchorReference::TopMargin: y = g.paper.top(); h = g.body.top() - y; break;
    case AnchorReference::BottomMargin: y = g.body.bottom(); h = g.paper.bottom() - y; break;
    case AnchorReference::Margin:
    case AnchorReference::InsideMargin:
    case AnchorReference::OutsideMargin: y = g.body.top(); h = g.body.height(); break;
    case AnchorReference::Character:
    case AnchorReference::Line: y = g.line.top(); h = g.line.height(); break;
    default: break;
    }
    return {QPointF(coordinate(horizontal, x, w, size.width(), g.insideLeft),
                    coordinate(vertical, y, h, size.height(), true)), size};
}

QRectF wrapBounds(const PlacedPicture &placed)
{
    const auto &anchor = *placed.picture->anchor;
    if (anchor.wrap == PictureWrap::Tight || anchor.wrap == PictureWrap::Through)
        return wrapPolygon(placed).boundingRect().marginsAdded(anchor.distance);
    return PictureGeometry::bounds(placed.rect, placed.picture->rotation).marginsAdded(anchor.distance + anchor.effectExtent);
}

QList<QRectF> clearSpans(const QRectF &band, int page, const QList<PlacedPicture> &pictures,
                        const QList<WrapBox> &boxes)
{
    QList<Span> blocked;
    for (const auto &box : boxes) {
        if (box.page == page && box.bounds.intersects(band))
            blocked.append({box.bounds.left(), box.bounds.right()});
    }
    for (const auto &placed : pictures) {
        const auto &anchor = *placed.picture->anchor;
        if (placed.page != page || placed.picture->hidden || anchor.wrap == PictureWrap::None)
            continue;
        const auto bound = wrapBounds(placed);
        if (bound.top() >= band.bottom() || bound.bottom() <= band.top())
            continue;
        if (anchor.wrap == PictureWrap::TopAndBottom)
            return {};

        QList<Span> spans;
        if (anchor.wrap == PictureWrap::Tight || anchor.wrap == PictureWrap::Through)
            spans = polygonSpans(wrapPolygon(placed), band, anchor.distance);
        else
            spans.append({bound.left(), bound.right()});
        if (spans.isEmpty())
            continue;
        std::ranges::sort(spans);
        const auto left = spans.first().first;
        const auto right = std::ranges::max_element(spans, {}, &Span::second)->second;
        auto side = anchor.side;
        if (side == WrapSide::Largest)
            side = left - band.left() >= band.right() - right ? WrapSide::Left : WrapSide::Right;
        if (side == WrapSide::Left)
            blocked.append({left, band.right()});
        else if (side == WrapSide::Right)
            blocked.append({band.left(), right});
        else if (anchor.wrap == PictureWrap::Through)
            blocked.append(spans);
        else
            blocked.append({left, right});
    }

    std::ranges::sort(blocked);
    QList<QRectF> clear;
    qreal x = band.left();
    for (const auto &[left, right] : blocked) {
        if (right <= x || left >= band.right())
            continue;
        if (left > x)
            clear.append(QRectF(x, band.top(), left - x, band.height()));
        x = qMin(band.right(), qMax(x, right));
    }
    if (x < band.right())
        clear.append(QRectF(x, band.top(), band.right() - x, band.height()));
    return clear;
}

void paint(QPainter &painter, const PlacedPicture &placed)
{
    painter.save();
    if (!placed.clip.isNull())
        painter.setClipRect(placed.clip, Qt::IntersectClip);
    PictureGeometry::paint(painter, placed.rect, *placed.picture);
    painter.restore();
}

}
