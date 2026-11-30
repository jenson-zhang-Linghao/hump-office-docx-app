#include "io/docx/drawing/DocxShape.h"
#include "io/docx/DocxXml.h"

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

void collectText(const QDomElement &parent, QString &text)
{
    for (auto node = parent.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (isWord(node, u"t"))
            text += node.text();
        else if (isWord(node, u"br") || isWord(node, u"cr"))
            text += u'\n';
        else if (isWord(node, u"tab"))
            text += u'\t';
        else if (isWord(node, u"r") || isWord(node, u"hyperlink") || isWord(node, u"ins"))
            collectText(node, text);
    }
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

std::optional<GraphicShape> readShape(const QDomElement &node, const QString &ns)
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

    const auto text = child(findDrawingChild(node, u"txbx", WordShapeNs), u"txbxContent");
    if (!text.isNull()) {
        ShapeText box;
        QStringList paragraphs;
        for (auto paragraph = text.firstChildElement(); !paragraph.isNull(); paragraph = paragraph.nextSiblingElement()) {
            if (isWord(paragraph, u"p")) {
                QString lineText;
                collectText(paragraph, lineText);
                paragraphs.append(lineText);
                for (auto run = paragraph.firstChildElement(); !run.isNull(); run = run.nextSiblingElement()) {
                    if (isWord(run, u"pPr"))
                        continue;
                    if (!isWord(run, u"r")) {
                        box.editable = false;
                        continue;
                    }
                    for (auto token = run.firstChildElement(); !token.isNull(); token = token.nextSiblingElement()) {
                        if (!isWord(token, u"rPr") && !isWord(token, u"t") && !isWord(token, u"tab")
                            && !isWord(token, u"br") && !isWord(token, u"cr"))
                            box.editable = false;
                    }
                }
            } else {
                box.editable = false;
            }
        }
        box.text = paragraphs.join(u'\n');
        const auto body = findDrawingChild(node, u"bodyPr", WordShapeNs);
        const auto inset = [&](const QString &key, qreal fallback) {
            return body.hasAttribute(key) ? body.attribute(key).toLongLong() / EmuPerPixel : fallback;
        };
        box.insets = QMarginsF(inset(u"lIns"_s, box.insets.left()), inset(u"tIns"_s, box.insets.top()),
                               inset(u"rIns"_s, box.insets.right()), inset(u"bIns"_s, box.insets.bottom()));
        const auto align = body.attribute(u"anchor"_s);
        if (align == u"ctr")
            box.verticalAlignment = Qt::AlignVCenter;
        else if (align == u"b")
            box.verticalAlignment = Qt::AlignBottom;
        shape.text = std::move(box);
    }
    return shape;
}

void writeShapeText(QDomDocument &xml, QDomElement node, const ShapeText &text)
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
    const auto rows = text.text.split(u'\n');
    auto existing = content.firstChildElement();
    for (const auto &row : rows) {
        auto paragraph = existing;
        if (paragraph.isNull()) {
            paragraph = createWord(xml, u"p");
            content.appendChild(paragraph);
        } else {
            existing = existing.nextSiblingElement();
        }
        QString old;
        collectText(paragraph, old);
        if (old == row)
            continue;

        QList<QDomElement> runs;
        for (auto run = paragraph.firstChildElement(); !run.isNull(); run = run.nextSiblingElement()) {
            if (isWord(run, u"r"))
                runs.append(run);
        }
        if (runs.isEmpty()) {
            auto run = createWord(xml, u"r");
            paragraph.appendChild(run);
            runs.append(run);
        }
        qsizetype offset = 0;
        for (qsizetype i = 0; i < runs.size(); ++i) {
            auto run = runs.at(i);
            QString previous;
            collectText(run, previous);
            qsizetype length = i + 1 == runs.size() ? row.size() - offset : qMin(previous.size(), row.size() - offset);
            if (length > 0 && offset + length < row.size() && row.at(offset + length).isLowSurrogate())
                --length;
            const auto value = row.mid(offset, length);
            offset += value.size();
            if (value == previous)
                continue;
            for (auto item = run.firstChildElement(); !item.isNull();) {
                const auto next = item.nextSiblingElement();
                if (!isWord(item, u"rPr"))
                    run.removeChild(item);
                item = next;
            }
            const auto pieces = value.split(u'\t');
            for (qsizetype p = 0; p < pieces.size(); ++p) {
                if (p > 0)
                    run.appendChild(createWord(xml, u"tab"));
                auto token = createWord(xml, u"t");
                token.setAttribute(u"xml:space"_s, u"preserve"_s);
                token.appendChild(xml.createTextNode(pieces.at(p)));
                run.appendChild(token);
            }
        }
    }
    while (!existing.isNull()) {
        auto next = existing.nextSiblingElement();
        content.removeChild(existing);
        existing = next;
    }
}

void writeShapeStyle(QDomDocument &xml, QDomElement properties, const QString &ns,
                     const GraphicShape &shape, const GraphicShape *before)
{
    if (!before) {
        auto geometry = appendDrawing(xml, properties, ns, u"prstGeom");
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
