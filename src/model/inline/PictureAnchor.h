#pragma once

#include <QMarginsF>
#include <QPointF>
#include <QPolygonF>
#include <optional>

enum class AnchorReference {
    Column, Page, Margin, Paragraph, Character, Line,
    LeftMargin, RightMargin, TopMargin, BottomMargin, InsideMargin, OutsideMargin
};

enum class AnchorAlignment { Offset, Start, Center, End, Inside, Outside };
enum class PictureWrap { None, Square, Tight, Through, TopAndBottom };
enum class WrapSide { Both, Left, Right, Largest };

struct AnchorAxis
{
    AnchorReference reference;
    AnchorAlignment alignment = AnchorAlignment::Offset;
    qreal offset = 0;

    bool operator==(const AnchorAxis &) const = default;
};

struct PictureAnchor
{
    AnchorAxis horizontal{AnchorReference::Column};
    AnchorAxis vertical{AnchorReference::Paragraph};
    std::optional<QPointF> simplePosition;
    PictureWrap wrap = PictureWrap::Square;
    WrapSide side = WrapSide::Both;
    QMarginsF distance;
    QMarginsF effectExtent;
    QPolygonF polygon; // Relative coordinates, 21600 units per image dimension.
    quint32 zOrder = 0;
    bool behind = false;
    bool layoutInCell = true;
    bool allowOverlap = true;
    bool locked = false;

    bool operator==(const PictureAnchor &) const = default;
};
