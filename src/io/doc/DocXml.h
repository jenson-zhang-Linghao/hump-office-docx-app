#pragma once

#include <QDomDocument>

namespace LegacyDoc {
using namespace Qt::StringLiterals;

inline constexpr auto WordNamespace = u"http://schemas.openxmlformats.org/wordprocessingml/2006/main";
inline constexpr auto RelationshipNamespace = u"http://schemas.openxmlformats.org/officeDocument/2006/relationships";
inline constexpr auto PackageRelationshipNamespace = u"http://schemas.openxmlformats.org/package/2006/relationships";
inline constexpr auto WordDrawingNamespace = u"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing";
inline constexpr auto DrawingNamespace = u"http://schemas.openxmlformats.org/drawingml/2006/main";
inline constexpr auto PictureNamespace = u"http://schemas.openxmlformats.org/drawingml/2006/picture";

inline QDomElement element(QDomNode parent, QStringView name)
{
    auto node = parent.ownerDocument().createElement(name.toString());
    parent.appendChild(node);
    return node;
}

inline QDomElement wordElement(QDomNode parent, QStringView name)
{
    return element(parent, u"w:"_s + name);
}

inline void wordAttr(QDomElement element, QStringView name, const QString &value)
{
    element.setAttribute(u"w:"_s + name, value);
}

inline void wordAttr(QDomElement element, QStringView name, qint64 value)
{
    wordAttr(element, name, QString::number(value));
}

inline QDomElement wordValue(QDomNode parent, QStringView name, const QString &value)
{
    auto node = wordElement(parent, name);
    wordAttr(node, u"val", value);
    return node;
}

inline QDomElement wordValue(QDomNode parent, QStringView name, qint64 value)
{
    return wordValue(parent, name, QString::number(value));
}

inline QDomDocument wordPart(QStringView name, bool drawings = false)
{
    QDomDocument xml;
    auto root = xml.createElement(u"w:"_s + name);
    root.setAttribute(u"xmlns:w"_s, QString(WordNamespace));
    if (drawings) {
        root.setAttribute(u"xmlns:r"_s, QString(RelationshipNamespace));
        root.setAttribute(u"xmlns:wp"_s, QString(WordDrawingNamespace));
        root.setAttribute(u"xmlns:a"_s, QString(DrawingNamespace));
        root.setAttribute(u"xmlns:pic"_s, QString(PictureNamespace));
    }
    xml.appendChild(root);
    return xml;
}

}
