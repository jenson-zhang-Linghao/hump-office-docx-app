#include "io/docx/drawing/PictureAppearanceXml.h"
#include "io/docx/drawing/DocxShape.h"
#include "io/docx/DocxXml.h"

#include <QtMath>
#include <cmath>

using namespace Qt::StringLiterals;

namespace Docx {
namespace {

constexpr qreal EmuPerPixel = 9525;

qreal fraction(const QDomElement &element, const QString &name, qreal fallback = 0)
{
    auto value = element.attribute(name);
    const bool percent = value.endsWith(u'%');
    if (percent)
        value.chop(1);
    bool ok = false;
    const qreal number = value.toDouble(&ok);
    return ok && std::isfinite(number) ? number / (percent ? 100 : 100000) : fallback;
}

QColor color(const QDomElement &element)
{
    return QColor(u'#' + element.attribute(u"val"_s));
}

}

PictureAppearance readPictureAppearance(const QDomElement &fill, const QDomElement &properties, const QString &ns)
{
    const auto node = [&](const QDomElement &parent, QStringView name) { return findDrawingChild(parent, name, ns); };
    PictureAppearance result;
    const auto rect = node(fill, u"srcRect");
    const QMarginsF crop(fraction(rect, u"l"_s), fraction(rect, u"t"_s), fraction(rect, u"r"_s), fraction(rect, u"b"_s));
    if (PictureCrop::valid(crop))
        result.crop = crop;
    const auto blip = node(fill, u"blip");
    const auto correction = node(blip, u"lum");
    result.brightness = qBound(-1.0, fraction(correction, u"bright"_s), 1.0);
    result.contrast = qBound(-1.0, fraction(correction, u"contrast"_s), 1.0);
    result.opacity = qBound(0.0, fraction(node(blip, u"alphaModFix"), u"amt"_s, 1), 1.0);
    if (!node(blip, u"biLevel").isNull())
        result.color = PictureColor::BlackAndWhite;
    else if (!node(blip, u"grayscl").isNull())
        result.color = PictureColor::Grayscale;

    result.rounded = node(properties, u"prstGeom").attribute(u"prst"_s) == u"roundRect";
    const auto line = node(properties, u"ln");
    const auto border = color(node(node(line, u"solidFill"), u"srgbClr"));
    const auto stroke = line.attribute(u"w"_s, u"9525"_s).toLongLong() / EmuPerPixel;
    if (border.isValid() && stroke > 0)
        result.border = PictureBorder{border, stroke};
    const auto shadow = node(node(properties, u"effectLst"), u"outerShdw");
    const auto shadowPaint = node(shadow, u"srgbClr");
    const auto shadowColor = color(shadowPaint);
    if (shadowColor.isValid()) {
        const qreal distance = shadow.attribute(u"dist"_s).toLongLong() / EmuPerPixel;
        const qreal angle = qDegreesToRadians(shadow.attribute(u"dir"_s).toLongLong() / 60000.0);
        result.shadow = PictureShadow{shadowColor, qBound(0.0, fraction(node(shadowPaint, u"alpha"), u"val"_s, 1), 1.0),
            qMax(0.0, shadow.attribute(u"blurRad"_s).toLongLong() / EmuPerPixel),
            QPointF(std::cos(angle), std::sin(angle)) * distance};
    }
    return result;
}

void writePictureAppearance(QDomDocument &xml, QDomElement fill, QDomElement properties, const QString &ns,
                            const PictureAppearance &appearance, const PictureAppearance *before)
{
    const auto node = [&](const QDomElement &parent, QStringView name) { return findDrawingChild(parent, name, ns); };
    const auto set = [&](QDomElement parent, QStringView name, QDomElement next = {}) {
        auto element = node(parent, name);
        if (element.isNull()) {
            element = xml.createElementNS(ns, u"a:"_s + name);
            if (next.isNull())
                parent.appendChild(element);
            else
                parent.insertBefore(element, next);
        }
        return element;
    };
    const auto putFraction = [](QDomElement element, const QString &name, qreal value) {
        element.setAttribute(name, qRound(value * 100000));
    };
    const auto setColor = [&](QDomElement parent, const QColor &paint) {
        auto rgb = set(parent, u"srgbClr");
        rgb.setAttribute(u"val"_s, paint.name().mid(1).toUpper());
        return rgb;
    };
    const auto changed = [&](auto member) { return !before || before->*member != appearance.*member; };

    if (changed(&PictureAppearance::crop)) {
        if (appearance.crop.isNull()) {
            fill.removeChild(node(fill, u"srcRect"));
        } else {
            const auto blip = node(fill, u"blip");
            auto rect = set(fill, u"srcRect", blip.nextSiblingElement());
            putFraction(rect, u"l"_s, appearance.crop.left());
            putFraction(rect, u"t"_s, appearance.crop.top());
            putFraction(rect, u"r"_s, appearance.crop.right());
            putFraction(rect, u"b"_s, appearance.crop.bottom());
        }
    }

    auto blip = node(fill, u"blip");
    const auto extensions = node(blip, u"extLst");
    if (changed(&PictureAppearance::opacity)) {
        if (appearance.opacity == 1)
            blip.removeChild(node(blip, u"alphaModFix"));
        else
            putFraction(set(blip, u"alphaModFix", extensions), u"amt"_s, appearance.opacity);
    }
    if (changed(&PictureAppearance::brightness) || changed(&PictureAppearance::contrast)) {
        if (appearance.brightness == 0 && appearance.contrast == 0) {
            blip.removeChild(node(blip, u"lum"));
        } else {
            auto lum = set(blip, u"lum", extensions);
            putFraction(lum, u"bright"_s, appearance.brightness);
            putFraction(lum, u"contrast"_s, appearance.contrast);
        }
    }
    if (changed(&PictureAppearance::color)) {
        blip.removeChild(node(blip, u"biLevel"));
        blip.removeChild(node(blip, u"grayscl"));
        if (appearance.color == PictureColor::BlackAndWhite)
            putFraction(set(blip, u"biLevel", extensions), u"thresh"_s, 0.5);
        else if (appearance.color == PictureColor::Grayscale)
            set(blip, u"grayscl", extensions);
    }

    if (changed(&PictureAppearance::rounded)) {
        properties.removeChild(node(properties, u"prstGeom"));
        properties.removeChild(node(properties, u"custGeom"));
        auto geometry = xml.createElementNS(ns, u"a:prstGeom"_s);
        geometry.setAttribute(u"prst"_s, appearance.rounded ? u"roundRect"_s : u"rect"_s);
        const auto position = node(properties, u"xfrm");
        if (position.isNull())
            properties.insertBefore(geometry, properties.firstChildElement());
        else
            properties.insertAfter(geometry, position);
        auto values = set(geometry, u"avLst");
        if (appearance.rounded) {
            auto guide = set(values, u"gd");
            guide.setAttribute(u"name"_s, u"adj"_s);
            guide.setAttribute(u"fmla"_s, u"val 12000"_s);
        }
    }
    if (changed(&PictureAppearance::border)) {
        properties.removeChild(node(properties, u"ln"));
        if (const auto &border = appearance.border) {
            auto next = properties.firstChildElement();
            const QStringView leading = u"|xfrm|prstGeom|custGeom|noFill|solidFill|gradFill|blipFill|pattFill|grpFill|";
            while (!next.isNull() && leading.contains(u'|' + localName(next.tagName()).toString() + u'|'))
                next = next.nextSiblingElement();
            auto line = set(properties, u"ln", next);
            line.setAttribute(u"w"_s, qRound64(border->width * EmuPerPixel));
            setColor(set(line, u"solidFill"), border->color);
        }
    }
    if (changed(&PictureAppearance::shadow)) {
        auto effects = node(properties, u"effectLst");
        effects.removeChild(node(effects, u"outerShdw"));
        if (const auto &shadow = appearance.shadow) {
            auto next = node(properties, u"scene3d");
            if (next.isNull())
                next = node(properties, u"sp3d");
            if (next.isNull())
                next = node(properties, u"extLst");
            effects = set(properties, u"effectLst", next);
            auto outer = set(effects, u"outerShdw", node(effects, u"prstShdw"));
            const qreal angle = qRadiansToDegrees(std::atan2(shadow->offset.y(), shadow->offset.x()));
            outer.setAttribute(u"blurRad"_s, qRound64(shadow->blur * EmuPerPixel));
            outer.setAttribute(u"dist"_s, qRound64(std::hypot(shadow->offset.x(), shadow->offset.y()) * EmuPerPixel));
            outer.setAttribute(u"dir"_s, qRound64((angle < 0 ? angle + 360 : angle) * 60000) % 21600000);
            putFraction(set(setColor(outer, shadow->color), u"alpha"), u"val"_s, shadow->opacity);
        } else if (effects.firstChildElement().isNull()) {
            properties.removeChild(effects);
        }
    }
}

}
