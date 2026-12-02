#include "layout/text/WordFont.h"
#include "editor/qt/DocumentBlock.h"

#include <QFontDatabase>
#include <QtMath>
#include <algorithm>

namespace WordFont {
using namespace Qt::StringLiterals;

bool isSong(const QString &family)
{
    return family == u"宋体" || family == u"新宋体"
        || family.compare(u"SimSun"_s, Qt::CaseInsensitive) == 0
        || family.compare(u"NSimSun"_s, Qt::CaseInsensitive) == 0;
}

bool hasEastAsianGlyph(QStringView text)
{
    return std::ranges::any_of(text, [](QChar character) {
        const auto script = character.script();
        return script == QChar::Script_Han || script == QChar::Script_Hiragana
            || script == QChar::Script_Katakana || script == QChar::Script_Hangul;
    });
}

QTextCharFormat displayFormat(QTextCharFormat format, bool eastAsian)
{
    const auto original = format.fontFamilies().toStringList();
    auto families = original;
    const auto east = format.stringProperty(DocumentBlock::EastAsianFont);
    if (eastAsian && !east.isEmpty()) {
        families.removeAll(east);
        families.prepend(east);
    }
    if (std::ranges::any_of(families, isSong)) {
        static const QStringList installed = QFontDatabase::families();
        for (auto &family : families) {
            if (!isSong(family) || installed.contains(family, Qt::CaseInsensitive))
                continue;
            const auto canonical = family == u"新宋体" ? u"NSimSun"_s : u"SimSun"_s;
            if (installed.contains(canonical, Qt::CaseInsensitive))
                family = canonical;
            else if (installed.contains(u"Songti SC"_s))
                family = u"Songti SC"_s;
        }
        families.removeDuplicates();
    }
    if (families != original)
        format.setFontFamilies(families);
#ifdef Q_OS_MACOS
    // Core Text applies synthetic stretch to both the advances and the font transform.
    const int stretch = format.intProperty(QTextFormat::FontStretch);
    if (stretch > 0 && stretch != 100)
        format.setFontStretch(qCeil(qSqrt(stretch / 100.0) * 100));
#endif
    return format;
}

qreal songLineHeight(const QTextCharFormat &format, QStringView text, const QFont &defaultFont, qreal dpi)
{
    if (!isSong(format.fontFamilies().toStringList().value(0))
        && !(isSong(format.stringProperty(DocumentBlock::EastAsianFont)) && hasEastAsianGlyph(text)))
        return 0;
    const qreal points = format.fontPointSize() > 0 ? format.fontPointSize() : defaultFont.pointSizeF();
    const int pixels = format.intProperty(QTextFormat::FontPixelSize);
    const qreal em = pixels > 0 ? pixels : points * dpi / 72.0;
    // Preserve the Word line advance when the available Song face has different metrics.
    return qMax(0.0, em) * 83.0 / 64.0;
}

}
