#include "io/docx/drawing/DocxPicture.h"
#include "io/docx/DocxXml.h"
#include "io/docx/drawing/AnchorXml.h"
#include "io/docx/drawing/DocxShape.h"
#include "layout/drawing/PictureGeometry.h"

#include <QBuffer>
#include <QSet>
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

QString embedId(const QDomElement &blip)
{
    const auto attrs = blip.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const auto attribute = attrs.item(i).toAttr();
        const auto name = attribute.nodeName();
        const auto prefix = prefixOf(name);
        if (localName(name) != u"embed" || prefix.isEmpty())
            continue;
        const auto ns = resolveNamespace(blip, prefix);
        if (ns == relationshipNamespace(false) || ns == relationshipNamespace(true))
            return attribute.value();
    }
    return {};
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

PictureRef readPicture(const QDomElement &drawing, const ImageLoader &loadImage)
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
        result.shape = readShape(wordShape, elementNamespace(data));
        if (!result.shape)
            return {};
        properties = findDrawingChild(wordShape, u"spPr", WordShapeNs);
        locks = drawingChild(findDrawingChild(wordShape, u"cNvSpPr", WordShapeNs), u"spLocks", Drawing);
    } else {
        const auto fill = drawingChild(picture, u"blipFill", PictureDrawing);
        const auto id = embedId(drawingChild(fill, u"blip", Drawing));
        if (id.isEmpty() || !loadImage)
            return {};
        result.image = loadImage(id);
        if (result.image.isNull())
            return {};
        properties = drawingChild(picture, u"spPr", PictureDrawing);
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

static QDomElement rewritePlacement(QDomDocument &xml, const QDomElement &sourceRun, const Picture &picture)
{
    auto run = xml.importNode(sourceRun, true).toElement();
    auto drawing = child(run, u"drawing");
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

QDomElement rewritePicture(QDomDocument &xml, const QDomElement &sourceRun, const Picture &before, const Picture &picture)
{
    auto run = before.anchor == picture.anchor ? xml.importNode(sourceRun, true).toElement()
                                               : rewritePlacement(xml, sourceRun, picture);
    auto container = drawingChild(child(run, u"drawing"), picture.anchor ? u"anchor" : u"inline", WordDrawing);
    const auto data = graphicData(container);
    const bool isShape = picture.shape.has_value();
    auto node = isShape ? findDrawingChild(data, u"wsp", WordShapeNs) : drawingChild(data, u"pic", PictureDrawing);
    if (node.isNull())
        return {};
    if (before.hidden != picture.hidden) {
        auto metadata = drawingChild(container, u"docPr", WordDrawing);
        if (!metadata.isNull()) {
            if (picture.hidden)
                metadata.setAttribute(u"hidden"_s, 1);
            else
                metadata.removeAttribute(u"hidden"_s);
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
    if (resized || transformed) {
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
        if (transformed)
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
    if (isShape && before.shape && before.shape != picture.shape) {
        writeShapeStyle(xml, shape, a, *picture.shape, &*before.shape);
        if (picture.shape->text && picture.shape->text != before.shape->text)
            writeShapeText(xml, node, *picture.shape->text);
    }
    return run;
}

PictureWriter::PictureWriter(ZipPackage &parts, const QString &mainPart, const QDomDocument &source)
    : m_parts(parts), m_base(mainPart.left(mainPart.lastIndexOf(u'/') + 1)),
      m_relationshipPart(m_base + u"_rels/"_s + mainPart.mid(m_base.size()) + u".rels"_s),
      m_strict(elementNamespace(source.documentElement()) == StrictWordNs),
      m_nextDrawing(greatestDrawingId(source.documentElement()) + 1)
{
}

bool PictureWriter::openRelationships()
{
    if (!m_relationships.isNull())
        return true;
    if (m_parts.contains(m_relationshipPart)) {
        if (!readXml(m_relationships, m_parts.value(m_relationshipPart))) {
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

QString PictureWriter::storeImage(const QImage &image)
{
    if (!openRelationships())
        return {};
    if (m_contentTypes.isNull() && !readXml(m_contentTypes, m_parts.value(QString(ContentTypes)))) {
        m_error = u"无法读取 DOCX 内容类型。"_s;
        return {};
    }

    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        m_error = u"无法将图片写入 DOCX。"_s;
        return {};
    }

    QString target;
    QString id;
    bool used;
    do {
        const auto suffix = QString::number(m_nextMedia++);
        target = u"media/humpk-picture-"_s + suffix + u".png"_s;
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
    type.setAttribute(u"ContentType"_s, u"image/png"_s);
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
            nonVisual.setAttribute(u"txBox"_s, 1);
            body.setAttribute(u"lIns"_s, qRound64(text->insets.left() * EmuPerPixel));
            body.setAttribute(u"tIns"_s, qRound64(text->insets.top() * EmuPerPixel));
            body.setAttribute(u"rIns"_s, qRound64(text->insets.right() * EmuPerPixel));
            body.setAttribute(u"bIns"_s, qRound64(text->insets.bottom() * EmuPerPixel));
            if (text->verticalAlignment.testFlag(Qt::AlignVCenter))
                body.setAttribute(u"anchor"_s, u"ctr"_s);
            else if (text->verticalAlignment.testFlag(Qt::AlignBottom))
                body.setAttribute(u"anchor"_s, u"b"_s);
            writeShapeText(xml, node, *text);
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
    auto geometry = add(xml, shape, u"a:prstGeom"_s, {{u"prst"_s, u"rect"_s}});
    add(xml, geometry, u"a:avLst"_s);
    return drawing;
}

void PictureWriter::finish()
{
    if (!m_changed)
        return;
    m_parts.insert(m_relationshipPart, m_relationships.toByteArray(-1));
    if (m_contentTypesChanged)
        m_parts.insert(QString(ContentTypes), m_contentTypes.toByteArray(-1));
}

}
