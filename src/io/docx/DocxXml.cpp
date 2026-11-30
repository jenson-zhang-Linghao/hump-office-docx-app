#include "io/docx/DocxXml.h"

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
