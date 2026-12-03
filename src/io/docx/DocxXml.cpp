#include "io/docx/DocxXml.h"

#include <QRegularExpression>
#include <algorithm>
#include <array>
#include <cmath>

namespace Docx {
using namespace Qt::StringLiterals;

const QString WordNs = u"http://schemas.openxmlformats.org/wordprocessingml/2006/main"_s;

bool readXml(QDomDocument &xml, const QByteArray &bytes)
{
    // Keep xmlns attributes, including prefixes used only in mc:Ignorable and mc:Choice.
    return bool(xml.setContent(bytes, QDomDocument::ParseOption::PreserveSpacingOnlyNodes))
        && xml.doctype().name().isEmpty();
}

QStringView localName(QStringView qualified)
{
    return qualified.mid(qualified.indexOf(u':') + 1);
}

QStringView prefixOf(QStringView qualified)
{
    const auto colon = qualified.indexOf(u':');
    return colon < 0 ? QStringView() : qualified.left(colon);
}

QString resolveNamespace(const QDomElement &element, QStringView prefix)
{
    const auto declaration = prefix.isEmpty() ? u"xmlns"_s : u"xmlns:"_s + prefix;
    for (auto node = QDomNode(element); !node.isNull(); node = node.parentNode()) {
        const auto current = node.toElement();
        if (current.hasAttribute(declaration))
            return current.attribute(declaration);
        if (current.prefix() == prefix && !current.namespaceURI().isEmpty())
            return current.namespaceURI();
    }
    // During export, cloned paragraph and run properties can still be detached.
    return element.ownerDocument().documentElement().attribute(declaration);
}

QString elementNamespace(const QDomElement &element)
{
    if (!element.namespaceURI().isEmpty())
        return element.namespaceURI();
    const auto name = element.tagName();
    return resolveNamespace(element, prefixOf(name));
}

bool isWord(const QDomElement &element, QStringView name)
{
    const auto tag = element.tagName();
    if (localName(tag) != name)
        return false;
    const auto ns = elementNamespace(element);
    return ns == WordNs || ns == StrictWordNs;
}

namespace {

constexpr auto Compatibility = u"http://schemas.openxmlformats.org/markup-compatibility/2006";

bool supportedNamespace(QStringView uri)
{
    static constexpr std::array<QStringView, 12> supported{
        u"http://schemas.openxmlformats.org/wordprocessingml/2006/main", StrictWordNs,
        u"http://schemas.openxmlformats.org/drawingml/2006/main", u"http://purl.oclc.org/ooxml/drawingml/main",
        u"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing",
        u"http://purl.oclc.org/ooxml/drawingml/wordprocessingDrawing",
        u"http://schemas.openxmlformats.org/drawingml/2006/picture", u"http://purl.oclc.org/ooxml/drawingml/picture",
        u"http://schemas.microsoft.com/office/word/2010/wordprocessingShape",
        u"urn:schemas-microsoft-com:vml", u"urn:schemas-microsoft-com:office:office", Compatibility
    };
    return std::ranges::find(supported, uri) != supported.end();
}

QString compatibilityAttribute(const QDomElement &element, QStringView name)
{
    const auto attributes = element.attributes();
    for (int i = 0; i < attributes.count(); ++i) {
        const auto attribute = attributes.item(i).toAttr();
        const auto qualified = attribute.nodeName();
        if (localName(qualified) == name
            && (attribute.namespaceURI() == Compatibility
                || (!prefixOf(qualified).isEmpty() && resolveNamespace(element, prefixOf(qualified)) == Compatibility)))
            return attribute.value().simplified();
    }
    return {};
}

}

bool isAlternateContent(const QDomElement &element)
{
    return localName(element.tagName()) == u"AlternateContent" && elementNamespace(element) == Compatibility;
}

QDomElement alternateBranch(const QDomElement &element)
{
    QDomElement fallback;
    for (auto node = element.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (elementNamespace(node) != Compatibility)
            continue;
        const auto tag = node.tagName();
        if (localName(tag) == u"Fallback") {
            if (fallback.isNull())
                fallback = node;
        } else if (localName(tag) == u"Choice") {
            const auto requiresPrefixes = node.attribute(u"Requires"_s).simplified().split(u' ', Qt::SkipEmptyParts);
            if (!requiresPrefixes.isEmpty() && std::ranges::all_of(requiresPrefixes, [&](const QString &prefix) {
                return supportedNamespace(resolveNamespace(node, prefix));
            }))
                return node;
        }
    }
    return fallback;
}

QList<QDomElement> compatibleChildren(const QDomElement &parent)
{
    QList<QDomElement> result;
    for (auto node = parent.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (isAlternateContent(node)) {
            result.append(compatibleChildren(alternateBranch(node)));
            continue;
        }
        const auto uri = elementNamespace(node);
        if (uri.isEmpty() || supportedNamespace(uri)) {
            result.append(node);
            continue;
        }
        bool ignorable = false;
        bool process = false;
        for (auto scope = node; !scope.isNull() && !(ignorable && process); scope = scope.parentNode().toElement()) {
            const auto prefixes = compatibilityAttribute(scope, u"Ignorable").split(u' ', Qt::SkipEmptyParts);
            for (const auto &prefix : prefixes)
                ignorable |= resolveNamespace(scope, prefix) == uri;
            const auto names = compatibilityAttribute(scope, u"ProcessContent").split(u' ', Qt::SkipEmptyParts);
            for (const auto &qualified : names) {
                const auto prefix = prefixOf(qualified);
                const auto name = localName(qualified);
                process |= !prefix.isEmpty() && resolveNamespace(scope, prefix) == uri
                    && (name == u"*" || name == localName(node.tagName()));
            }
        }
        if (!ignorable)
            result.append(node);
        else if (process)
            result.append(compatibleChildren(node));
    }
    return result;
}

QDomElement child(const QDomElement &parent, QStringView name)
{
    for (auto item = parent.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, name))
            return item;
    }
    return {};
}

