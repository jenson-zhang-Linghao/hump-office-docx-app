#include "io/docx/drawing/DocxShape.h"
#include "io/docx/DocxXml.h"
#include "io/docx/DocxParagraph.h"

#include <algorithm>
#include <QtMath>

namespace Docx {
using namespace Qt::StringLiterals;

namespace {

constexpr qreal EmuPerPixel = 9525;

QColor readColor(const QDomElement &element, const QString &ns)
{
    const auto rgb = findDrawingChild(element, u"srgbClr", ns);
    auto color = wordColor(rgb.attribute(u"val"_s));
    const auto alpha = findDrawingChild(rgb, u"alpha", ns);
    if (color.isValid() && !alpha.isNull())
        color.setAlphaF(qBound(0.0, alpha.attribute(u"val"_s).toInt() / 100000.0, 1.0));
    return color;
}

QDomElement appendDrawing(QDomDocument &xml, QDomElement parent, const QString &ns, QStringView name)
{
    auto node = xml.createElementNS(ns, u"a:"_s + name);
    parent.appendChild(node);
    return node;
}

void writeFill(QDomDocument &xml, QDomElement parent, const QString &ns, const QColor &color)
{
    const QStringView fills[]{u"noFill", u"solidFill", u"gradFill", u"blipFill", u"pattFill", u"grpFill"};
    for (const auto name : fills) {
        const auto existing = findDrawingChild(parent, name, ns);
        if (!existing.isNull())
            parent.removeChild(existing);
    }

    auto fill = xml.createElementNS(ns, color.isValid() ? u"a:solidFill"_s : u"a:noFill"_s);
    auto after = findDrawingChild(parent, u"prstGeom", ns);
    if (after.isNull())
        after = findDrawingChild(parent, u"custGeom", ns);
    if (after.isNull())
        after = findDrawingChild(parent, u"xfrm", ns);
    if (!after.isNull())
        parent.insertAfter(fill, after);
    else
        parent.insertBefore(fill, parent.firstChild());
    if (color.isValid()) {
        auto rgb = appendDrawing(xml, fill, ns, u"srgbClr");
        rgb.setAttribute(u"val"_s, color.name(QColor::HexRgb).mid(1).toUpper());
        if (color.alpha() < 255)
            appendDrawing(xml, rgb, ns, u"alpha").setAttribute(u"val"_s, qRound(color.alphaF() * 100000));
    }
}

}

QDomElement findDrawingChild(const QDomElement &parent, QStringView name, QStringView ns)
{
    for (auto node = parent.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (localName(node.tagName()) == name && elementNamespace(node) == ns)
            return node;
    }
    return {};
}

std::optional<GraphicShape> readShape(const QDomElement &node, const QString &ns, const Styles &styles)
{
    const auto properties = findDrawingChild(node, u"spPr", WordShapeNs);
    if (properties.isNull() || !findDrawingChild(properties, u"custGeom", ns).isNull())
        return {};
    auto preset = findDrawingChild(properties, u"prstGeom", ns).attribute(u"prst"_s, u"rect"_s);
    if (preset == u"straightConnector1")
        preset = u"line"_s;
    else if (preset == u"mathPlus")
        preset = u"plus"_s;
    const auto found = std::ranges::find_if(ShapePresetNames, [&](QStringView name) { return name == preset; });
    if (found == ShapePresetNames.end())
        return {};

    GraphicShape shape;
    shape.preset = ShapePreset(found - ShapePresetNames.begin());
    const auto style = findDrawingChild(node, u"style", WordShapeNs);
    const auto color = [&](const QDomElement &parent, QStringView reference, const QColor &fallback) -> QColor {
        if (!findDrawingChild(parent, u"noFill", ns).isNull())
            return {};
        auto paint = findDrawingChild(parent, u"solidFill", ns);
        if (paint.isNull()) {
            paint = findDrawingChild(style, reference, ns);
            if (paint.attribute(u"idx"_s) == u"0")
                paint = {};
        }
        const auto rgb = readColor(paint, ns);
        return rgb.isValid() || paint.isNull() ? rgb : fallback;
    };
    shape.fill = color(properties, u"fillRef", shape.fill);
    const auto line = findDrawingChild(properties, u"ln", ns);
    shape.outline = color(line, u"lnRef", shape.outline);
    if (line.hasAttribute(u"w"_s))
        shape.outlineWidth = qMax(0.0, line.attribute(u"w"_s).toLongLong() / EmuPerPixel);

    const auto kind = findDrawingChild(node, u"cNvSpPr", WordShapeNs).attribute(u"txBox"_s);
    shape.textBox = kind == u"1" || kind == u"true";
    const auto text = child(findDrawingChild(node, u"txbx", WordShapeNs), u"txbxContent");
    if (!text.isNull()) {
        ShapeText box;
        box.paragraphs.clear();
        QList<RunSource> sources;
        for (auto item = text.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (!isWord(item, u"p")) {
                box.editable = false;
                continue;
            }
            Paragraph paragraph;
            readParagraphStyle(styles, child(item, u"pPr"), paragraph);
            paragraph.sourceIndex = int(box.paragraphs.size());
            // Text boxes use body runs. Complex inline objects keep their original XML.
            const auto supported = [&] {
                for (auto run = item.firstChildElement(); !run.isNull(); run = run.nextSiblingElement()) {
                    if (isWord(run, u"pPr"))
                        continue;
                    if (isWord(run, u"hyperlink") || isWord(run, u"ins") || isWord(run, u"del"))
                        continue;
                    if (!isWord(run, u"r"))
                        return false;
                    for (auto token = run.firstChildElement(); !token.isNull(); token = token.nextSiblingElement()) {
                        if (!isWord(token, u"rPr") && !isWord(token, u"t") && !isWord(token, u"tab")
                            && !isWord(token, u"br") && !isWord(token, u"cr"))
                            return false;
                    }
                }
                return simpleParagraph(item, styles);
            }();
            if (supported) {
                paragraph.runs = readEditableRuns(item, styles, paragraph.textFormat, sources);
            } else {
                box.editable = false;
                paragraph.runs = readDisplayRuns(item, styles, paragraph.textFormat);
                paragraph.runs.removeIf([](const Run &run) { return bool(run.picture); });
            }
            box.paragraphs.append(std::move(paragraph));
        }
        if (box.paragraphs.isEmpty())
            box.paragraphs.append(Paragraph{});
        const auto body = findDrawingChild(node, u"bodyPr", WordShapeNs);
        const auto inset = [&](const QString &key, qreal fallback) {
            return body.hasAttribute(key) ? body.attribute(key).toLongLong() / EmuPerPixel : fallback;
        };
        box.insets = QMarginsF(inset(u"lIns"_s, box.insets.left()), inset(u"tIns"_s, box.insets.top()),
                               inset(u"rIns"_s, box.insets.right()), inset(u"bIns"_s, box.insets.bottom()));
        const auto direction = body.attribute(u"vert"_s);
        if (direction == u"eaVert" || direction == u"vert" || direction == u"vert270")
            box.direction = TextBoxDirection::Vertical;
        const auto align = body.attribute(u"anchor"_s);
        if (align == u"ctr")
            box.verticalAlignment = Qt::AlignVCenter;
        else if (align == u"b")
            box.verticalAlignment = Qt::AlignBottom;
        shape.text = std::move(box);
    }
    return shape;
}

bool writeShapeText(QDomDocument &xml, QDomElement node, const ShapeText &text,
                    PictureWriter &pictures, const ShapeText *before)
{
    auto box = findDrawingChild(node, u"txbx", WordShapeNs);
    if (box.isNull()) {
        box = xml.createElementNS(QString(WordShapeNs), u"wps:txbx"_s);
        node.insertBefore(box, findDrawingChild(node, u"bodyPr", WordShapeNs));
    }
    auto content = child(box, u"txbxContent");
    if (content.isNull()) {
        content = createWord(xml, u"txbxContent");
        box.appendChild(content);
    }

    QList<BlockSource> blocks;
    QList<RunSource> runs;
    if (before && before->editable) {
        const Styles styles(QDomDocument{});
        for (auto item = content.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (blocks.size() >= before->paragraphs.size())
                break;
            const auto &snapshot = before->paragraphs.at(blocks.size());
            readEditableRuns(item, styles, {}, runs);
            for (const auto &run : snapshot.runs) {
                if (run.sourceIndex >= 0 && run.sourceIndex < runs.size())
                    runs[run.sourceIndex].format = run.format;
            }
            blocks.append({item, snapshot});
        }
    }
    while (!content.firstChild().isNull())
        content.removeChild(content.firstChild());
    QSet<int> used;
    for (const auto &paragraph : text.paragraphs) {
        const int index = paragraph.sourceIndex;
        const auto *source = index >= 0 && index < blocks.size() ? &blocks.at(index) : nullptr;
        const bool first = source && !used.contains(index);
        if (first && paragraph == source->snapshot) {
            content.appendChild(source->element);
        } else {
            const auto written = writeParagraph(xml, paragraph, source, first, runs, pictures);
            if (written.isNull())
                return false;
            content.appendChild(written);
        }
        if (source)
            used.insert(index);
    }
    if (content.firstChildElement().isNull())
        content.appendChild(createWord(xml, u"p"));
    return true;
}

void writeShapeTextProperties(QDomElement body, const ShapeText &text, const ShapeText *before)
{
    if (!before || text.insets != before->insets) {
        body.setAttribute(u"lIns"_s, qRound64(text.insets.left() * EmuPerPixel));
        body.setAttribute(u"tIns"_s, qRound64(text.insets.top() * EmuPerPixel));
        body.setAttribute(u"rIns"_s, qRound64(text.insets.right() * EmuPerPixel));
        body.setAttribute(u"bIns"_s, qRound64(text.insets.bottom() * EmuPerPixel));
    }
    if (!before || text.verticalAlignment != before->verticalAlignment) {
        if (text.verticalAlignment.testFlag(Qt::AlignVCenter))
            body.setAttribute(u"anchor"_s, u"ctr"_s);
        else if (text.verticalAlignment.testFlag(Qt::AlignBottom))
            body.setAttribute(u"anchor"_s, u"b"_s);
        else
            body.removeAttribute(u"anchor"_s);
    }
    if (!before || text.direction != before->direction) {
        if (text.direction == TextBoxDirection::Vertical)
            body.setAttribute(u"vert"_s, u"eaVert"_s);
        else
            body.removeAttribute(u"vert"_s);
    }
}

void writeShapeStyle(QDomDocument &xml, QDomElement properties, const QString &ns,
                     const GraphicShape &shape, const GraphicShape *before)
{
    if (!before || shape.preset != before->preset) {
        auto geometry = findDrawingChild(properties, u"prstGeom", ns);
        if (geometry.isNull()) {
            geometry = xml.createElementNS(ns, u"a:prstGeom"_s);
            properties.insertAfter(geometry, findDrawingChild(properties, u"xfrm", ns));
        } else {
            geometry.removeChild(findDrawingChild(geometry, u"avLst", ns));
        }
        geometry.setAttribute(u"prst"_s, QString(ShapePresetNames.at(std::size_t(shape.preset))));
        appendDrawing(xml, geometry, ns, u"avLst");
    }
    if (!before || shape.fill != before->fill)
        writeFill(xml, properties, ns, shape.fill);
    const bool outlineChanged = !before || shape.outline != before->outline;
    const bool widthChanged = !before || shape.outlineWidth != before->outlineWidth;
    if (outlineChanged || widthChanged) {
        auto line = findDrawingChild(properties, u"ln", ns);
        if (line.isNull()) {
            line = xml.createElementNS(ns, u"a:ln"_s);
            QDomElement next;
            for (const auto name : {u"effectLst", u"effectDag", u"scene3d", u"sp3d", u"extLst"}) {
                next = findDrawingChild(properties, name, ns);
                if (!next.isNull())
                    break;
            }
            if (next.isNull())
                properties.appendChild(line);
            else
                properties.insertBefore(line, next);
        }
        if (outlineChanged)
            writeFill(xml, line, ns, shape.outline);
        if (widthChanged)
            line.setAttribute(u"w"_s, qRound64(shape.outlineWidth * EmuPerPixel));
    }
}

}
