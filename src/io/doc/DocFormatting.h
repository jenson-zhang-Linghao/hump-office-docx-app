#pragma once

#include "io/doc/BinaryWord.h"
#include <QDomDocument>
#include <QStringList>
#include <array>

namespace LegacyDoc {

QString indexedColor(int index);
QString colorRef(Bytes bytes, qsizetype offset = 0);
QString styleId(int index);
void writeParagraphProperties(QDomElement target, const Properties &properties, int outline = -1);

class DocFormatting
{
public:
    explicit DocFormatting(const BinaryWord &binary);
    QByteArray stylesXml() const;
    QByteArray numberingXml(const BinaryWord &binary);
    bool hasParagraphStyle(int index) const;
    bool hasNumbering(int id, int level) const;
    bool listsIncomplete() const { return m_listsIncomplete; }
    void writeRunProperties(QDomElement target, const Properties &properties, int paragraphStyle = -1) const;

private:
    struct Style {
        int kind = 0, builtin = 0, base = -1;
        QString name;
        Properties paragraph, character;
    };
    bool effectiveToggle(quint16 code, int paragraphStyle, int characterStyle) const;
    QStringList m_fonts;
    QList<Style> m_styles;
    std::array<int, 3> m_defaultFonts{-1, -1, -1};
    QHash<int, int> m_numberingLevels;
    bool m_listsIncomplete = false;
};

}