QDomAttr wordAttribute(const QDomElement &element, QStringView name)
{
    const auto target = elementNamespace(element);
    const auto attributes = element.attributes();
    for (int i = 0; i < attributes.count(); ++i) {
        const auto attribute = attributes.item(i).toAttr();
        const auto qualified = attribute.nodeName();
        if (localName(qualified) != name)
            continue;
        const auto prefix = prefixOf(qualified);
        if (attribute.namespaceURI() == target && !target.isEmpty())
            return attribute;
        if (!prefix.isEmpty() && resolveNamespace(element, prefix) == target && !target.isEmpty())
            return attribute;
    }
    return {};
}

QString attr(const QDomElement &element, QStringView name)
{
    return wordAttribute(element, name).value();
}

int integer(const QDomElement &element, QStringView name, int fallback)
{
    bool valid = false;
    const int number = attr(element, name).toInt(&valid);
    return valid ? number : fallback;
}

static qreal measurement(const QString &value, qreal unitsPerPoint, qreal fallback)
{
    bool valid = false;
    const auto integer = value.toLongLong(&valid);
    if (valid)
        return integer;

    static const QRegularExpression absolute(uR"(^([+-]?(?:[0-9]+(?:\.[0-9]+)?|\.[0-9]+))(mm|cm|in|pt|pc|pi)$)"_s);
    const auto match = absolute.match(value.trimmed());
    if (!match.hasMatch())
        return fallback;
    const auto unit = match.capturedView(2);
    const auto points = unit == u"in" ? 72.0 : unit == u"cm" ? 72.0 / 2.54
        : unit == u"mm" ? 72.0 / 25.4 : unit == u"pt" ? 1.0 : 12.0;
    const auto length = match.captured(1).toDouble(&valid) * points * unitsPerPoint;
    return valid && std::isfinite(length) ? length : fallback;
}

qreal twips(const QDomElement &element, QStringView name, qreal fallback)
{
    return measurement(attr(element, name), 20, fallback);
}

qreal halfPoints(const QDomElement &element, QStringView name, qreal fallback)
{
    return measurement(attr(element, name), 2, fallback);
}

qreal tablePercentage(const QDomElement &element, QStringView name)
{
    const auto value = attr(element, name).trimmed();
    if (!value.endsWith(u'%'))
        return integer(element, name, 0) / 50.0;
    bool valid = false;
    const auto percent = QStringView(value).chopped(1).toDouble(&valid);
    return valid && std::isfinite(percent) ? percent : 0;
}

bool enabled(const QDomElement &element)
{
    const QString value = attr(element, u"val");
    return !element.isNull() && value != u"0" && value != u"false" && value != u"off";
}

QColor wordColor(const QString &value)
{
    return value.size() == 6 ? QColor(u"#"_s + value) : QColor();
}

QDomElement createWord(QDomDocument &xml, QStringView name)
{
    const auto root = xml.documentElement();
    const auto rootName = root.tagName();
    const auto prefix = prefixOf(rootName);
    const auto qualified = prefix.isEmpty() ? u"w:"_s + name : prefix.toString() + u':' + name;
    return xml.createElementNS(elementNamespace(root), qualified);
}

void setAttr(QDomElement &element, QStringView name, const QString &value)
{
    auto existing = wordAttribute(element, name);
    if (!existing.isNull()) {
        existing.setValue(value);
        return;
    }
    const auto nodeName = element.nodeName();
    const auto prefix = prefixOf(nodeName);
    if (element.namespaceURI().isEmpty() && !prefix.isEmpty())
        element.setAttribute(prefix.toString() + u':' + name, value);
    else
        element.setAttributeNS(elementNamespace(element), (prefix.isEmpty() ? u"w"_s : prefix.toString()) + u':' + name, value);
}

bool isTrackChangeElement(const QDomElement &node)
{
    const auto qualified = node.tagName();
    const auto name = localName(qualified);
    return (name == u"ins" || name == u"del" || name == u"moveFrom" || name == u"moveTo"
            || name.endsWith(u"PrChange")) && isWord(node, name);
}

}
