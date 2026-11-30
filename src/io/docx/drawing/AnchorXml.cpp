#include "io/docx/drawing/AnchorXml.h"
#include "io/docx/DocxXml.h"

#include <array>
#include <QtMath>

namespace Docx {
using namespace Qt::StringLiterals;

namespace {

constexpr qreal EmuPerPixel = 9525;
constexpr std::array References{u"column", u"page", u"margin", u"paragraph", u"character", u"line",
    u"leftMargin", u"rightMargin", u"topMargin", u"bottomMargin", u"insideMargin", u"outsideMargin"};
constexpr std::array Wraps{u"wrapNone", u"wrapSquare", u"wrapTight", u"wrapThrough", u"wrapTopAndBottom"};
constexpr std::array Sides{u"bothSides", u"left", u"right", u"largest"};

QDomElement drawingChild(const QDomElement &parent, QStringView name)
{
    const auto ns = elementNamespace(parent);
    for (auto item = parent.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (localName(item.tagName()) == name && elementNamespace(item) == ns)
            return item;
    }
    return {};
}

bool boolean(const QDomElement &element, const QString &name, bool fallback = false)
{
    if (!element.hasAttribute(name))
        return fallback;
    const auto value = element.attribute(name);
    return value == u"1" || value == u"true" || value == u"on";
}

AnchorAxis readAxis(const QDomElement &element, bool horizontal)
{
    AnchorAxis axis{horizontal ? AnchorReference::Column : AnchorReference::Paragraph};
    const auto reference = element.attribute(u"relativeFrom"_s);
    for (std::size_t i = 0; i < References.size(); ++i) {
        if (reference == References[i])
            axis.reference = AnchorReference(i);
    }
    const auto alignment = drawingChild(element, u"align").text().trimmed();
    if (alignment == u"left" || alignment == u"top")
        axis.alignment = AnchorAlignment::Start;
    else if (alignment == u"right" || alignment == u"bottom")
        axis.alignment = AnchorAlignment::End;
    else if (alignment == u"center")
        axis.alignment = AnchorAlignment::Center;
    else if (alignment == u"inside")
        axis.alignment = AnchorAlignment::Inside;
    else if (alignment == u"outside")
        axis.alignment = AnchorAlignment::Outside;
    axis.offset = drawingChild(element, u"posOffset").text().toLongLong() / EmuPerPixel;
    return axis;
}

QString emu(qreal value)
{
    return QString::number(qRound64(value * EmuPerPixel));
}

}

PictureAnchor readAnchor(const QDomElement &element)
{
    PictureAnchor anchor;
    anchor.horizontal = readAxis(drawingChild(element, u"positionH"), true);
    anchor.vertical = readAxis(drawingChild(element, u"positionV"), false);
    anchor.behind = boolean(element, u"behindDoc"_s);
    anchor.layoutInCell = boolean(element, u"layoutInCell"_s, true);
    anchor.allowOverlap = boolean(element, u"allowOverlap"_s, true);
    anchor.locked = boolean(element, u"locked"_s);
    anchor.zOrder = element.attribute(u"relativeHeight"_s).toUInt();
    if (boolean(element, u"simplePos"_s)) {
        const auto position = drawingChild(element, u"simplePos");
        anchor.simplePosition = QPointF(position.attribute(u"x"_s).toLongLong() / EmuPerPixel,
                                       position.attribute(u"y"_s).toLongLong() / EmuPerPixel);
    }

    QDomElement wrap;
    for (std::size_t i = 0; i < Wraps.size(); ++i) {
        wrap = drawingChild(element, Wraps[i]);
        if (!wrap.isNull()) {
            anchor.wrap = PictureWrap(i);
            break;
        }
    }
    const auto side = wrap.attribute(u"wrapText"_s);
    for (std::size_t i = 0; i < Sides.size(); ++i) {
        if (side == Sides[i])
            anchor.side = WrapSide(i);
    }
    const auto distance = [&](const QString &name) {
        return wrap.attribute(name, element.attribute(name)).toLongLong() / EmuPerPixel;
    };
    anchor.distance = QMarginsF(distance(u"distL"_s), distance(u"distT"_s), distance(u"distR"_s), distance(u"distB"_s));
    auto effect = drawingChild(wrap, u"effectExtent");
    if (effect.isNull())
        effect = drawingChild(element, u"effectExtent");
    const auto inset = [&](const QString &name) { return effect.attribute(name).toLongLong() / EmuPerPixel; };
    anchor.effectExtent = QMarginsF(inset(u"l"_s), inset(u"t"_s), inset(u"r"_s), inset(u"b"_s));
    const auto polygon = drawingChild(wrap, u"wrapPolygon");
    for (auto point = polygon.firstChildElement(); !point.isNull(); point = point.nextSiblingElement()) {
        if (elementNamespace(point) == elementNamespace(polygon)
            && (localName(point.tagName()) == u"start" || localName(point.tagName()) == u"lineTo")) {
            anchor.polygon.append(QPointF(point.attribute(u"x"_s).toInt(), point.attribute(u"y"_s).toInt()));
        }
    }
    return anchor;
}

void writeAnchor(QDomDocument &xml, QDomElement &element, const PictureAnchor &anchor,
                 const QDomElement &extent, const QString &ns)
{
    const auto add = [&](QDomElement parent, QStringView name) {
        auto node = xml.createElementNS(ns, u"wp:"_s + name);
        parent.appendChild(node);
        return node;
    };
    element.setAttribute(u"behindDoc"_s, int(anchor.behind));
    element.setAttribute(u"relativeHeight"_s, anchor.zOrder);
    element.setAttribute(u"layoutInCell"_s, int(anchor.layoutInCell));
    element.setAttribute(u"allowOverlap"_s, int(anchor.allowOverlap));
    element.setAttribute(u"locked"_s, int(anchor.locked));
    element.setAttribute(u"simplePos"_s, int(anchor.simplePosition.has_value()));
    element.setAttribute(u"distL"_s, emu(anchor.distance.left()));
    element.setAttribute(u"distT"_s, emu(anchor.distance.top()));
    element.setAttribute(u"distR"_s, emu(anchor.distance.right()));
    element.setAttribute(u"distB"_s, emu(anchor.distance.bottom()));
    auto simple = add(element, u"simplePos");
    const auto point = anchor.simplePosition.value_or(QPointF());
    simple.setAttribute(u"x"_s, emu(point.x()));
    simple.setAttribute(u"y"_s, emu(point.y()));

    const auto writeAxis = [&](QStringView name, const AnchorAxis &axis, bool horizontal) {
        auto node = add(element, name);
        auto reference = axis.reference;
        if (!horizontal && reference == AnchorReference::Character)
            reference = AnchorReference::Line;
        if (horizontal && reference == AnchorReference::Paragraph)
            reference = AnchorReference::Column;
        node.setAttribute(u"relativeFrom"_s, QString(References.at(std::size_t(reference))));
        const std::array alignments{u"", horizontal ? u"left" : u"top", u"center", horizontal ? u"right" : u"bottom",
                                     u"inside", u"outside"};
        const bool aligned = axis.alignment != AnchorAlignment::Offset;
        auto value = add(node, aligned ? u"align" : u"posOffset");
        value.appendChild(xml.createTextNode(aligned ? QString(alignments.at(std::size_t(axis.alignment))) : emu(axis.offset)));
    };
    writeAxis(u"positionH", anchor.horizontal, true);
    writeAxis(u"positionV", anchor.vertical, false);
    element.appendChild(extent);
    if (!anchor.effectExtent.isNull()) {
        auto effect = add(element, u"effectExtent");
        effect.setAttribute(u"l"_s, emu(anchor.effectExtent.left()));
        effect.setAttribute(u"t"_s, emu(anchor.effectExtent.top()));
        effect.setAttribute(u"r"_s, emu(anchor.effectExtent.right()));
        effect.setAttribute(u"b"_s, emu(anchor.effectExtent.bottom()));
    }
    auto wrap = add(element, Wraps.at(std::size_t(anchor.wrap)));
    if (anchor.wrap == PictureWrap::None || anchor.wrap == PictureWrap::TopAndBottom)
        return;
    wrap.setAttribute(u"wrapText"_s, QString(Sides.at(std::size_t(anchor.side))));
    if (anchor.wrap == PictureWrap::Tight || anchor.wrap == PictureWrap::Through) {
        auto polygon = add(wrap, u"wrapPolygon");
        const QPolygonF points = anchor.polygon.size() >= 3 ? anchor.polygon
            : QPolygonF{{{0, 0}, {21600, 0}, {21600, 21600}, {0, 21600}, {0, 0}}};
        polygon.setAttribute(u"edited"_s, 0);
        for (qsizetype i = 0; i < points.size(); ++i) {
            auto node = add(polygon, i ? u"lineTo" : u"start");
            node.setAttribute(u"x"_s, qRound64(points.at(i).x()));
            node.setAttribute(u"y"_s, qRound64(points.at(i).y()));
        }
    }
}

}
