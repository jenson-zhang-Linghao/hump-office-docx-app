#include "io/docx/drawing/DocxPicture.h"
#include <limits>
#include "io/docx/DocxXml.h"
#include "io/docx/DocxParagraph.h"
#include "io/docx/drawing/AnchorXml.h"
#include "io/docx/drawing/DocxShape.h"
#include "io/docx/drawing/PictureAppearanceXml.h"
#include "layout/drawing/PictureGeometry.h"

#include <QBuffer>
#include <QDir>
#include <QRegularExpression>
#include <QUrl>
#include <QtMath>

using namespace Qt::StringLiterals;

namespace Docx {
namespace {

constexpr qreal EmuPerPixel = 9525;
constexpr qreal AngleUnitsPerDegree = 60000;
constexpr auto ContentTypes = u"[Content_Types].xml";
constexpr auto PackageRelsNs = u"http://schemas.openxmlformats.org/package/2006/relationships";
constexpr auto WordDrawing = u"wordprocessingDrawing";
constexpr auto Drawing = u"main";
constexpr auto PictureDrawing = u"picture";
constexpr auto VmlNs = u"urn:schemas-microsoft-com:vml";
constexpr auto OfficeVmlNs = u"urn:schemas-microsoft-com:office:office";
constexpr auto CompatibilityNs = u"http://schemas.openxmlformats.org/markup-compatibility/2006";

QString drawingNamespace(QStringView name, bool strict)
{
    return strict ? u"http://purl.oclc.org/ooxml/drawingml/"_s + name
                  : u"http://schemas.openxmlformats.org/drawingml/2006/"_s + name;
}

QString relationshipNamespace(bool strict)
{
    return strict ? u"http://purl.oclc.org/ooxml/officeDocument/relationships"_s
                  : u"http://schemas.openxmlformats.org/officeDocument/2006/relationships"_s;
}

bool isDrawing(const QDomElement &element, QStringView name, QStringView family)
{
    if (localName(element.tagName()) != name)
        return false;
    const auto ns = elementNamespace(element);
    return ns == drawingNamespace(family, false) || ns == drawingNamespace(family, true);
}

QDomElement drawingChild(const QDomElement &parent, QStringView name, QStringView family)
{
    for (auto node = parent.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (isDrawing(node, name, family))
            return node;
    }
    return {};
}

QDomElement graphicData(const QDomElement &container)
{
    const auto graphic = drawingChild(container, u"graphic", Drawing);
    return drawingChild(graphic, u"graphicData", Drawing);
}

bool isTrue(const QString &value)
{
    return value == u"1" || value == u"true" || value == u"on";
}

void setExtent(QDomElement &extent, QSizeF size)
{
    extent.setAttribute(u"cx"_s, qMax<qint64>(1, qRound64(size.width() * EmuPerPixel)));
    extent.setAttribute(u"cy"_s, qMax<qint64>(1, qRound64(size.height() * EmuPerPixel)));
}

void setTransform(QDomElement &transform, const Picture &picture)
{
    const auto angle = qRound64(PictureGeometry::normalizedAngle(picture.rotation) * AngleUnitsPerDegree) % 21600000;
    if (angle)
        transform.setAttribute(u"rot"_s, angle);
    else
        transform.removeAttribute(u"rot"_s);
    if (picture.flipHorizontal)
        transform.setAttribute(u"flipH"_s, 1);
    else
        transform.removeAttribute(u"flipH"_s);
    if (picture.flipVertical)
        transform.setAttribute(u"flipV"_s, 1);
    else
        transform.removeAttribute(u"flipV"_s);
}

QString relationshipValue(const QDomElement &element, QStringView key)
{
    const auto attrs = element.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const auto attribute = attrs.item(i).toAttr();
        const auto name = attribute.nodeName();
        const auto prefix = prefixOf(name);
        if (localName(name) != key || prefix.isEmpty())
            continue;
        const auto ns = resolveNamespace(element, prefix);
        if (ns == relationshipNamespace(false) || ns == relationshipNamespace(true))
            return attribute.value();
    }
    return {};
}

qreal vmlLength(const QString &value)
{
    static const QRegularExpression pattern(uR"(^\s*(\d+(?:\.\d+)?)\s*(pt|px|in|cm|mm)?\s*$)"_s,
                                            QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(value);
    const auto unit = match.captured(2).toLower();
    bool valid = false;
    const qreal length = match.captured(1).toDouble(&valid);
    if (!valid)
        return 0;
    if (unit == u"pt") return length * 96 / 72;
    if (unit == u"in") return length * 96;
    if (unit == u"cm") return length * 96 / 2.54;
    if (unit == u"mm") return length * 96 / 25.4;
    return length;
}

bool isCompatibility(const QDomElement &element, QStringView name)
{
    return localName(element.tagName()) == name && elementNamespace(element) == CompatibilityNs;
}

bool editableLegacyPreview(const QDomElement &element)
{
    if (!isWord(element, u"object") && !isWord(element, u"pict"))
        return false;
    QDomElement shape;
    for (auto node = element.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        const auto ns = elementNamespace(node);
        const auto name = localName(node.tagName());
        if ((ns == VmlNs && name == u"shapetype") || (ns == OfficeVmlNs && name == u"OLEObject"))
            continue;
        if (ns != VmlNs || (name != u"shape" && name != u"rect") || !shape.isNull())
            return false;
        shape = node;
    }
    static const QRegularExpression floating(uR"((?:^|;)\s*position\s*:\s*absolute)"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    if (shape.isNull() || floating.match(shape.attribute(u"style"_s)).hasMatch())
        return false;
    int previews = 0;
    for (auto node = shape.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (elementNamespace(node) != VmlNs)
            continue;
        const auto name = localName(node.tagName());
        if (name == u"textbox")
            return false;
        if (name == u"imagedata")
            ++previews;
    }
    return previews == 1;
}

struct PictureSource
{
    QDomElement drawing;
    QDomElement legacy;
};

PictureSource pictureSource(const QDomElement &run)
{
    QDomElement payload;
    for (auto item = run.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, u"rPr") || isWord(item, u"lastRenderedPageBreak"))
            continue;
        if (!payload.isNull())
            return {};
        payload = item;
    }
    if (isWord(payload, u"drawing"))
        return {payload, {}};
    if (editableLegacyPreview(payload))
        return {{}, payload};
    if (!isCompatibility(payload, u"AlternateContent"))
        return {};
    const auto choice = payload.firstChildElement();
    const auto fallback = choice.nextSiblingElement();
    if (!isCompatibility(choice, u"Choice") || !isCompatibility(fallback, u"Fallback")
        || !fallback.nextSiblingElement().isNull() || alternateBranch(payload) != choice)
        return {};
    const auto drawing = choice.firstChildElement();
    const auto legacy = fallback.firstChildElement();
    if (!isWord(drawing, u"drawing") || !drawing.nextSiblingElement().isNull()
        || !editableLegacyPreview(legacy) || !legacy.nextSiblingElement().isNull())
        return {};
    return {drawing, legacy};
}

QDomElement importPictureRun(QDomDocument &xml, const QDomElement &source)
{
    auto run = xml.importNode(source, true).toElement();
    const auto root = source.ownerDocument().documentElement();
    // A moved picture can leave the paragraph that declared the source XML prefixes.
    for (auto parent = source.parentNode().toElement(); !parent.isNull() && parent != root;
         parent = parent.parentNode().toElement()) {
        const auto attrs = parent.attributes();
        for (int i = 0; i < attrs.count(); ++i) {
            const auto attr = attrs.item(i).toAttr();
            const auto name = attr.nodeName();
            if ((name == u"xmlns" || name.startsWith(u"xmlns:")) && !run.hasAttribute(name))
                run.setAttribute(name, attr.value());
        }
    }
    return run;
}

QDomElement add(QDomDocument &xml, QDomElement parent, const QString &name,
                std::initializer_list<std::pair<QString, QString>> attrs = {})
{
    auto element = xml.createElement(name);
    for (const auto &[key, value] : attrs)
        element.setAttribute(key, value);
    parent.appendChild(element);
    return element;
}

QDomElement addPackageElement(QDomDocument &xml, QStringView name)
{
    auto root = xml.documentElement();
    const auto prefix = prefixOf(root.tagName());
    return add(xml, root, prefix.isEmpty() ? name.toString() : prefix.toString() + u':' + name);
}

quint64 greatestDrawingId(const QDomElement &element)
{
    quint64 id = isDrawing(element, u"docPr", WordDrawing) ? element.attribute(u"id"_s).toUInt() : 0;
    for (auto child = element.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
        id = qMax(id, greatestDrawingId(child));
    return id;
}

}

PictureRef readPicture(const QDomElement &drawing, const Styles &styles)
{
    auto container = drawingChild(drawing, u"inline", WordDrawing);
    std::optional<PictureAnchor> anchor;
    if (container.isNull()) {
        container = drawingChild(drawing, u"anchor", WordDrawing);
        if (!container.isNull())
            anchor = readAnchor(container);
    }
    const auto data = graphicData(container);
    const auto wordShape = findDrawingChild(data, u"wsp", WordShapeNs);
    const auto picture = drawingChild(data, u"pic", PictureDrawing);
    Picture result;
    const auto extent = drawingChild(container, u"extent", WordDrawing);
    result.size = QSizeF(extent.attribute(u"cx"_s).toLongLong() / EmuPerPixel,
                         extent.attribute(u"cy"_s).toLongLong() / EmuPerPixel);
    QDomElement properties;
    QDomElement locks;
    if (!wordShape.isNull()) {
        result.shape = readShape(wordShape, elementNamespace(data), styles);
        if (!result.shape)
            return {};
        properties = findDrawingChild(wordShape, u"spPr", WordShapeNs);
        locks = drawingChild(findDrawingChild(wordShape, u"cNvSpPr", WordShapeNs), u"spLocks", Drawing);
    } else {
        const auto fill = drawingChild(picture, u"blipFill", PictureDrawing);
        const auto id = relationshipValue(drawingChild(fill, u"blip", Drawing), u"embed");
        if (id.isEmpty() || !styles.loadImage)
            return {};
        result.image = styles.loadImage(id);
        if (result.image.isNull())
            return {};
        properties = drawingChild(picture, u"spPr", PictureDrawing);
        result.appearance = readPictureAppearance(fill, properties, elementNamespace(data));
        const auto nonVisual = drawingChild(picture, u"nvPicPr", PictureDrawing);
        locks = drawingChild(drawingChild(nonVisual, u"cNvPicPr", PictureDrawing), u"picLocks", Drawing);
    }
    const auto metadata = drawingChild(container, u"docPr", WordDrawing);
    result.name = metadata.attribute(u"name"_s);
    result.description = metadata.attribute(u"descr"_s);
    result.hidden = isTrue(metadata.attribute(u"hidden"_s));
    result.anchor = std::move(anchor);
    const auto transform = drawingChild(properties, u"xfrm", Drawing);
    if (result.shape) {
        const auto actual = drawingChild(transform, u"ext", Drawing);
        if (result.size.width() <= 0 && result.size.height() <= 0 && !actual.isNull())
            result.size = QSizeF(actual.attribute(u"cx"_s).toLongLong() / EmuPerPixel,
                                 actual.attribute(u"cy"_s).toLongLong() / EmuPerPixel);
        result.size = result.size.expandedTo(QSizeF(1, 1));
    } else if (result.size.isEmpty()) {
        result.size = result.image.size();
    }
    result.rotation = PictureGeometry::normalizedAngle(transform.attribute(u"rot"_s).toLongLong() / AngleUnitsPerDegree);
    result.flipHorizontal = isTrue(transform.attribute(u"flipH"_s));
    result.flipVertical = isTrue(transform.attribute(u"flipV"_s));

    if (!locks.hasAttribute(u"noChangeAspect"_s))
        locks = drawingChild(drawingChild(container, u"cNvGraphicFramePr", WordDrawing), u"graphicFrameLocks", Drawing);
    result.lockAspect = isTrue(locks.attribute(u"noChangeAspect"_s, result.shape ? u"0"_s : u"1"_s));
    return std::make_shared<const Picture>(std::move(result));
}

PictureRef readLegacyPicturePreview(const QDomElement &container, const Styles &styles)
{
    if ((!isWord(container, u"object") && !isWord(container, u"pict")) || !styles.loadImage)
        return {};
    for (auto shape = container.firstChildElement(); !shape.isNull(); shape = shape.nextSiblingElement()) {
        if (elementNamespace(shape) != VmlNs)
            continue;
        for (auto item = shape.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (elementNamespace(item) != VmlNs || localName(item.tagName()) != u"imagedata")
                continue;
            const auto id = relationshipValue(item, u"id");
            if (id.isEmpty())
                continue;
            auto image = styles.loadImage(id);
            if (image.isNull())
                continue;

            qreal width = 0;
            qreal height = 0;
            for (const auto &rule : shape.attribute(u"style"_s).split(u';', Qt::SkipEmptyParts)) {
                const auto colon = rule.indexOf(u':');
                if (colon < 0)
                    continue;
                const auto key = QStringView(rule).first(colon).trimmed();
                if (key.compare(u"width", Qt::CaseInsensitive) == 0)
                    width = vmlLength(rule.mid(colon + 1));
                else if (key.compare(u"height", Qt::CaseInsensitive) == 0)
                    height = vmlLength(rule.mid(colon + 1));
            }
            if (width <= 0)
                width = integer(container, u"dxaOrig", 0) * Twip;
            if (height <= 0)
                height = integer(container, u"dyaOrig", 0) * Twip;
            const auto intrinsic = image.size();
            if (width <= 0 && height <= 0) {
                width = intrinsic.width();
                height = intrinsic.height();
            } else if (width <= 0) {
                width = height * intrinsic.width() / intrinsic.height();
            } else if (height <= 0) {
                height = width * intrinsic.height() / intrinsic.width();
            }
            Picture preview;
            preview.image = std::move(image);
            preview.size = QSizeF(width, height);
            return std::make_shared<const Picture>(std::move(preview));
        }
    }
    return {};
}

PictureRef readPictureRun(const QDomElement &run, const Styles &styles, bool *legacyPreview)
{
    const auto source = pictureSource(run);
    if (legacyPreview)
        *legacyPreview = !source.legacy.isNull();
    return source.drawing.isNull() ? readLegacyPicturePreview(source.legacy, styles) : readPicture(source.drawing, styles);
}

static QDomElement rewritePlacement(QDomDocument &xml, const QDomElement &sourceRun, const Picture &picture)
{
    auto run = importPictureRun(xml, sourceRun);
    auto drawing = pictureSource(run).drawing;
    auto original = drawingChild(drawing, u"anchor", WordDrawing);
    if (original.isNull())
        original = drawingChild(drawing, u"inline", WordDrawing);
    if (original.isNull())
        return {};
    const auto ns = elementNamespace(original);
    auto container = xml.createElementNS(ns, picture.anchor ? u"wp:anchor"_s : u"wp:inline"_s);
    const auto attributes = original.attributes();
    for (int i = 0; i < attributes.count(); ++i) {
        const auto attribute = attributes.item(i).toAttr();
        const auto name = attribute.nodeName();
        if (name == u"xmlns:wp")
            continue;
        if (name == u"xmlns" || name.startsWith(u"xmlns:") || localName(name) == u"anchorId"
            || localName(name) == u"editId")
            container.setAttribute(name, attribute.value());
    }
    auto extent = xml.importNode(drawingChild(original, u"extent", WordDrawing), true).toElement();
    if (extent.isNull()) {
        extent = xml.createElementNS(ns, u"wp:extent"_s);
        setExtent(extent, picture.size);
    }
    if (picture.anchor)
        writeAnchor(xml, container, *picture.anchor, extent, ns);
    else
        container.appendChild(extent);
    for (const auto &name : {u"docPr", u"cNvGraphicFramePr"}) {
        const auto property = drawingChild(original, name, WordDrawing);
        if (!property.isNull())
            container.appendChild(xml.importNode(property, true));
    }
    container.appendChild(xml.importNode(drawingChild(original, u"graphic", Drawing), true));
    drawing.replaceChild(container, original);
    return run;
}

QDomElement PictureWriter::rewrite(QDomDocument &xml, const QDomElement &sourceRun, const Picture &before, const Picture &picture)
{
    const auto original = pictureSource(sourceRun);
    if (original.drawing.isNull() && !original.legacy.isNull()) {
        const auto edited = drawing(xml, picture);
        if (edited.isNull())
            return {};
        auto run = importPictureRun(xml, sourceRun);
        auto legacy = pictureSource(run).legacy;
        if (legacy.isNull())
            return {};
        // DrawingML carries the editable preview. Retain the original object and its relationships in the fallback.
        auto alternate = xml.createElementNS(QString(CompatibilityNs), u"mc:AlternateContent"_s);
        auto choice = xml.createElementNS(QString(CompatibilityNs), u"mc:Choice"_s);
        choice.setAttribute(u"xmlns:wp"_s, drawingNamespace(WordDrawing, m_strict));
        choice.setAttribute(u"Requires"_s, u"wp"_s);
        choice.appendChild(edited);
        alternate.appendChild(choice);
        auto fallback = xml.createElementNS(QString(CompatibilityNs), u"mc:Fallback"_s);
        run.replaceChild(alternate, legacy);
        fallback.appendChild(legacy);
        alternate.appendChild(fallback);
        return run;
    }
    auto run = before.anchor == picture.anchor ? importPictureRun(xml, sourceRun)
                                               : rewritePlacement(xml, sourceRun, picture);
    auto container = drawingChild(pictureSource(run).drawing, picture.anchor ? u"anchor" : u"inline", WordDrawing);
    const auto data = graphicData(container);
    const bool isShape = picture.shape.has_value();
    auto node = isShape ? findDrawingChild(data, u"wsp", WordShapeNs) : drawingChild(data, u"pic", PictureDrawing);
    if (node.isNull())
        return {};
    if (before.hidden != picture.hidden || before.description != picture.description) {
        auto metadata = drawingChild(container, u"docPr", WordDrawing);
        if (!metadata.isNull()) {
            if (picture.hidden)
                metadata.setAttribute(u"hidden"_s, 1);
            else
                metadata.removeAttribute(u"hidden"_s);
            if (picture.description.isEmpty())
                metadata.removeAttribute(u"descr"_s);
            else
                metadata.setAttribute(u"descr"_s, picture.description);
        }
    }

    const bool strict = elementNamespace(xml.documentElement()) == StrictWordNs;
    const auto wp = drawingNamespace(WordDrawing, strict);
    const auto a = drawingNamespace(Drawing, strict);
    const auto pic = drawingNamespace(PictureDrawing, strict);
    auto shape = isShape ? findDrawingChild(node, u"spPr", WordShapeNs) : drawingChild(node, u"spPr", PictureDrawing);
    const bool resized = before.size != picture.size;
    const bool transformed = before.rotation != picture.rotation || before.flipHorizontal != picture.flipHorizontal
        || before.flipVertical != picture.flipVertical;
    if (resized) {
        auto extent = drawingChild(container, u"extent", WordDrawing);
        if (extent.isNull()) {
            extent = xml.createElementNS(wp, u"wp:extent"_s);
            const auto next = drawingChild(container, u"positionV", WordDrawing);
            if (next.isNull())
                container.insertBefore(extent, container.firstChild());
            else
                container.insertAfter(extent, next);
        }
        setExtent(extent, picture.size);
    }
    if (resized || transformed || (!isShape && shape.isNull() && before.appearance != picture.appearance)) {
        if (shape.isNull()) {
            shape = xml.createElementNS(pic, u"pic:spPr"_s);
            node.insertAfter(shape, drawingChild(node, u"blipFill", PictureDrawing));
        }
        auto transform = drawingChild(shape, u"xfrm", Drawing);
        const bool newTransform = transform.isNull();
        if (newTransform) {
            transform = xml.createElementNS(a, u"a:xfrm"_s);
            shape.insertBefore(transform, shape.firstChild());
            auto offset = xml.createElementNS(a, u"a:off"_s);
            offset.setAttribute(u"x"_s, 0);
            offset.setAttribute(u"y"_s, 0);
            transform.appendChild(offset);
        }
        if (transformed || newTransform)
            setTransform(transform, picture);
        if (resized || newTransform) {
            auto extent = drawingChild(transform, u"ext", Drawing);
            if (extent.isNull()) {
                extent = xml.createElementNS(a, u"a:ext"_s);
                transform.appendChild(extent);
            }
            setExtent(extent, picture.size);
        }
    }
    if (before.lockAspect != picture.lockAspect) {
        const auto setLock = [&](QDomElement parent, QStringView name) {
            auto locks = drawingChild(parent, name, Drawing);
            if (locks.isNull()) {
                locks = xml.createElementNS(a, u"a:"_s + name);
                parent.insertBefore(locks, parent.firstChild());
            }
            locks.setAttribute(u"noChangeAspect"_s, int(picture.lockAspect));
        };
        auto frame = drawingChild(container, u"cNvGraphicFramePr", WordDrawing);
        if (!frame.isNull())
            setLock(frame, u"graphicFrameLocks");
        if (isShape) {
            auto nonVisual = findDrawingChild(node, u"cNvSpPr", WordShapeNs);
            if (nonVisual.isNull()) {
                nonVisual = xml.createElementNS(QString(WordShapeNs), u"wps:cNvSpPr"_s);
                node.insertBefore(nonVisual, shape);
            }
            setLock(nonVisual, u"spLocks");
        }
        auto nonVisual = drawingChild(node, u"nvPicPr", PictureDrawing);
        if (!nonVisual.isNull()) {
            auto settings = drawingChild(nonVisual, u"cNvPicPr", PictureDrawing);
            if (settings.isNull()) {
                settings = xml.createElementNS(pic, u"pic:cNvPicPr"_s);
                nonVisual.appendChild(settings);
            }
            setLock(settings, u"picLocks");
        }
    }
    if (!isShape) {
        auto fill = drawingChild(node, u"blipFill", PictureDrawing);
        if (before.image != picture.image) {
            auto blip = drawingChild(fill, u"blip", Drawing);
            const auto oldId = relationshipValue(blip, u"embed");
            if (oldId.isEmpty())
                return {};
            const auto id = storeImage(picture.image);
            if (id.isEmpty())
                return {};
            const auto rel = relationshipNamespace(strict);
            auto attributes = blip.attributes();
            for (int i = attributes.count() - 1; i >= 0; --i) {
                const auto attribute = attributes.item(i).toAttr();
                const auto name = attribute.name();
                if ((localName(name) == u"embed" || localName(name) == u"link")
                    && resolveNamespace(blip, prefixOf(name)) == rel)
                    blip.removeAttributeNode(attribute);
            }
            blip.setAttribute(u"xmlns:r"_s, rel);
            blip.setAttribute(u"r:embed"_s, id);
            blip.removeChild(drawingChild(blip, u"extLst", Drawing));
            m_replacedImages.insert(oldId);
        }
        if (before.appearance != picture.appearance)
            writePictureAppearance(xml, fill, shape, a, picture.appearance, &before.appearance);
    }
    if (isShape && before.shape && before.shape != picture.shape) {
        writeShapeStyle(xml, shape, a, *picture.shape, &*before.shape);
        if (picture.shape->text && picture.shape->text != before.shape->text) {
            auto body = findDrawingChild(node, u"bodyPr", WordShapeNs);
            if (body.isNull()) {
                body = xml.createElementNS(QString(WordShapeNs), u"wps:bodyPr"_s);
                node.appendChild(body);
            }
            const auto *old = before.shape->text ? &*before.shape->text : nullptr;
            writeShapeTextProperties(body, *picture.shape->text, old);
            if ((!old || picture.shape->text->paragraphs != old->paragraphs)
                && !writeShapeText(xml, node, *picture.shape->text, *this, old))
                return {};
        }
    }
    return run;
}

PictureWriter::PictureWriter(DocxPackage &parts, const QString &mainPart, const QDomDocument &source)
    : m_parts(parts), m_base(mainPart.left(mainPart.lastIndexOf(u'/') + 1)),
      m_relationshipPart(m_base + u"_rels/"_s + mainPart.mid(m_base.size()) + u".rels"_s),
      m_strict(elementNamespace(source.documentElement()) == StrictWordNs),
      m_nextDrawing(greatestDrawingId(source.documentElement()) + 1), m_sourceRoot(source.documentElement())
{
}

bool PictureWriter::openRelationships()
{
    if (!m_relationships.isNull())
        return true;
    if (m_parts.contains(m_relationshipPart)) {
        if (!readXml(m_relationships, m_parts.value(m_relationshipPart).readAll())) {
            m_error = u"无法读取 DOCX 文档关系。"_s;
            return false;
        }
    } else {
        auto root = m_relationships.createElement(u"Relationships"_s);
        root.setAttribute(u"xmlns"_s, QString(PackageRelsNs));
        m_relationships.appendChild(root);
    }
    return true;
}

QDomElement PictureWriter::hyperlink(QDomDocument &xml, const QString &target)
{
    auto link = createWord(xml, u"hyperlink");
    if (target.startsWith(u'#')) {
        setAttr(link, u"anchor", target.mid(1));
        return link;
    }
    if (!openRelationships())
        return {};
    const auto type = relationshipNamespace(m_strict) + u"/hyperlink"_s;
    const auto root = m_relationships.documentElement();
    QString id;
    QSet<QString> ids;
    for (auto rel = root.firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement()) {
        const auto entry = rel.attribute(u"Id"_s);
        ids.insert(entry);
        if (rel.attribute(u"Type"_s) == type && rel.attribute(u"Target"_s) == target && rel.attribute(u"TargetMode"_s) == u"External")
            id = entry;
    }
    if (id.isEmpty()) {
        int index = 1;
        do {
            id = u"rIdHumpLink"_s + QString::number(index++);
        } while (ids.contains(id));
        auto rel = addPackageElement(m_relationships, u"Relationship");
        rel.setAttribute(u"Id"_s, id);
        rel.setAttribute(u"Type"_s, type);
        rel.setAttribute(u"Target"_s, target);
        rel.setAttribute(u"TargetMode"_s, u"External"_s);
        m_changed = true;
    }
    link.setAttribute(u"xmlns:r"_s, relationshipNamespace(m_strict));
    link.setAttribute(u"r:id"_s, id);
    return link;
}

QString PictureWriter::storeImage(const DrawingImage &image)
{
    if (!openRelationships())
        return {};
    if (m_contentTypes.isNull() && !readXml(m_contentTypes, m_parts.value(QString(ContentTypes)).readAll())) {
        m_error = u"无法读取 DOCX 内容类型。"_s;
        return {};
    }

    auto extension = image.metafileExtension();
    auto contentType = u"image/x-"_s + extension;
    auto bytes = image.metafileBytes();
    if (extension.isEmpty()) {
        extension = u"png"_s;
        contentType = u"image/png"_s;
        QBuffer buffer(&bytes);
        if (!buffer.open(QIODevice::WriteOnly) || !image.pixels().save(&buffer, "PNG")) {
            m_error = u"无法将图片写入 DOCX。"_s;
            return {};
        }
    } else if (bytes.isEmpty()) {
        m_error = u"无法读取原始矢量图片。"_s;
        return {};
    }

    QString target;
    QString id;
    bool used;
    do {
        const auto suffix = QString::number(m_nextMedia++);
        target = u"media/humpk-picture-"_s + suffix + u'.' + extension;
        id = u"rIdHumpkPicture"_s + suffix;
        used = m_parts.contains(m_base + target);
        const auto root = m_relationships.documentElement();
        for (auto rel = root.firstChildElement(); !used && !rel.isNull(); rel = rel.nextSiblingElement())
            used = rel.attribute(u"Id"_s) == id;
    } while (used);
    m_parts.insert(m_base + target, bytes);
    auto rel = addPackageElement(m_relationships, u"Relationship");
    rel.setAttribute(u"Id"_s, id);
    rel.setAttribute(u"Type"_s, relationshipNamespace(m_strict) + u"/image"_s);
    rel.setAttribute(u"Target"_s, target);
    auto type = addPackageElement(m_contentTypes, u"Override");
    type.setAttribute(u"PartName"_s, u'/' + m_base + target);
    type.setAttribute(u"ContentType"_s, contentType);
    m_contentTypesChanged = true;
    m_changed = true;
    return id;
}

QDomElement PictureWriter::drawing(QDomDocument &xml, const Picture &picture)
{
    const auto id = picture.shape ? QString() : storeImage(picture.image);
    if (!picture.shape && id.isEmpty())
        return {};
    const auto wp = drawingNamespace(WordDrawing, m_strict);
    const auto a = drawingNamespace(Drawing, m_strict);
    const auto pic = drawingNamespace(PictureDrawing, m_strict);
    const auto cx = QString::number(qMax<qint64>(1, qRound64(picture.size.width() * EmuPerPixel)));
    const auto cy = QString::number(qMax<qint64>(1, qRound64(picture.size.height() * EmuPerPixel)));
    const auto docId = QString::number(m_nextDrawing++);
    const auto name = picture.name.isEmpty() ? (picture.shape ? u"Shape "_s : u"Picture "_s) + docId : picture.name;
    auto drawing = createWord(xml, u"drawing");
    auto container = add(xml, drawing, picture.anchor ? u"wp:anchor"_s : u"wp:inline"_s,
                         {{u"xmlns:wp"_s, wp}, {u"xmlns:a"_s, a}, {u"xmlns:pic"_s, pic},
                          {u"xmlns:r"_s, relationshipNamespace(m_strict)}});
    auto extent = xml.createElementNS(wp, u"wp:extent"_s);
    extent.setAttribute(u"cx"_s, cx);
    extent.setAttribute(u"cy"_s, cy);
    if (picture.anchor)
        writeAnchor(xml, container, *picture.anchor, extent, wp);
    else
        container.appendChild(extent);
    auto props = add(xml, container, u"wp:docPr"_s, {{u"id"_s, docId}, {u"name"_s, name}});
    if (!picture.description.isEmpty())
        props.setAttribute(u"descr"_s, picture.description);
    if (picture.hidden)
        props.setAttribute(u"hidden"_s, 1);
    auto frame = add(xml, container, u"wp:cNvGraphicFramePr"_s);
    const auto lock = picture.lockAspect ? u"1"_s : u"0"_s;
    add(xml, frame, u"a:graphicFrameLocks"_s, {{u"noChangeAspect"_s, lock}});
    auto graphic = add(xml, container, u"a:graphic"_s);
    const auto writeTransform = [&](QDomElement properties) {
        auto transform = add(xml, properties, u"a:xfrm"_s);
        setTransform(transform, picture);
        add(xml, transform, u"a:off"_s, {{u"x"_s, u"0"_s}, {u"y"_s, u"0"_s}});
        add(xml, transform, u"a:ext"_s, {{u"cx"_s, cx}, {u"cy"_s, cy}});
    };
    if (picture.shape) {
        auto data = add(xml, graphic, u"a:graphicData"_s, {{u"uri"_s, QString(WordShapeNs)}});
        auto node = add(xml, data, u"wps:wsp"_s, {{u"xmlns:wps"_s, QString(WordShapeNs)}});
        auto nonVisual = add(xml, node, u"wps:cNvSpPr"_s);
        add(xml, nonVisual, u"a:spLocks"_s, {{u"noChangeAspect"_s, lock}});
        auto shape = add(xml, node, u"wps:spPr"_s);
        writeTransform(shape);
        writeShapeStyle(xml, shape, a, *picture.shape);
        auto body = add(xml, node, u"wps:bodyPr"_s);
        if (const auto &text = picture.shape->text) {
            if (picture.shape->textBox)
                nonVisual.setAttribute(u"txBox"_s, 1);
            writeShapeTextProperties(body, *text);
            if (!writeShapeText(xml, node, *text, *this))
                return {};
        }
        return drawing;
    }
    auto data = add(xml, graphic, u"a:graphicData"_s, {{u"uri"_s, pic}});
    auto node = add(xml, data, u"pic:pic"_s);
    auto nv = add(xml, node, u"pic:nvPicPr"_s);
    add(xml, nv, u"pic:cNvPr"_s, {{u"id"_s, u"0"_s}, {u"name"_s, name}});
    auto settings = add(xml, nv, u"pic:cNvPicPr"_s);
    add(xml, settings, u"a:picLocks"_s, {{u"noChangeAspect"_s, lock}});
    auto fill = add(xml, node, u"pic:blipFill"_s);
    add(xml, fill, u"a:blip"_s, {{u"r:embed"_s, id}});
    auto stretch = add(xml, fill, u"a:stretch"_s);
    add(xml, stretch, u"a:fillRect"_s);
    auto shape = add(xml, node, u"pic:spPr"_s);
    writeTransform(shape);
    writePictureAppearance(xml, fill, shape, a, picture.appearance);
    return drawing;
}

void PictureWriter::removeUnusedImages(const QDomDocument &result)
{
    if (m_replacedImages.isEmpty())
        return;
    auto unused = m_replacedImages;
    for (auto node = QDomNode(result.documentElement()); !node.isNull() && !unused.isEmpty();) {
        const auto attributes = node.attributes();
        for (int i = 0; i < attributes.count(); ++i)
            unused.remove(attributes.item(i).nodeValue());
        if (!node.firstChild().isNull()) {
            node = node.firstChild();
        } else {
            while (!node.isNull() && node.nextSibling().isNull())
                node = node.parentNode();
            node = node.nextSibling();
        }
    }
    if (unused.isEmpty())
        return;

    const auto pathFor = [](const QDomElement &rel, const QString &base) {
        const auto target = QUrl::fromPercentEncoding(rel.attribute(u"Target"_s).toUtf8());
        return QDir::cleanPath(target.startsWith(u'/') ? target.mid(1) : base + target);
    };
    QSet<QString> media;
    const auto root = m_relationships.documentElement();
    for (auto rel = root.firstChildElement(); !rel.isNull();) {
        const auto next = rel.nextSiblingElement();
        const auto type = rel.attribute(u"Type"_s);
        if (unused.contains(rel.attribute(u"Id"_s)) && type == relationshipNamespace(m_strict) + u"/image"_s
            && rel.attribute(u"TargetMode"_s) != u"External") {
            media.insert(pathFor(rel, m_base));
            m_relationships.documentElement().removeChild(rel);
        }
        rel = next;
    }

    const auto keepReferenced = [&](const QDomDocument &relations, const QString &base) {
        const auto relationships = relations.documentElement();
        for (auto rel = relationships.firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement()) {
            if (rel.attribute(u"TargetMode"_s) != u"External")
                media.remove(pathFor(rel, base));
        }
    };
    keepReferenced(m_relationships, m_base);
    for (auto it = m_parts.cbegin(); it != m_parts.cend() && !media.isEmpty(); ++it) {
        const auto &path = it.key();
        if (path == m_relationshipPart || !path.endsWith(u".rels"))
            continue;
        const auto directory = path.lastIndexOf(u"_rels/"_s);
        if (directory < 0)
            continue;
        QDomDocument relations;
        if (!readXml(relations, it->readAll()))
            return;
        keepReferenced(relations, path.left(directory));
    }

    for (const auto &path : media)
        m_parts.remove(path);
    auto types = m_contentTypes.documentElement();
    for (auto type = types.firstChildElement(); !type.isNull();) {
        const auto next = type.nextSiblingElement();
        const auto part = QUrl::fromPercentEncoding(type.attribute(u"PartName"_s).toUtf8());
        if (localName(type.tagName()) == u"Override" && part.startsWith(u'/') && media.contains(part.mid(1))) {
            types.removeChild(type);
            m_contentTypesChanged = true;
        }
        type = next;
    }
}

QString PictureWriter::bookmarkId(const QString &name)
{
    if (m_nextBookmark < 0) {
        m_nextBookmark = 0;
        visitElements(m_sourceRoot, [this](const QDomElement &node) {
            if (!isWord(node, u"bookmarkStart"))
                return;
            const auto id = attr(node, u"id").toLongLong();
            if (id < std::numeric_limits<qint64>::max())
                m_nextBookmark = qMax(m_nextBookmark, id + 1);
            m_bookmarks.insert(attr(node, u"name"));
        });
    }
    if (m_bookmarks.contains(name) || m_nextBookmark == std::numeric_limits<qint64>::max())
        return {};
    m_bookmarks.insert(name);
    return QString::number(m_nextBookmark++);
}

void PictureWriter::deferRevisionId(QDomElement wrapper, const QString &id)
{
    m_pendingRevisionIds.append({std::move(wrapper), id});
}

void PictureWriter::assignRevisionIds(const QDomElement &root)
{
    if (m_pendingRevisionIds.isEmpty())
        return;
    QSet<qint64> used;
    visitElements(root, [&used](const QDomElement &node) {
        if (!isTrackChangeElement(node))
            return;
        bool valid = false;
        const auto id = attr(node, u"id").toLongLong(&valid);
        if (valid)
            used.insert(id);
    });
    qint64 next = 0;
    for (auto &[wrapper, requested] : m_pendingRevisionIds) {
        bool valid = false;
        auto id = requested.toLongLong(&valid);
        if (!valid || used.contains(id)) {
            while (used.contains(next))
                next = next == std::numeric_limits<qint64>::max() ? 0 : next + 1;
            id = next;
        }
        used.insert(id);
        setAttr(wrapper, u"id", QString::number(id));
    }
    m_pendingRevisionIds.clear();
}

void PictureWriter::finish(const QDomDocument &result)
{
    assignRevisionIds(result.documentElement());
    if (!m_changed)
        return;
    removeUnusedImages(result);
    m_parts.insert(m_relationshipPart, m_relationships.toByteArray(-1));
    if (m_contentTypesChanged)
        m_parts.insert(QString(ContentTypes), m_contentTypes.toByteArray(-1));
}

}
