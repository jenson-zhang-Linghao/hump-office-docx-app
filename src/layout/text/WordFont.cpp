#include "layout/text/WordFont.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/DocumentAdapter.h"
#include "model/document/Document.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QHash>
#include <QPaintDevice>
#include <QSet>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <optional>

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

bool needsEastAsianFallbackMetrics(const QTextCharFormat &format)
{
    const auto requested = format.stringProperty(DocumentBlock::EastAsianFont);
    if (requested.isEmpty() || format.hasProperty(QTextFormat::FontStretch))
        return false;
    static const auto installed = [] {
        QSet<QString> result;
        for (const auto &family : QFontDatabase::families())
            result.insert(family.toCaseFolded());
        return result;
    }();
    return !installed.contains(requested.toCaseFolded());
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

void applyParagraphSpacing(QTextBlockFormat &format, const QTextCharFormat &text,
                          const QFont &defaultFont, const QPaintDevice *device, qreal pitch)
{
    const int before = format.intProperty(DocumentBlock::BeforeSpacingLines);
    const int after = format.intProperty(DocumentBlock::AfterSpacingLines);
    const bool beforeAuto = format.boolProperty(DocumentBlock::BeforeAutoSpacing);
    const bool afterAuto = format.boolProperty(DocumentBlock::AfterAutoSpacing);
    if (format.boolProperty(DocumentBlock::FixedAutoSpacing)) {
        if (beforeAuto)
            format.setTopMargin(5 * (96.0 / 72));
        if (afterAuto)
            format.setBottomMargin(10 * (96.0 / 72));
    }
    if ((!before || beforeAuto) && (!after || afterAuto))
        return;
    const auto font = text.font().resolve(defaultFont);
    const qreal leading = pitch > 0 ? pitch : QFontMetricsF(font, device).lineSpacing();
    if (before && !beforeAuto)
        format.setTopMargin(leading * before / 100);
    if (after && !afterAuto)
        format.setBottomMargin(leading * after / 100);
}

qreal emSize(const QTextCharFormat &format, const QFont &defaultFont, qreal dpi)
{
    const auto font = format.font().resolve(defaultFont);
    return font.pixelSize() > 0 ? font.pixelSize() : font.pointSizeF() * dpi / 72.0;
}

Spacing spacingControl(const QTextDocument &document)
{
    const auto format = document.rootFrame()->frameFormat();
    return {CharacterSpacingControl(format.intProperty(DocumentAdapter::CharacterSpacingControl)),
            format.boolProperty(DocumentAdapter::LegacyPunctuationMetrics)};
}

namespace {

constexpr QStringView punctuation = u"、。，．：；？！“”‘’（）［］｛｝〈〉《》「」『』【】〔〕〖〗〘〙〚〛";

bool isJapaneseKana(QChar ch)
{
    return ch.script() == QChar::Script_Hiragana || ch.script() == QChar::Script_Katakana;
}

QTextCharFormat fallbackHanMetrics(const QTextCharFormat &format, const QFont &defaultFont,
                                    const QPaintDevice *device)
{
    auto font = format.font().resolve(defaultFont);
    const qreal dpi = device ? device->logicalDpiY() : 96;
    const qreal em = emSize(format, defaultFont, dpi);
    const qreal savedSpacing = font.letterSpacing();
    const bool absolute = font.letterSpacingType() == QFont::AbsoluteSpacing;
    if (!absolute && savedSpacing > 0 && savedSpacing != 100)
        return format;
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    const qreal advance = QFontMetricsF(font, device).horizontalAdvance(QStringLiteral("田"));
    const qreal adjustment = em - advance;
    // Only correct the small advance difference of a full-width fallback glyph.
    if (qAbs(adjustment) < 0.01 || qAbs(adjustment) > em / 8)
        return format;
    auto adjusted = format;
    adjusted.setFontLetterSpacingType(QFont::AbsoluteSpacing);
    adjusted.setFontLetterSpacing((absolute ? savedSpacing : 0) + adjustment);
    return adjusted;
}

QTextCharFormat fallbackQuoteMetrics(const QTextCharFormat &format, QChar quote, const QFont &defaultFont,
                                      const QPaintDevice *device)
{
    auto font = format.font().resolve(defaultFont);
    const qreal em = emSize(format, defaultFont, device ? device->logicalDpiY() : 96);
    const bool absolute = font.letterSpacingType() == QFont::AbsoluteSpacing;
    const qreal spacing = font.letterSpacing();
    if (!absolute && spacing > 0 && spacing != 100)
        return format;
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    const qreal advance = QFontMetricsF(font, device).horizontalAdvance(QString(quote));
    if (advance <= 0 || advance >= em * .75)
        return format;
    auto adjusted = format;
    adjusted.setFontLetterSpacingType(QFont::AbsoluteSpacing);
    adjusted.setFontLetterSpacing((absolute ? spacing : 0) + em - advance);
    return adjusted;
}

void insertDocxText(QTextCursor &cursor, const QString &text, const QTextCharFormat &format,
                    CharacterSpacingControl mode, const QPaintDevice *device)
{
    const bool adjustHan = needsEastAsianFallbackMetrics(format);
    if (mode == CharacterSpacingControl::None && !adjustHan) {
        cursor.insertText(text, format);
        return;
    }
    enum class Group { Other, Punctuation, Kana, Han, Quote };
    const bool adjustQuotes = adjustHan && format.stringProperty(DocumentBlock::FontHint) == u"eastAsia";
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
    const bool compressKana = mode == CharacterSpacingControl::PunctuationAndKana;
#endif
    const auto groupOf = [&](char32_t codePoint) {
        if (adjustHan && QChar::script(codePoint) == QChar::Script_Han)
            return Group::Han;
        const QChar ch = codePoint <= 0xffff ? QChar(ushort(codePoint)) : QChar{};
        if (adjustQuotes && QStringView(u"“”‘’").contains(ch))
            return Group::Quote;
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
        if (mode != CharacterSpacingControl::None && punctuation.contains(ch))
            return Group::Punctuation;
        if (compressKana && isJapaneseKana(ch))
            return Group::Kana;
#endif
        return Group::Other;
    };
    const auto codePointAt = [&](qsizetype at) -> char32_t {
        const auto ch = text.at(at);
        if (ch.isHighSurrogate() && at + 1 < text.size() && text.at(at + 1).isLowSurrogate())
            return QChar::surrogateToUcs4(ch, text.at(at + 1));
        return ch.unicode();
    };
    const auto defaultFont = cursor.document()->defaultFont();
    std::optional<QTextCharFormat> fullWidthHan;
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
    const auto withFeature = [&](QFont::Tag tag) {
        auto updated = format;
        auto features = updated.fontFeatures();
        features.insert(tag, 1);
        updated.setFontFeatures(features);
        return updated;
    };
    const auto compactPunctuation = withFeature(QFont::Tag("chws"));
    const auto compactKana = compressKana ? withFeature(QFont::Tag("palt")) : format;
#endif
    qsizetype start = 0;
    for (qsizetype i = 0; i < text.size();) {
        const auto first = codePointAt(i);
        const auto group = groupOf(first);
        auto end = i + (first > 0xffff ? 2 : 1);
        while (end < text.size()) {
            const auto next = codePointAt(end);
            if ((group == Group::Quote || groupOf(next) != group) && (group == Group::Other || !QChar::isMark(next)))
                break;
            end += next > 0xffff ? 2 : 1;
        }

        const QTextCharFormat *adjusted = nullptr;
        QTextCharFormat quote;
        if (group == Group::Quote) {
            quote = fallbackQuoteMetrics(format, text.at(i), defaultFont, device);
            if (quote != format)
                adjusted = &quote;
        }
        if (group == Group::Han) {
            if (!fullWidthHan)
                fullWidthHan = fallbackHanMetrics(format, defaultFont, device);
            if (*fullWidthHan != format)
                adjusted = &*fullWidthHan;
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
        if (group == Group::Punctuation && end - i > 1) {
            adjusted = &compactPunctuation;
        } else if (group == Group::Kana) {
            const auto kana = text.mid(i, end - i);
            const auto natural = QFontMetricsF(format.font().resolve(defaultFont), device).horizontalAdvance(kana);
            const auto proportional = QFontMetricsF(compactKana.font().resolve(defaultFont), device).horizontalAdvance(kana);
            if (proportional < natural)
                adjusted = &compactKana;
        }
#endif
        if (adjusted) {
            if (i > start)
                cursor.insertText(text.mid(start, i - start), format);
            cursor.insertText(text.mid(i, end - i), *adjusted);
            start = end;
        }
        i = end;
    }
    if (start < text.size())
        cursor.insertText(text.mid(start), format);
}

void insertLegacyText(QTextCursor &cursor, const QString &text, const QTextCharFormat &format,
                      bool compressKana, const QPaintDevice *device)
{
    const auto isKana = [compressKana](QChar ch) { return compressKana && isJapaneseKana(ch); };
    const auto eligible = [&](QChar ch) { return punctuation.contains(ch) || isKana(ch); };
    const auto first = std::ranges::find_if(text, eligible);
    if (first == text.cend()) {
        cursor.insertText(text, format);
        return;
    }
    const auto defaultFont = cursor.document()->defaultFont();
    const auto font = format.font().resolve(defaultFont);
    const qreal em = emSize(format, defaultFont, device ? device->logicalDpiY() : 96);
    const QFontMetricsF metrics(font, device);
    QHash<QChar, QTextCharFormat> formats;
    qsizetype start = 0;
    for (qsizetype i = first - text.cbegin(); i < text.size(); ++i) {
        const auto ch = text.at(i);
        if (!eligible(ch))
            continue;
        auto cached = formats.constFind(ch);
        if (cached == formats.cend()) {
            const QString glyph(ch);
            const qreal advance = metrics.horizontalAdvance(glyph);
            auto compressed = format;
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
            // Use the font's compact positioning or glyph before trimming advance.
            const bool kana = isKana(ch);
            for (const auto feature : {kana ? QFont::Tag("palt") : QFont::Tag("halt"), QFont::Tag("hwid")}) {
                auto alternate = font;
                alternate.setFeature(feature, 1);
                const qreal alternateAdvance = QFontMetricsF(alternate, device).horizontalAdvance(glyph);
                if (alternateAdvance < advance - 0.1 && alternateAdvance >= em / 4) {
                    auto features = format.fontFeatures();
                    features.insert(feature, 1);
                    compressed.setFontFeatures(features);
                    break;
                }
            }
#endif
            if (compressed == format) {
                // Leave room for the mark itself when the font lacks a narrower advance.
                const qreal inkRight = metrics.tightBoundingRect(glyph).right();
                const qreal target = qMax(em / 2, inkRight + em / 16);
                const qreal adjustment = qMin(em / 2, advance - target);
                if (adjustment > 0.1) {
                    const qreal extra = font.letterSpacingType() == QFont::AbsoluteSpacing ? font.letterSpacing()
                        : font.letterSpacing() > 0 ? advance * (1 - 100 / font.letterSpacing()) : 0;
                    compressed.setFontLetterSpacingType(QFont::AbsoluteSpacing);
                    compressed.setFontLetterSpacing(extra - adjustment);
                }
            }
            cached = formats.insert(ch, compressed);
        }
        if (cached.value() == format)
            continue;
        if (i > start)
            cursor.insertText(text.mid(start, i - start), format);
        cursor.insertText(QString(ch), cached.value());
        start = i + 1;
    }
    if (start < text.size())
        cursor.insertText(text.mid(start), format);
}

}

void insertText(QTextCursor &cursor, const QString &text, const QTextCharFormat &format,
                Spacing spacing, const QPaintDevice *device)
{
    if (!spacing.legacyMetrics) {
        insertDocxText(cursor, text, format, spacing.mode, device);
    } else if (spacing.mode != CharacterSpacingControl::None) {
        insertLegacyText(cursor, text, format, spacing.mode == CharacterSpacingControl::PunctuationAndKana, device);
    } else {
        cursor.insertText(text, format);
    }
}

void fitJustifiedPunctuation(const QTextCursor &end, qreal width, const QPaintDevice &device)
{
    const auto block = end.block();
    const auto text = block.text();
    constexpr QStringView stops = u"，。、．：；！？）］｝〉》」』】〕〗〙〛";
    if (text.size() < 2 || text.contains(u'\t') || text.contains(QChar::LineSeparator)
        || !hasEastAsianGlyph(text)
        || std::ranges::none_of(text, [stops](QChar ch) { return stops.contains(ch); }))
        return;

    struct Stop
    {
        int position;
        qreal capacity;
        qreal spacing;
    };
    QList<Stop> stopsInBlock;
    QList<QTextLayout::FormatRange> formats;
    const auto &document = *end.document();
    const auto defaultFont = document.defaultFont();
    qreal lineLimit = 0;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        const auto format = fragment.charFormat();
        const int start = fragment.position() - block.position();
        formats.append({start, fragment.length(), format});
        if (format.hasProperty(QTextFormat::FontStretch))
            continue;
        auto font = format.font().resolve(defaultFont);
        const bool absolute = font.letterSpacingType() == QFont::AbsoluteSpacing;
        const qreal spacing = font.letterSpacing();
        if (!absolute && spacing > 0 && spacing != 100)
            continue;
        const qreal em = emSize(format, defaultFont, device.logicalDpiY());
        font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
        const QFontMetricsF metrics(font, &device);
        for (int i = start; i < start + fragment.length(); ++i) {
            const auto mark = text.at(i);
            if (!stops.contains(mark))
                continue;
            const QString glyph(mark);
            const qreal advance = metrics.horizontalAdvance(glyph);
            const qreal inkRight = metrics.tightBoundingRect(glyph).right();
            const qreal capacity = advance - qMax(em * .75, inkRight + em / 16);
            if (capacity > 0) {
                stopsInBlock.append({i, capacity, absolute ? spacing : 0});
                lineLimit = qMax(lineLimit, em / 2);
            }
        }
    }
    if (stopsInBlock.isEmpty())
        return;

    auto option = document.defaultTextOption();
    if (option.wrapMode() == QTextOption::NoWrap || option.wrapMode() == QTextOption::ManualWrap)
        return;
    option.setAlignment(Qt::AlignLeft);
    option.setUseDesignMetrics(document.useDesignMetrics());
    QTextLayout probe(text, defaultFont, &device);
    probe.setTextOption(option);
    probe.setFormats(formats);
    QTextCursor edit(end);
    qsizetype next = 0;
    probe.beginLayout();
    while (true) {
        auto line = probe.createLine();
        if (!line.isValid())
            break;
        // Try the next legal line break with a small allowance from punctuation whitespace.
        line.setLineWidth(width + lineLimit);
        const qreal overflow = line.naturalTextWidth() - width;
        if (overflow <= 0)
            continue;
        const int start = line.textStart();
        const int finish = start + line.textLength();
        while (next < stopsInBlock.size() && stopsInBlock.at(next).position < start)
            ++next;
        qreal available = 0;
        auto last = next;
        while (last < stopsInBlock.size() && stopsInBlock.at(last).position < finish)
            available += stopsInBlock.at(last++).capacity;
        const qreal needed = overflow + 1.0 / 64;
        if (needed > qMin(lineLimit, available)) {
            line.setLineWidth(width);
            continue;
        }
        for (; next < last; ++next) {
            const auto &mark = stopsInBlock.at(next);
            const qreal reduction = qCeil(64 * needed * mark.capacity / available) / 64.0;
            QTextCharFormat spacing;
            spacing.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            spacing.setFontLetterSpacing(mark.spacing - reduction);
            edit.setPosition(block.position() + mark.position);
            edit.setPosition(edit.position() + 1, QTextCursor::KeepAnchor);
            edit.mergeCharFormat(spacing);
        }
    }
    probe.endLayout();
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
