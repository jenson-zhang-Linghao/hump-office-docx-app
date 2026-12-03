#pragma once

#include <QColor>
#include <QDomDocument>

namespace Docx {

inline constexpr auto StrictWordNs = u"http://purl.oclc.org/ooxml/wordprocessingml/main";
inline constexpr qreal Twip = 96.0 / 1440.0;

bool readXml(QDomDocument &xml, const QByteArray &bytes);
QStringView localName(QStringView qualified);
QStringView prefixOf(QStringView qualified);
QString resolveNamespace(const QDomElement &element, QStringView prefix);
QString elementNamespace(const QDomElement &element);
bool isWord(const QDomElement &element, QStringView name);
bool isAlternateContent(const QDomElement &element);
QDomElement alternateBranch(const QDomElement &element);
QList<QDomElement> compatibleChildren(const QDomElement &parent);
QDomElement child(const QDomElement &parent, QStringView name);
QDomAttr wordAttribute(const QDomElement &element, QStringView name);
QString attr(const QDomElement &element, QStringView name);
int integer(const QDomElement &element, QStringView name, int fallback);
qreal twips(const QDomElement &element, QStringView name, qreal fallback = 0);
qreal halfPoints(const QDomElement &element, QStringView name, qreal fallback = 0);
qreal tablePercentage(const QDomElement &element, QStringView name);
bool enabled(const QDomElement &element);
QColor wordColor(const QString &value);
QDomElement createWord(QDomDocument &xml, QStringView name);
void setAttr(QDomElement &element, QStringView name, const QString &value);

bool isTrackChangeElement(const QDomElement &node);

template<typename Visitor>
void visitElements(const QDomElement &root, Visitor visit)
{
    for (auto node = root.firstChildElement(); !node.isNull();) {
        visit(node);
        if (!node.firstChildElement().isNull()) {
            node = node.firstChildElement();
        } else {
            while (node != root && node.nextSiblingElement().isNull())
                node = node.parentNode().toElement();
            node = node == root ? QDomElement{} : node.nextSiblingElement();
        }
    }
}

}
