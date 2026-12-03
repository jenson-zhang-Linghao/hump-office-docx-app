#include "io/docx/DocxParagraph.h"
#include "io/docx/reference/DocxReferences.h"
#include "model/review/Revision.h"
#include "io/docx/DocxXml.h"
#include "editor/qt/DocumentBlock.h"
#include "model/inline/InlineTypography.h"

#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <tuple>

namespace Docx {
using namespace Qt::StringLiterals;

static constexpr std::pair<QStringView, QRgb> HighlightColors[] = {
    {u"yellow", 0xffff00}, {u"green", 0x00ff00}, {u"cyan", 0x00ffff},
    {u"magenta", 0xff00ff}, {u"blue", 0x0000ff}, {u"red", 0xff0000},
    {u"darkBlue", 0x000080}, {u"darkCyan", 0x008080}, {u"darkGreen", 0x008000},
    {u"darkMagenta", 0x800080}, {u"darkRed", 0x800000}, {u"darkYellow", 0x808000},
    {u"darkGray", 0x808080}, {u"lightGray", 0xc0c0c0}, {u"black", 0x000000}, {u"white", 0xffffff},
};

static QBrush shading(const QDomElement &properties)
{
    const auto fill = wordColor(attr(child(properties, u"shd"), u"fill"));
    return fill.isValid() ? QBrush(fill) : QBrush{};
}

ThemeFonts::ThemeFonts(const QDomDocument &theme, const QDomElement &settings)
{
    const auto drawing = [](const QDomElement &element, QStringView name) {
        return localName(element.tagName()) == name
            && (elementNamespace(element) == u"http://schemas.openxmlformats.org/drawingml/2006/main"
                || elementNamespace(element) == u"http://purl.oclc.org/ooxml/drawingml/main");
    };
    const auto drawingChild = [&](const QDomElement &parent, QStringView name) {
        for (auto node = parent.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
            if (drawing(node, name))
                return node;
        }
        return QDomElement{};
    };
    const auto scheme = drawingChild(drawingChild(theme.documentElement(), u"themeElements"), u"fontScheme");
    for (auto [fonts, name] : {std::pair{&major, u"majorFont"}, std::pair{&minor, u"minorFont"}}) {
        const auto family = drawingChild(scheme, name);
        const auto typeface = [&](QStringView slot) {
            return drawingChild(family, slot).attribute(u"typeface"_s);
        };
        fonts->latin = typeface(u"latin");
        fonts->eastAsian = typeface(u"ea");
        fonts->complex = typeface(u"cs");
        for (auto node = family.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
            if (drawing(node, u"font"))
                fonts->scripts.insert(node.attribute(u"script"_s), node.attribute(u"typeface"_s));
        }
    }
    const auto languages = child(settings, u"themeFontLang");
    eastAsianLanguage = attr(languages, u"eastAsia");
    complexLanguage = attr(languages, u"bidi");
}

QString ThemeFonts::resolve(const QString &name, const QString &language) const
{
    const auto *fonts = name.startsWith(u"major") ? &major : name.startsWith(u"minor") ? &minor : nullptr;
    if (!fonts)
        return {};
    const auto slot = QStringView(name).sliced(5);
    if (slot == u"Ascii" || slot == u"HAnsi")
        return fonts->latin;
    if (slot != u"EastAsia" && slot != u"Bidi")
        return {};
    const auto &defined = slot == u"EastAsia" ? fonts->eastAsian : fonts->complex;
    if (!defined.isEmpty())
        return defined;
    const auto &inherited = slot == u"EastAsia" ? eastAsianLanguage : complexLanguage;
    const auto locale = language.isEmpty() ? inherited : language;
    if (!locale.isEmpty()) {
        const auto script = QLocale::scriptToCode(QLocale(locale).script());
        if (const auto family = fonts->scripts.value(script); !family.isEmpty())
            return family;
    }
    return {};
}

static void readRunProperties(const QDomElement &properties, QTextCharFormat &format, const ThemeFonts &theme)
{
    const auto bold = child(properties, u"b");
    const auto italic = child(properties, u"i");
    const auto underline = child(properties, u"u");
    const auto strike = child(properties, u"strike");
    if (!bold.isNull())
        format.setFontWeight(enabled(bold) ? QFont::Bold : QFont::Normal);
    if (!italic.isNull())
        format.setFontItalic(enabled(italic));
    if (!underline.isNull())
        format.setFontUnderline(attr(underline, u"val") != u"none" && enabled(underline));
    if (!strike.isNull())
        format.setFontStrikeOut(enabled(strike));

    const qreal size = halfPoints(child(properties, u"sz"), u"val");
    if (size > 0)
        format.setFontPointSize(qBound(1.0, size, 400.0) / 2.0);
    const int scale = integer(child(properties, u"w"), u"val", 0);
    if (scale > 0)
        format.setFontStretch(qBound(1, scale, 600));
    const auto spacing = child(properties, u"spacing");
    if (!spacing.isNull()) {
        format.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        format.setFontLetterSpacing(qBound(-31680.0, twips(spacing, u"val"), 31680.0) * Twip);
    }
    const auto fonts = child(properties, u"rFonts");
    const auto hint = attr(fonts, u"hint");
    if (!hint.isEmpty())
        format.setProperty(DocumentBlock::FontHint, hint);
    const auto language = child(properties, u"lang");
    const auto font = [&](QStringView key, QStringView themeKey, QStringView script) {
        const auto themed = theme.resolve(attr(fonts, themeKey), attr(language, script));
        return themed.isEmpty() ? attr(fonts, key) : themed;
    };
    const auto eastAsianFont = font(u"eastAsia", u"eastAsiaTheme", u"eastAsia");
    if (!eastAsianFont.isEmpty())
        format.setProperty(DocumentBlock::EastAsianFont, eastAsianFont);
    const auto ascii = font(u"ascii", u"asciiTheme", u"val");
    const auto hAnsi = font(u"hAnsi", u"hAnsiTheme", u"val");
    const auto latinFont = ascii.isEmpty() ? hAnsi : ascii;
    auto complexFont = font(u"cs", u"cstheme", u"bidi");
    if (complexFont.isEmpty())
        complexFont = theme.resolve(attr(fonts, u"csTheme"), attr(language, u"bidi"));
    if (!latinFont.isEmpty())
        format.setProperty(DocumentBlock::LatinFont, latinFont);
    QStringList families;
    for (const auto &family : {ascii, hAnsi, eastAsianFont, complexFont}) {
        if (!family.isEmpty() && !families.contains(family))
            families.append(family);
    }
    if (!families.isEmpty()) {
        const auto inheritedLatin = format.stringProperty(DocumentBlock::LatinFont);
        if (!inheritedLatin.isEmpty()) {
            families.removeAll(inheritedLatin);
            families.prepend(inheritedLatin);
        }
        format.setFontFamilies(families);
    }
    const auto ink = attr(child(properties, u"color"), u"val");
    const auto color = wordColor(ink);
    if (color.isValid())
        format.setForeground(color);
    else if (ink == u"auto")
        format.setForeground(QBrush{});
    const auto highlight = child(properties, u"highlight");
    if (!highlight.isNull()) {
        QColor color;
        for (const auto &[name, rgb] : HighlightColors)
            if (attr(highlight, u"val") == name)
                color = QColor::fromRgb(rgb);
        format.setProperty(DocumentBlock::Highlight, color);
    }
    if (!child(properties, u"shd").isNull())
        format.setBackground(shading(properties));
    const auto smallCaps = child(properties, u"smallCaps");
    if (!smallCaps.isNull())
        format.setFontCapitalization(enabled(smallCaps) ? QFont::SmallCaps : QFont::MixedCase);
    const auto asian = child(properties, u"eastAsianLayout");
    const auto fit = child(properties, u"fitText");
    const qreal fitWidth = twips(fit, u"val");
    if (fitWidth > 0) {
        format.setProperty(InlineTypography::Kind, int(InlineLayout::FitWidth));
        format.setProperty(InlineTypography::Option, QString::number(fitWidth * Twip));
    } else if (!asian.isNull()) {
        const auto brackets = attr(asian, u"combineBrackets");
        const auto active = [&](QStringView name) {
            const auto value = attr(asian, name);
            return value == u"1" || value == u"true" || value == u"on";
        };
        const bool vertical = active(u"vert");
        const bool combine = active(u"combine");
        const auto kind = vertical ? InlineLayout::Horizontal : combine
            ? (brackets.isEmpty() ? InlineLayout::Combine : InlineLayout::TwoLines) : InlineLayout::None;
        format.setProperty(InlineTypography::Kind, int(kind));
        format.setProperty(InlineTypography::Option, vertical
            ? (active(u"vertCompress") ? u"1"_s : u"0"_s) : brackets);
    }
    const auto vertical = attr(child(properties, u"vertAlign"), u"val");
    if (vertical == u"superscript")
        format.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
    else if (vertical == u"subscript")
        format.setVerticalAlignment(QTextCharFormat::AlignSubScript);
    else if (vertical == u"baseline")
        format.setVerticalAlignment(QTextCharFormat::AlignNormal);
}

static void readBlockProperties(const QDomElement &properties, QTextBlockFormat &format, QChar decimal)
{
    for (const auto &[name, key] : {std::pair{u"contextualSpacing", DocumentBlock::ContextualSpacing},
                                    {u"autoSpaceDE", DocumentBlock::AutoSpaceLetters},
                                    {u"autoSpaceDN", DocumentBlock::AutoSpaceNumbers}}) {
        const auto flag = child(properties, name);
        if (!flag.isNull())
            format.setProperty(key, enabled(flag));
    }
    const auto alignment = attr(child(properties, u"jc"), u"val");
    if (alignment == u"center")
        format.setAlignment(Qt::AlignHCenter);
    else if (alignment == u"right" || alignment == u"end")
        format.setAlignment(Qt::AlignRight);
    else if (alignment == u"both" || alignment == u"distribute")
        format.setAlignment(Qt::AlignJustify);
    else if (!alignment.isEmpty())
        format.setAlignment(Qt::AlignLeft);

    const auto spacing = child(properties, u"spacing");
    if (!attr(spacing, u"before").isEmpty())
        format.setTopMargin(qBound(0.0, twips(spacing, u"before"), 14400.0) * Twip);
    if (!attr(spacing, u"after").isEmpty())
        format.setBottomMargin(qBound(0.0, twips(spacing, u"after"), 14400.0) * Twip);
    for (const auto &[name, key] : {std::pair{u"beforeAutospacing", DocumentBlock::BeforeAutoSpacing},
                                    {u"afterAutospacing", DocumentBlock::AfterAutoSpacing}}) {
        const auto value = attr(spacing, name);
        if (!value.isEmpty())
            format.setProperty(key, value == u"1" || value == u"true" || value == u"on");
    }
    for (const auto &[name, key] : {std::pair{u"beforeLines", DocumentBlock::BeforeSpacingLines},
                                    {u"afterLines", DocumentBlock::AfterSpacingLines}}) {
        if (!wordAttribute(spacing, name).isNull())
            format.setProperty(key, qBound(0, integer(spacing, name, 0), 10000));
    }
    const auto rule = attr(spacing, u"lineRule");
    const qreal line = qBound(0.0, rule == u"exact" || rule == u"atLeast"
        ? twips(spacing, u"line") : qreal(integer(spacing, u"line", 0)), 14400.0);
    if (line > 0) {
        if (rule == u"exact")
            format.setLineHeight(line * Twip, QTextBlockFormat::FixedHeight);
        else if (rule == u"atLeast")
            format.setLineHeight(line * Twip, QTextBlockFormat::MinimumHeight);
        else
            format.setLineHeight(line * 100.0 / 240.0, QTextBlockFormat::ProportionalHeight);
    }
    const auto indent = child(properties, u"ind");
    if (!indent.isNull()) {
        if (!attr(indent, u"start").isEmpty() || !attr(indent, u"left").isEmpty())
            format.setLeftMargin(qBound(-7200.0, twips(indent, u"start", twips(indent, u"left")), 14400.0) * Twip);
        if (!attr(indent, u"end").isEmpty() || !attr(indent, u"right").isEmpty())
            format.setRightMargin(qBound(-7200.0, twips(indent, u"end", twips(indent, u"right")), 14400.0) * Twip);
        if (!attr(indent, u"hangingChars").isEmpty()) {
            format.setProperty(DocumentBlock::FirstLineChars, -qBound(0, integer(indent, u"hangingChars", 0), 10000));
            format.setTextIndent(0);
        } else if (!attr(indent, u"firstLineChars").isEmpty() && attr(indent, u"hanging").isEmpty()) {
            format.setProperty(DocumentBlock::FirstLineChars, qBound(0, integer(indent, u"firstLineChars", 0), 10000));
            format.setTextIndent(0);
        } else if (!attr(indent, u"firstLine").isEmpty() || !attr(indent, u"hanging").isEmpty()) {
            const qreal inset = attr(indent, u"hanging").isEmpty()
                ? twips(indent, u"firstLine") : -qBound(0.0, twips(indent, u"hanging"), 14400.0);
            format.clearProperty(DocumentBlock::FirstLineChars);
            format.setTextIndent(qBound(-14400.0, inset, 14400.0) * Twip);
        }
    }
    const auto tabs = child(properties, u"tabs");
    if (!tabs.isNull()) {
        auto positions = format.tabPositions();
        for (auto tab = tabs.firstChildElement(); !tab.isNull(); tab = tab.nextSiblingElement()) {
            if (!isWord(tab, u"tab"))
                continue;
            const qreal offset = twips(tab, u"pos") * Twip;
            const auto align = attr(tab, u"val");
            if (align == u"bar")
                continue;
            positions.removeIf([offset](const auto &position) { return position.position == offset; });
            if (align == u"clear")
                continue;
            const auto type = align == u"center" ? QTextOption::CenterTab : align == u"right" ? QTextOption::RightTab
                : align == u"decimal" ? QTextOption::DelimiterTab : QTextOption::LeftTab;
            positions.append(QTextOption::Tab(offset, type, decimal));
        }
        std::sort(positions.begin(), positions.end(),
                  [](const auto &left, const auto &right) { return left.position < right.position; });
        format.setTabPositions(positions);
        for (auto tab = tabs.firstChildElement(); !tab.isNull(); tab = tab.nextSiblingElement()) {
            if (attr(tab, u"leader") == u"dot")
                format.setProperty(Reference::TabLeader, true);
        }
    }
    if (!child(properties, u"shd").isNull())
        format.setBackground(shading(properties));
    const auto outline = child(properties, u"outlineLvl");
    if (!outline.isNull()) {
        const int level = integer(outline, u"val", 9);
        format.setHeadingLevel(level >= 0 && level < 9 ? level + 1 : 0);
    }
    const auto keepLines = child(properties, u"keepLines");
    if (!keepLines.isNull())
        format.setProperty(DocumentBlock::KeepLines, enabled(keepLines));
    const auto pageBreak = child(properties, u"pageBreakBefore");
    if (!pageBreak.isNull())
        format.setPageBreakPolicy(enabled(pageBreak) ? QTextFormat::PageBreak_AlwaysBefore
                                                    : QTextFormat::PageBreak_Auto);
}

static void readNumberingReference(const QDomElement &properties, std::optional<NumberingReference> &numbering)
{
    const auto entry = child(properties, u"numPr");
    if (entry.isNull())
        return;
    const int id = integer(child(entry, u"numId"), u"val", numbering ? numbering->id : -1);
    if (id >= 0)
        numbering = NumberingReference{id, integer(child(entry, u"ilvl"), u"val", numbering ? numbering->level : 0)};
}

static NumberingLevel readNumberingLevel(const QDomElement &level, const Styles &styles)
{
    NumberingLevel result;
    result.start = integer(child(level, u"start"), u"val", 1);
    const auto format = attr(child(level, u"numFmt"), u"val");
    if (!format.isEmpty())
        result.format = format;
    result.label = attr(child(level, u"lvlText"), u"val");
    result.alignment = attr(child(level, u"lvlJc"), u"val");
    result.suffix = attr(child(level, u"suff"), u"val");
    result.legal = enabled(child(level, u"isLgl"));
    const auto style = attr(child(level, u"pStyle"), u"val");
    if (style.startsWith(u"Heading", Qt::CaseInsensitive))
        result.heading = qBound(0, style.mid(7).toInt(), 9);
    readBlockProperties(child(level, u"pPr"), result.paragraphFormat, styles.decimal);
    readRunProperties(child(level, u"rPr"), result.runFormat, styles.theme);
    return result;
}

Numbering readNumbering(const QDomDocument &xml, const Styles &styles)
{
    Numbering result;
    const auto root = xml.documentElement();
    if (!isWord(root, u"numbering"))
        return result;
    QHash<int, QHash<int, NumberingLevel>> definitions;
    QHash<int, QString> names;
    for (auto entry = root.firstChildElement(); !entry.isNull(); entry = entry.nextSiblingElement()) {
        if (!isWord(entry, u"abstractNum"))
            continue;
        const int id = integer(entry, u"abstractNumId", -1);
        if (id < 0)
            continue;
        auto &levels = definitions[id];
        const auto name = attr(child(entry, u"name"), u"val");
        if (!name.isEmpty())
            names.insert(id, name);
        for (auto level = entry.firstChildElement(); !level.isNull(); level = level.nextSiblingElement()) {
            if (isWord(level, u"lvl"))
                levels.insert(integer(level, u"ilvl", 0), readNumberingLevel(level, styles));
        }
    }
    for (auto entry = root.firstChildElement(); !entry.isNull(); entry = entry.nextSiblingElement()) {
        if (!isWord(entry, u"num"))
            continue;
        const int id = integer(entry, u"numId", -1);
        const int abstractId = integer(child(entry, u"abstractNumId"), u"val", -1);
        if (id < 0 || !definitions.contains(abstractId))
            continue;
        auto levels = definitions.value(abstractId);
        for (auto change = entry.firstChildElement(); !change.isNull(); change = change.nextSiblingElement()) {
            if (!isWord(change, u"lvlOverride"))
                continue;
            const int index = integer(change, u"ilvl", 0);
            auto &level = levels[index];
            const auto replacement = child(change, u"lvl");
            if (!replacement.isNull())
                level = readNumberingLevel(replacement, styles);
            level.start = integer(child(change, u"startOverride"), u"val", level.start);
        }
        result.lists.insert(id, std::move(levels));
        if (names.contains(abstractId))
            result.names.insert(id, names.value(abstractId));
    }
    return result;
}

Styles::Styles(const QDomDocument &xml, const ThemeFonts &fonts, QChar delimiter, bool fixedAutoSpacing)
    : theme(fonts), decimal(delimiter)
{
    const auto root = xml.documentElement();
    const auto defaults = child(root, u"docDefaults");
    const auto paragraphDefaults = child(child(defaults, u"pPrDefault"), u"pPr");
    readBlockProperties(paragraphDefaults, model.paragraphDefaults, decimal);
    if (fixedAutoSpacing)
        model.paragraphDefaults.setProperty(DocumentBlock::FixedAutoSpacing, true);
    readNumberingReference(paragraphDefaults, model.numberingDefaults);
    readRunProperties(child(child(defaults, u"rPrDefault"), u"rPr"), model.runDefaults, theme);
    for (auto item = root.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (!isWord(item, u"style"))
            continue;
        const auto id = attr(item, u"styleId");
        byId.insert(id, item);
        const auto type = attr(item, u"type");
        const auto kind = type == u"paragraph" ? StyleKind::Paragraph
            : type == u"character" ? StyleKind::Character : type == u"table" ? StyleKind::Table
            : type == u"numbering" ? StyleKind::Numbering : StyleKind::Other;
        const auto defaultAttr = attr(item, u"default");
        const bool isDefault = defaultAttr == u"1" || defaultAttr == u"true";
        model.definitions.insert(id, {kind, attr(child(item, u"name"), u"val"),
                                      attr(child(item, u"basedOn"), u"val"), attr(child(item, u"next"), u"val"), isDefault});
        if (kind == StyleKind::Paragraph && isDefault)
            model.defaultParagraph = id;
    }
}

void Styles::apply(const QString &id, Paragraph *paragraph, QTextCharFormat &text) const
{
    QList<QDomElement> chain;
    QSet<QString> seen;
    for (QString current = id; byId.contains(current) && !seen.contains(current);) {
        const auto style = byId.value(current);
        seen.insert(current);
        chain.prepend(style);
        current = model.definitions.value(current).basedOn;
    }
    for (const auto &style : chain) {
        if (paragraph) {
            const auto properties = child(style, u"pPr");
            readBlockProperties(properties, paragraph->format, decimal);
            readNumberingReference(properties, paragraph->numbering);
        }
        readRunProperties(child(style, u"rPr"), text, theme);
    }
}

static bool simpleRun(const QDomElement &run, bool deleted = false, const QDomElement &leadingPageBreak = {})
{
    for (auto item = run.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (item == leadingPageBreak
            || isWord(item, u"rPr") || isWord(item, deleted ? u"delText" : u"t") || isWord(item, u"tab") || isWord(item, u"cr")
            || isWord(item, u"lastRenderedPageBreak") || isWord(item, u"noBreakHyphen")
            || isWord(item, u"softHyphen"))
            continue;
        if (isWord(item, u"br") && (attr(item, u"type").isEmpty() || attr(item, u"type") == u"textWrapping")
            && attr(item, u"clear").isEmpty())
            continue;
        return false;
    }
    return true;
}

static QDomElement simpleNoteReference(const QDomElement &run)
{
    QDomElement note;
    for (auto token = run.firstChildElement(); !token.isNull(); token = token.nextSiblingElement()) {
        if (isWord(token, u"rPr") || isWord(token, u"lastRenderedPageBreak"))
            continue;
        if (!note.isNull() || (!isWord(token, u"footnoteReference") && !isWord(token, u"endnoteReference"))
            || !attr(token, u"customMarkFollows").isEmpty()
            || integer(token, u"id", -1) < 0)
            return {};
        note = token;
    }
    return note;
}

static bool simpleSmartTag(const QDomElement &tag)
{
    auto item = tag.firstChildElement();
    if (isWord(item, u"smartTagPr"))
        item = item.nextSiblingElement();
    if (item.isNull())
        return false;
    for (; !item.isNull(); item = item.nextSiblingElement()) {
        if (!isWord(item, u"r") || !simpleRun(item))
            return false;
    }
    return true;
}

struct EnclosedField
{
    QString text;
    QString symbol;
    bool enlarged;
};

static std::optional<EnclosedField> enclosedField(QStringView instruction)
{
    static const QRegularExpression expression(
        QStringLiteral(R"eq(^\s*eq\s+\\o(?:\\ac)?\s*\(\s*(?:(?:\\s\\(?:do|up)\s*\d*)\s*\(([○◯〇□▢口△▲◇◈◊])\)|([○◯〇□▢口△▲◇◈◊]))\s*[,;]\s*(.+)\)\s*$)eq"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = expression.match(instruction.toString());
    if (!match.hasMatch())
        return {};
    const bool enlarged = !match.captured(1).isEmpty();
    const auto symbol = match.captured(enlarged ? 1 : 2);
    const auto shape = QStringView(u"□▢口").contains(symbol) ? u"□"_s : QStringView(u"△▲").contains(symbol) ? u"△"_s
        : QStringView(u"◇◈◊").contains(symbol) ? u"◇"_s : u"○"_s;
    auto text = match.captured(3).trimmed();
    static const QRegularExpression escape(QStringLiteral(R"(\\([\\();,]))"));
    text.replace(escape, QStringLiteral("\\1"));
    return EnclosedField{text, shape, enlarged};
}

static bool onlyRunToken(const QDomElement &run, QStringView expected)
{
    int tokens = 0;
    for (auto item = run.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (!isWord(item, u"rPr") && (!isWord(item, expected) || ++tokens > 1))
            return false;
    }
    return tokens == 1;
}

static std::optional<EnclosedField> enclosedField(const QDomElement &first, QDomElement &last, QDomElement &style)
{
    last = first;
    if (isWord(first, u"fldSimple")) {
        for (auto run = first.firstChildElement(); !run.isNull(); run = run.nextSiblingElement()) {
            if (!isWord(run, u"r") || !simpleRun(run))
                return {};
        }
        style = child(first, u"r");
        return enclosedField(QStringView(attr(first, u"instr")));
    }
    if (!isWord(first, u"r") || !onlyRunToken(first, u"fldChar")
        || attr(child(first, u"fldChar"), u"fldCharType") != u"begin")
        return {};
    QString instruction;
    bool separator = false;
    for (auto item = first.nextSiblingElement(); isWord(item, u"r"); item = item.nextSiblingElement()) {
        const auto field = attr(child(item, u"fldChar"), u"fldCharType");
        const auto token = child(item, u"instrText");
        if (field == u"end" && onlyRunToken(item, u"fldChar")) {
            last = item;
            return enclosedField(QStringView(instruction));
        }
        if (field == u"separate" && !separator && onlyRunToken(item, u"fldChar")) {
            separator = true;
        } else if (!separator && !token.isNull() && onlyRunToken(item, u"instrText")) {
            if (style.isNull() || instruction.endsWith(u','))
                style = item;
            instruction += token.text();
        } else if (!separator || !simpleRun(item)) {
            break;
        }
    }
    return {};
}

static QString hyperlinkTarget(const QDomElement &link, const Styles &styles)
{
    const auto anchor = attr(link, u"anchor");
    QString id;
    const auto attributes = link.attributes();
    for (int i = 0; i < attributes.count(); ++i) {
        const auto attribute = attributes.item(i).toAttr();
        const auto name = attribute.nodeName();
        const auto ns = resolveNamespace(link, prefixOf(name));
        if (localName(name) == u"id" && (ns == u"http://schemas.openxmlformats.org/officeDocument/2006/relationships"
            || ns == u"http://purl.oclc.org/ooxml/officeDocument/relationships")) {
            id = attribute.value();
            break;
        }
    }
    if (id.isEmpty())
        return anchor.isEmpty() ? QString{} : u"#"_s + anchor;
    return styles.loadLink ? styles.loadLink(id) : QString{};
}

static RevisionMark readRevision(const QDomElement &node)
{
    const auto kind = isWord(node, u"del") ? RevisionKind::Deletion : RevisionKind::Insertion;
    return {attr(node, u"id"), attr(node, u"author"), attr(node, u"date"), kind};
}

static bool simpleRevision(const QDomElement &node, const Styles &styles, bool allowLink)
{
    if (!isWord(node, u"ins") && !isWord(node, u"del"))
        return false;
    bool validId = false;
    const auto revision = readRevision(node);
    revision.id.toLongLong(&validId);
    if (!validId || node.firstChildElement().isNull())
        return false;
    for (auto item = node.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, u"r") && simpleRun(item, revision.isDeletion()))
            continue;
        if (!allowLink || !isWord(item, u"hyperlink") || hyperlinkTarget(item, styles).isEmpty())
            return false;
        for (auto run = item.firstChildElement(); !run.isNull(); run = run.nextSiblingElement())
            if (!isWord(run, u"r") || !simpleRun(run, revision.isDeletion()))
                return false;
    }
    return true;
}

static QString commentReference(const QDomElement &run)
{
    if (!isWord(run, u"r"))
        return {};
    QString id;
    for (auto token = run.firstChildElement(); !token.isNull(); token = token.nextSiblingElement()) {
        if (isWord(token, u"rPr"))
            continue;
        if (!isWord(token, u"commentReference") || !id.isEmpty())
            return {};
        id = attr(token, u"id");
    }
    return id;
}

static QString bookmarkBoundary(const QDomElement &marker)
{
    return (isWord(marker, u"bookmarkStart") ? u'+' : u'-') + attr(marker, u"id");
}

bool simpleParagraph(const QDomElement &paragraph, const Styles &styles,
                     const QDomElement &leadingPageBreak, const QSet<QString> &crossParagraphBookmarks)
{
    QSet<QString> bookmarks;
    QSet<QString> comments;
    QSet<QString> pendingComments;
    for (auto item = paragraph.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        // Proofing markers have no text or display effect. The original XML
        // retains them when an unchanged paragraph is saved.
        if (isWord(item, u"pPr") || isWord(item, u"proofErr"))
            continue;
        if (isWord(item, u"bookmarkStart")) {
            const auto id = attr(item, u"id");
            if (id.isEmpty() || bookmarks.contains(id))
                return false;
            bookmarks.insert(id);
            continue;
        }
        if (isWord(item, u"bookmarkEnd")) {
            const auto id = attr(item, u"id");
            if (!bookmarks.remove(id) && !crossParagraphBookmarks.contains(id))
                return false;
            continue;
        }
        if (isWord(item, u"commentRangeStart")) {
            const auto id = attr(item, u"id");
            if (id.isEmpty() || comments.contains(id) || pendingComments.contains(id))
                return false;
            comments.insert(id);
            continue;
        }
        if (isWord(item, u"commentRangeEnd")) {
            const auto id = attr(item, u"id");
            if (!comments.remove(id))
                return false;
            pendingComments.insert(id);
            continue;
        }
        if (const auto reference = commentReference(item); !reference.isEmpty()) {
            if (!pendingComments.remove(reference))
                return false;
            continue;
        }
        if (isWord(item, u"r") && (simpleRun(item, false, leadingPageBreak) || !simpleNoteReference(item).isNull()))
            continue;
        if (isWord(item, u"smartTag") && simpleSmartTag(item))
            continue;
        if (simpleRevision(item, styles, true))
            continue;
        if (isWord(item, u"hyperlink") && !hyperlinkTarget(item, styles).isEmpty()) {
            auto part = item.firstChildElement();
            if (part.isNull())
                return false;
            for (; !part.isNull(); part = part.nextSiblingElement()) {
                if ((isWord(part, u"r") && simpleRun(part)) || simpleRevision(part, styles, false))
                    continue;
                if (const auto field = inlineReference(part); field && std::ranges::all_of(field->runs, [](const auto &run) {
                    return isWord(run, u"r") && simpleRun(run);
                })) {
                    part = field->last;
                    continue;
                }
                return false;
            }
            continue;
        }
        if (const auto field = inlineReference(item); field && std::ranges::all_of(field->runs, [](const auto &run) {
                return isWord(run, u"r") && simpleRun(run);
            })) {
            item = field->last;
            continue;
        }
        QDomElement last, style;
        if (enclosedField(item, last, style)) {
            item = last;
            continue;
        }
        const auto picture = isWord(item, u"r") ? readPictureRun(item, styles) : nullptr;
        if (!picture)
            return false;
    }
    return (bookmarks - crossParagraphBookmarks).isEmpty() && comments.isEmpty() && pendingComments.isEmpty();
}

static QString runText(const QDomElement &run, bool deleted = false, const QDomElement &leadingPageBreak = {})
{
    QString result;
    for (auto item = run.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, deleted ? u"delText" : u"t"))
            result += item.text();
        else if (isWord(item, u"tab"))
            result += u'\t';
        else if (isWord(item, u"noBreakHyphen"))
            result += u'\u2011';
        else if (isWord(item, u"softHyphen"))
            result += u'\u00ad';
        else if (item != leadingPageBreak && (isWord(item, u"br") || isWord(item, u"cr")))
            result += QChar::LineSeparator;
    }
    return result;
}

void previewText(const QDomElement &element, QString &text)
{
    if (text.size() >= 100)
        return;
    if (isWord(element, u"t")) {
        text += element.text().left(100 - text.size());
        return;
    }
    if (isAlternateContent(element)) {
        previewText(alternateBranch(element), text);
        return;
    }
    for (const auto &item : compatibleChildren(element)) {
        if (text.size() >= 100)
            break;
        previewText(item, text);
    }
}

static bool isPageBreak(const QDomElement &item)
{
    return isWord(item, u"br") && attr(item, u"type") == u"page";
}

ParagraphPageBreak readParagraphPageBreak(const QDomElement &paragraph)
{
    ParagraphPageBreak result;
    bool hasContent = false;
    for (auto run = paragraph.firstChildElement(); !run.isNull(); run = run.nextSiblingElement()) {
        if (!isWord(run, u"r")) {
            const auto name = localName(run.tagName());
            if ((name != u"pPr" && name != u"bookmarkStart" && name != u"bookmarkEnd" && name != u"proofErr")
                || !isWord(run, name))
                hasContent = true;
            continue;
        }
        for (auto item = run.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (isPageBreak(item)) {
                if (result.present)
                    return {true, {}};
                result.present = true;
                if (!hasContent)
                    result.leading = item;
            } else if (!isWord(item, u"rPr") && !isWord(item, u"lastRenderedPageBreak")
                       && !(isWord(item, u"t") && item.text().isEmpty())) {
                hasContent = true;
            }
        }
    }
    if (!hasContent)
        result.leading.clear();
    return result;
}

void readParagraphStyle(const Styles &styles, const QDomElement &properties, Paragraph &paragraph)
{
    paragraph.format.merge(styles.model.paragraphDefaults);
    paragraph.textFormat.merge(styles.model.runDefaults);
    paragraph.numbering = styles.model.numberingDefaults;
    const auto style = attr(child(properties, u"pStyle"), u"val");
    paragraph.styleId = style.isEmpty() ? styles.model.defaultParagraph : style;
    styles.apply(paragraph.styleId, &paragraph, paragraph.textFormat);
    readBlockProperties(properties, paragraph.format, styles.decimal);
    readNumberingReference(properties, paragraph.numbering);
    readRunProperties(child(properties, u"rPr"), paragraph.textFormat, styles.theme);
}

static QTextCharFormat readRunStyle(const Styles &styles, const QDomElement &run, QTextCharFormat format,
                                    bool contentsResult = false)
{
    const auto properties = child(run, u"rPr");
    const auto styleId = attr(child(properties, u"rStyle"), u"val");
    if (!styleId.isEmpty()) {
        if (!contentsResult || styles.model.definitions.value(styleId).name.compare(u"Hyperlink", Qt::CaseInsensitive) != 0)
            styles.apply(styleId, nullptr, format);
        format.setProperty(DocumentBlock::CharacterStyle, styleId);
    }
    readRunProperties(properties, format, styles.theme);
    return format;
}

static QList<Run> applyPageField(const QString &instruction, QList<Run> result,
                                 const QTextCharFormat &format)
{
    static const QRegularExpression space(u"\\s+"_s);
    const auto words = instruction.trimmed().split(space);
    const auto name = words.first().toUpper();
    const auto field = name == u"PAGE" ? PageField::Page
        : name == u"NUMPAGES" ? PageField::PageCount
        : name == u"SECTIONPAGES" ? PageField::SectionPageCount : PageField::None;
    if (field == PageField::None)
        return result;

    QString numberFormat;
    const auto numberSwitch = words.indexOf(u"\\*"_s);
    if (numberSwitch >= 0 && numberSwitch + 1 < words.size()) {
        const auto style = words.at(numberSwitch + 1);
        if (style == u"ROMAN")
            numberFormat = u"upperRoman"_s;
        else if (style == u"roman")
            numberFormat = u"lowerRoman"_s;
        else if (style == u"ALPHABETIC")
            numberFormat = u"upperLetter"_s;
        else if (style == u"alphabetic")
            numberFormat = u"lowerLetter"_s;
        else if (style.compare(u"Arabic", Qt::CaseInsensitive) == 0)
            numberFormat = u"decimal"_s;
    }
    QString cached;
    for (const auto &run : result)
        cached += run.text;
    return {{cached, result.isEmpty() ? format : result.first().format, field, numberFormat}};
}

QList<Run> readDisplayRuns(const QDomElement &paragraph, const Styles &styles,
                          const QTextCharFormat &baseFormat, const QDomElement &leadingPageBreak)
{
    struct Field
    {
        QString instruction;
        QList<Run> result;
        QTextCharFormat format;
        bool readingResult = false;
    };
    QList<Field> fields;
    QList<Run> output;
    const auto append = [&](QList<Run> runs) {
        if (fields.isEmpty())
            output.append(runs);
        else if (fields.last().readingResult)
            fields.last().result.append(runs);
    };
    const auto finishField = [&] {
        auto field = fields.takeLast();
        append(applyPageField(field.instruction, std::move(field.result), field.format));
    };
    const auto displayDrawing = [&](const QDomElement &token) -> PictureRef {
        if (isWord(token, u"drawing"))
            return readPicture(token, styles);
        if (isWord(token, u"object") || isWord(token, u"pict"))
            return readLegacyPicturePreview(token, styles);
        return {};
    };
    const auto visit = [&](auto &&self, const QDomElement &container) -> void {
        for (const auto &item : compatibleChildren(container)) {
            if (isWord(item, u"fldSimple")) {
                append(applyPageField(attr(item, u"instr"), readDisplayRuns(item, styles, baseFormat), baseFormat));
            } else if (isWord(item, u"r")) {
                const auto format = readRunStyle(styles, item, baseFormat);
                for (const auto &token : compatibleChildren(item)) {
                    if (isWord(token, u"fldChar")) {
                        const auto type = attr(token, u"fldCharType");
                        if (type == u"begin")
                            fields.append({{}, {}, format, false});
                        else if (type == u"separate" && !fields.isEmpty())
                            fields.last().readingResult = true;
                        else if (type == u"end" && !fields.isEmpty())
                            finishField();
                    } else if (isWord(token, u"instrText")) {
                        if (!fields.isEmpty() && !fields.last().readingResult)
                            fields.last().instruction += token.text();
                    } else if (isWord(token, u"t")) {
                        append({{token.text(), format, PageField::None, {}}});
                    } else if (isWord(token, u"noBreakHyphen") || isWord(token, u"softHyphen")) {
                        append({{QString(isWord(token, u"softHyphen") ? u'\u00ad' : u'\u2011'), format, PageField::None, {}}});
                    } else if (isWord(token, u"tab") || isWord(token, u"ptab")) {
                        append({{QString(u'\t'), format, PageField::None, {}}});
                    } else if (token != leadingPageBreak && (isWord(token, u"br") || isWord(token, u"cr"))) {
                        append({{QString(QChar::LineSeparator), format, PageField::None, {}}});
                    } else if (const auto drawing = displayDrawing(token)) {
                        auto appearance = format;
                        if (isWord(token, u"object"))
                            appearance.setProperty(DocumentBlock::EmbeddedObjectPreview, true);
                        append({{{}, appearance, PageField::None, {}, -1, drawing}});
                    }
                }
            } else if (isWord(item, u"hyperlink") || isWord(item, u"smartTag") || isWord(item, u"ins")
                       || isWord(item, u"sdt") || isWord(item, u"sdtContent") || isWord(item, u"customXml")) {
                self(self, item);
            }
        }
    };
    visit(visit, paragraph);
    while (!fields.isEmpty())
        finishField();
    return output;
}

QList<Run> readEditableRuns(const QDomElement &paragraph, const Styles &styles,
                            const QTextCharFormat &format, QList<RunSource> &sources, const QDomElement &leadingPageBreak,
                            bool contentsResult)
{
    QList<Run> result;
    QStringList comments;
    QString boundary;
    const auto annotate = [&](QTextCharFormat &target) {
        if (!comments.isEmpty())
            target.setProperty(DocumentBlock::CommentIds, comments);
        if (!boundary.isEmpty())
            target.setProperty(DocumentBlock::BookmarkBoundary, boundary);
    };
    for (auto run = paragraph.firstChildElement(); !run.isNull(); run = run.nextSiblingElement()) {
        if (isWord(run, u"bookmarkStart") || isWord(run, u"bookmarkEnd")) {
            boundary = bookmarkBoundary(run);
            continue;
        }
        if (isWord(run, u"commentRangeStart")) {
            comments.append(attr(run, u"id"));
            continue;
        }
        if (isWord(run, u"commentRangeEnd")) {
            comments.removeAll(attr(run, u"id"));
            continue;
        }
        if (isWord(run, u"ins") || isWord(run, u"del")) {
            auto style = format;
            annotate(style);
            style.setProperty(RevisionMark::Property, QVariant::fromValue(readRevision(run)));
            result.append(readEditableRuns(run, styles, style, sources, {}, contentsResult));
            continue;
        }
        if (isWord(run, u"smartTag")) {
            auto items = readEditableRuns(run, styles, format, sources, {}, contentsResult);
            for (auto &item : items) {
                annotate(item.format);
                if (item.sourceIndex >= 0)
                    sources[item.sourceIndex].format = item.format;
            }
            result.append(std::move(items));
            continue;
        }
        if (isWord(run, u"hyperlink")) {
            const auto target = hyperlinkTarget(run, styles);
            auto linked = readEditableRuns(run, styles, format, sources, {}, contentsResult);
            for (auto &item : linked) {
                annotate(item.format);
                item.format.setAnchor(true);
                item.format.setAnchorHref(target);
                if (item.sourceIndex >= 0) {
                    sources[item.sourceIndex].format = item.format;
                    sources[item.sourceIndex].hyperlink = run;
                }
            }
            result.append(linked);
            continue;
        }
        if (isWord(run, u"fldSimple") || (isWord(run, u"r") && !child(run, u"fldChar").isNull())) {
            if (const auto field = inlineReference(run)) {
                const int identity = int(sources.size());
                const auto link = hyperlinkFieldTarget(field->instruction);
                for (const auto &piece : field->runs) {
                    const auto text = runText(piece);
                    if (text.isEmpty())
                        continue;
                    auto appearance = readRunStyle(styles, piece, format, contentsResult);
                    appearance.setProperty(Reference::Instruction, field->instruction);
                    appearance.setProperty(Reference::FieldIdentity, identity);
                    annotate(appearance);
                    const auto kind = Reference::fieldName(field->instruction);
                    if (!link.isEmpty()) {
                        appearance.setAnchor(true);
                        appearance.setAnchorHref(link);
                    } else if ((kind == u"REF" || kind == u"PAGEREF") && field->instruction.contains(u"\\h", Qt::CaseInsensitive)) {
                        const auto target = Reference::fieldArgument(field->instruction);
                        if (!target.isEmpty()) {
                            appearance.setAnchor(true);
                            appearance.setAnchorHref(u'#' + target);
                        }
                    }
                    result.append({text, appearance, PageField::None, {}, int(sources.size())});
                    sources.append({piece, text, appearance, {}});
                }
                run = field->last;
                continue;
            }
        }
        if (isWord(run, u"r")) {
            if (const auto note = simpleNoteReference(run); !note.isNull()) {
                const int id = integer(note, u"id", -1);
                const auto kind = isWord(note, u"endnoteReference") ? NoteKind::Endnote : NoteKind::Footnote;
                const int number = styles.noteNumber ? styles.noteNumber(kind, id) : id;
                const auto text = QString::number(number > 0 ? number : id);
                auto appearance = readRunStyle(styles, run, format);
                appearance.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
                appearance.setProperty(Reference::NoteId, id);
                appearance.setProperty(Reference::NoteType, int(kind));
                annotate(appearance);
                result.append({text, appearance, PageField::None, {}, int(sources.size())});
                sources.append({run, text, appearance, {}});
                continue;
            }
        }
        QDomElement last, style;
        if ((!isWord(run, u"r") || !child(run, u"fldChar").isNull())) {
            if (const auto enclosed = enclosedField(run, last, style)) {
                auto runFormat = readRunStyle(styles, style, format);
                runFormat.setProperty(InlineTypography::Kind, int(InlineLayout::Enclosed));
                runFormat.setProperty(InlineTypography::Option, enclosed->symbol);
                runFormat.setProperty(InlineTypography::Enlarged, enclosed->enlarged);
                annotate(runFormat);
                const int source = isWord(run, u"fldSimple") ? int(sources.size()) : -1;
                result.append({enclosed->text, runFormat, PageField::None, {}, source});
                if (source >= 0)
                    sources.append({run, enclosed->text, runFormat, {}});
                run = last;
                continue;
            }
            if (!isWord(run, u"r"))
                continue;
        }
        const auto text = runText(run, RevisionMark::from(format).isDeletion(), leadingPageBreak);
        bool legacyPreview = false;
        const auto picture = text.isEmpty() ? readPictureRun(run, styles, &legacyPreview) : nullptr;
        if (text.isEmpty() && !picture)
            continue;
        auto runFormat = readRunStyle(styles, run, format, contentsResult);
        if (legacyPreview)
            runFormat.setProperty(DocumentBlock::EmbeddedObjectPreview, true);
        annotate(runFormat);
        result.append({text, runFormat, PageField::None, {}, int(sources.size()), picture});
        sources.append({run, text, runFormat, picture, {}, leadingPageBreak.parentNode() == run});
    }
    return result;
}

static QDomElement ensureProperty(QDomDocument &xml, QDomElement &parent, QStringView name, QStringView order)
{
    auto property = child(parent, name);
    if (property.isNull()) {
        property = createWord(xml, name);
        const auto position = order.indexOf(u'|' + name.toString() + u'|');
        auto next = parent.firstChildElement();
        for (; !next.isNull(); next = next.nextSiblingElement()) {
            if (order.indexOf(u'|' + localName(next.tagName()).toString() + u'|') > position)
                break;
        }
        if (next.isNull())
            parent.appendChild(property);
        else
            parent.insertBefore(property, next);
    }
    return property;
}

static QDomElement setProperty(QDomDocument &xml, QDomElement &parent, QStringView name, const QString &value,
                        QStringView order)
{
    auto property = ensureProperty(xml, parent, name, order);
    setAttr(property, u"val", value);
    return property;
}

const QString RunOrder = u"|rStyle|rFonts|b|bCs|i|iCs|caps|smallCaps|strike|dstrike|outline|shadow|emboss|imprint|noProof|snapToGrid|vanish|webHidden|color|spacing|w|kern|position|sz|szCs|highlight|u|effect|bdr|shd|fitText|vertAlign|rtl|cs|em|lang|eastAsianLayout|specVanish|oMath|rPrChange|"_s;
const QString ParagraphOrder = u"|pStyle|keepNext|keepLines|pageBreakBefore|framePr|widowControl|numPr|suppressLineNumbers|pBdr|shd|tabs|suppressAutoHyphens|kinsoku|wordWrap|overflowPunct|topLinePunct|autoSpaceDE|autoSpaceDN|bidi|adjustRightInd|snapToGrid|spacing|ind|contextualSpacing|mirrorIndents|suppressOverlap|jc|textDirection|textAlignment|textboxTightWrap|outlineLvl|divId|cnfStyle|rPr|sectPr|pPrChange|"_s;

static void writeShading(QDomDocument &xml, QDomElement &properties, QBrush brush, QStringView order)
{
    auto node = createWord(xml, u"shd");
    setAttr(node, u"val", u"clear"_s);
    setAttr(node, u"color", u"auto"_s);
    setAttr(node, u"fill", brush.style() == Qt::SolidPattern ? brush.color().name().mid(1).toUpper() : u"auto"_s);
    properties.replaceChild(node, ensureProperty(xml, properties, u"shd", order));
}

static const RunSource *sourceForRun(const Run &run, const QList<RunSource> &sources)
{
    const int index = run.sourceIndex;
    return index >= 0 && index < sources.size() ? &sources.at(index) : nullptr;
}

static QString instructionForSaving(const QTextCharFormat &format)
{
    const auto instruction = format.stringProperty(Reference::Instruction);
    if (instruction.isEmpty())
        return {};
    const auto href = hyperlinkFieldTarget(instruction);
    // A link whose target was changed or removed is written using its current format.
    return href.isEmpty() || (format.isAnchor() && format.anchorHref() == href) ? instruction : QString{};
}

static QDomElement writeRun(QDomDocument &xml, const Run &run, const QList<RunSource> &sources,
                            PictureWriter &pictures)
{
    const auto *source = sourceForRun(run, sources);
    if (source && source->picture == run.picture && source->text == run.text
        && (run.picture || source->format == run.format)) {
        auto result = xml.importNode(source->element, true).toElement();
        if (source->omitLeadingPageBreak) {
            for (auto item = result.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
                if (isPageBreak(item)) {
                    result.removeChild(item);
                    break;
                }
            }
        }
        return result;
    }
    if (run.picture) {
        if (source && source->picture && source->picture->shape.has_value() == run.picture->shape.has_value()) {
            const auto changed = pictures.rewrite(xml, source->element, *source->picture, *run.picture);
            if (!changed.isNull())
                return changed;
        }
        auto result = createWord(xml, u"r");
        const auto drawing = pictures.drawing(xml, *run.picture);
        if (drawing.isNull())
            return {};
        result.appendChild(drawing);
        return result;
    }

    const auto oldRun = source && isWord(source->element, u"fldSimple") ? child(source->element, u"r")
        : source ? source->element : QDomElement();
    auto result = oldRun.isNull() ? createWord(xml, u"r") : xml.importNode(oldRun, false).toElement();
    auto properties = xml.importNode(child(oldRun, u"rPr"), true).toElement();
    if (properties.isNull())
        properties = createWord(xml, u"rPr");
    const auto &format = run.format;
    const QTextCharFormat original = source ? source->format : QTextCharFormat{};
    const auto styleId = format.stringProperty(DocumentBlock::CharacterStyle);
    if (styleId != original.stringProperty(DocumentBlock::CharacterStyle)) {
        if (styleId.isEmpty())
            properties.removeChild(child(properties, u"rStyle"));
        else
            setProperty(xml, properties, u"rStyle", styleId, RunOrder);
    }
    const auto toggle = [&](QStringView name, bool value) {
        setProperty(xml, properties, name, value ? u"1"_s : u"0"_s, RunOrder);
    };
    if (format.fontWeight() != original.fontWeight()) {
        toggle(u"b", format.fontWeight() >= QFont::Bold);
        toggle(u"bCs", format.fontWeight() >= QFont::Bold);
    }
    if (format.fontItalic() != original.fontItalic()) {
        toggle(u"i", format.fontItalic());
        toggle(u"iCs", format.fontItalic());
    }
    if (format.fontUnderline() != original.fontUnderline())
        setProperty(xml, properties, u"u", format.fontUnderline() ? u"single"_s : u"none"_s, RunOrder);
    if (format.fontStrikeOut() != original.fontStrikeOut())
        toggle(u"strike", format.fontStrikeOut());
    if (format.fontPointSize() > 0 && format.fontPointSize() != original.fontPointSize()) {
        const QString size = QString::number(qRound(format.fontPointSize() * 2));
        setProperty(xml, properties, u"sz", size, RunOrder);
        setProperty(xml, properties, u"szCs", size, RunOrder);
    }
    if (format.property(QTextFormat::FontLetterSpacing) != original.property(QTextFormat::FontLetterSpacing)
        && format.fontLetterSpacingType() == QFont::AbsoluteSpacing)
        setProperty(xml, properties, u"spacing", QString::number(qRound(format.fontLetterSpacing() / Twip)), RunOrder);
    const int stretch = format.intProperty(QTextFormat::FontStretch);
    if (stretch != original.intProperty(QTextFormat::FontStretch))
        setProperty(xml, properties, u"w", QString::number(stretch > 0 ? stretch : 100), RunOrder);
    const auto families = format.fontFamilies().toStringList();
    const auto east = format.stringProperty(DocumentBlock::EastAsianFont);
    const auto latin = format.stringProperty(DocumentBlock::LatinFont);
    if (!families.isEmpty() && (families != original.fontFamilies().toStringList()
        || east != original.stringProperty(DocumentBlock::EastAsianFont)
        || latin != original.stringProperty(DocumentBlock::LatinFont))) {
        auto fonts = ensureProperty(xml, properties, u"rFonts", RunOrder);
        for (const auto name : {u"asciiTheme", u"hAnsiTheme", u"eastAsiaTheme", u"cstheme", u"csTheme"}) {
            auto attribute = wordAttribute(fonts, name);
            if (!attribute.isNull())
                fonts.removeAttributeNode(attribute);
        }
        for (const auto name : {u"ascii", u"hAnsi", u"cs"})
            setAttr(fonts, name, families.first());
        if (!latin.isEmpty()) {
            setAttr(fonts, u"ascii", latin);
            setAttr(fonts, u"hAnsi", latin);
        }
        setAttr(fonts, u"eastAsia", east.isEmpty() ? families.first() : east);
    }
    const auto hint = format.stringProperty(DocumentBlock::FontHint);
    if (hint != original.stringProperty(DocumentBlock::FontHint)) {
        if (!hint.isEmpty()) {
            auto fonts = ensureProperty(xml, properties, u"rFonts", RunOrder);
            setAttr(fonts, u"hint", hint);
        } else {
            auto fonts = child(properties, u"rFonts");
            auto attribute = wordAttribute(fonts, u"hint");
            if (!attribute.isNull())
                fonts.removeAttributeNode(attribute);
        }
    }
    if (format.foreground() != original.foreground()) {
        const auto ink = format.foreground();
        const auto value = ink.style() == Qt::SolidPattern ? ink.color().name().mid(1).toUpper() : u"auto"_s;
        auto color = setProperty(xml, properties, u"color", value, RunOrder);
        for (const auto name : {u"themeColor", u"themeTint", u"themeShade"}) {
            auto attribute = wordAttribute(color, name);
            if (!attribute.isNull())
                color.removeAttributeNode(attribute);
        }
    }
    if (format.background() != original.background())
        writeShading(xml, properties, format.background(), RunOrder);
    const auto highlight = format.property(DocumentBlock::Highlight).value<QColor>();
    if (highlight != original.property(DocumentBlock::Highlight).value<QColor>()) {
        QString value = u"none"_s;
        for (const auto &[name, rgb] : HighlightColors)
            if (highlight == QColor::fromRgb(rgb))
                value = name.toString();
        setProperty(xml, properties, u"highlight", value, RunOrder);
    }
    if (format.fontCapitalization() != original.fontCapitalization())
        toggle(u"smallCaps", format.fontCapitalization() == QFont::SmallCaps);
    if (format.verticalAlignment() != original.verticalAlignment()) {
        QString value = u"baseline"_s;
        if (format.verticalAlignment() == QTextCharFormat::AlignSuperScript)
            value = u"superscript"_s;
        else if (format.verticalAlignment() == QTextCharFormat::AlignSubScript)
            value = u"subscript"_s;
        setProperty(xml, properties, u"vertAlign", value, RunOrder);
    }
    const auto kind = InlineLayout(format.intProperty(InlineTypography::Kind));
    const auto option = format.stringProperty(InlineTypography::Option);
    if (format.intProperty(InlineTypography::Kind) != original.intProperty(InlineTypography::Kind)
        || option != original.stringProperty(InlineTypography::Option)) {
        properties.removeChild(child(properties, u"eastAsianLayout"));
        properties.removeChild(child(properties, u"fitText"));
        if (kind == InlineLayout::FitWidth) {
            setProperty(xml, properties, u"fitText", QString::number(qMax(1, qRound(option.toDouble() / Twip))), RunOrder);
        } else if (kind == InlineLayout::Combine || kind == InlineLayout::TwoLines || kind == InlineLayout::Horizontal) {
            auto asian = ensureProperty(xml, properties, u"eastAsianLayout", RunOrder);
            if (kind == InlineLayout::Horizontal) {
                setAttr(asian, u"vert", u"1"_s);
                setAttr(asian, u"vertCompress", option == u"0" ? u"0"_s : u"1"_s);
            } else {
                setAttr(asian, u"combine", u"1"_s);
                if (kind == InlineLayout::TwoLines)
                    setAttr(asian, u"combineBrackets", option);
            }
        }
    }
    if (properties.hasAttributes() || properties.hasChildNodes())
        result.appendChild(properties);

    if (format.hasProperty(Reference::NoteId)) {
        const auto kind = NoteKind(format.intProperty(Reference::NoteType));
        auto note = createWord(xml, noteTag(kind).toString() + u"Reference");
        const auto id = QString::number(format.intProperty(Reference::NoteId));
        setAttr(note, u"id", id);
        result.appendChild(note);
        return result;
    }

    QString segment;
    const auto flush = [&] {
        if (segment.isEmpty())
            return;
        auto element = createWord(xml, RevisionMark::from(format).isDeletion() ? u"delText" : u"t");
        element.setAttribute(u"xml:space"_s, u"preserve"_s);
        element.appendChild(xml.createTextNode(segment));
        result.appendChild(element);
        segment.clear();
    };
    for (const auto character : run.text) {
        if (character == u'\t' || character == QChar::LineSeparator || character == u'\u2011' || character == u'\u00ad') {
            flush();
            const auto tag = character == u'\t' ? u"tab" : character == u'\u2011' ? u"noBreakHyphen"
                : character == u'\u00ad' ? u"softHyphen" : u"br";
            result.appendChild(createWord(xml, tag));
        } else {
            segment += character;
        }
    }
    flush();
    if (kind != InlineLayout::Enclosed)
        return result;
    const auto symbol = InlineTypography::Shapes.contains(option) && option.size() == 1 ? option : u"○"_s;
    auto field = createWord(xml, u"fldSimple");
    auto text = run.text;
    static const QRegularExpression special(QStringLiteral(R"(([\\();,]))"));
    text.replace(special, QStringLiteral("\\\\\\1"));
    const auto shape = format.boolProperty(InlineTypography::Enlarged) ? u"\\s\\do 1("_s + symbol + u')' : symbol;
    setAttr(field, u"instr", u" EQ \\o\\ac("_s + shape + u',' + text + u") "_s);
    field.appendChild(result);
    return field;
}

static qsizetype smartTagEnd(const QDomElement &tag, const QList<Run> &runs, qsizetype start,
                             const QList<RunSource> &sources)
{
    // Keep metadata such as the recognized year only while it describes the
    // complete original text. Formatting may have split the original runs.
    qsizetype end = start;
    for (auto item = tag.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (!isWord(item, u"r"))
            continue;
        const auto text = runText(item);
        QStringView remaining(text);
        while (!remaining.isEmpty()) {
            if (end == runs.size())
                return start;
            const auto &run = runs.at(end);
            const auto *original = sourceForRun(run, sources);
            if (!original || original->element != item || run.picture || run.format.isAnchor() || RevisionMark::from(run.format).isValid()
                || !remaining.startsWith(run.text))
                return start;
            remaining = remaining.sliced(run.text.size());
            ++end;
        }
    }
    return end;
}

QDomElement writeParagraph(QDomDocument &xml, const Paragraph &paragraph, const BlockSource *source,
                           bool keepAttributes, const QList<RunSource> &runs, PictureWriter &pictures,
                           const QTextBlockFormat &paragraphDefaults)
{
    auto result = source && keepAttributes ? xml.importNode(source->element, false).toElement() : createWord(xml, u"p");
    auto properties = source ? xml.importNode(child(source->element, u"pPr"), true).toElement() : QDomElement();
    if (properties.isNull())
        properties = createWord(xml, u"pPr");
    const auto originalStyle = source ? source->snapshot.styleId : QString();
    if (paragraph.styleId != originalStyle) {
        if (paragraph.styleId.isEmpty())
            properties.removeChild(child(properties, u"pStyle"));
        else
            setProperty(xml, properties, u"pStyle", paragraph.styleId, ParagraphOrder);
    }
    const auto originalNumbering = source ? source->snapshot.numbering : std::optional<NumberingReference>{};
    if (paragraph.numbering != originalNumbering) {
        if (!paragraph.numbering) {
            properties.removeChild(child(properties, u"numPr"));
        } else {
            auto numbering = ensureProperty(xml, properties, u"numPr", ParagraphOrder);
            const auto order = u"|ilvl|numId|numberingChange|ins|"_s;
            setProperty(xml, numbering, u"ilvl", QString::number(paragraph.numbering->level), order);
            setProperty(xml, numbering, u"numId", QString::number(paragraph.numbering->id), order);
        }
    }
    const QTextBlockFormat original = source ? source->snapshot.format : QTextBlockFormat{};
    const auto alignment = paragraph.format.alignment();
    if (alignment != original.alignment()) {
        QString value = u"left"_s;
        if (alignment.testFlag(Qt::AlignHCenter))
            value = u"center"_s;
        else if (alignment.testFlag(Qt::AlignRight))
            value = u"right"_s;
        else if (alignment.testFlag(Qt::AlignJustify))
            value = u"both"_s;
        setProperty(xml, properties, u"jc", value, ParagraphOrder);
    }
    if (paragraph.format.pageBreakPolicy() != original.pageBreakPolicy() || (source && source->leadingPageBreak)) {
        const bool before = paragraph.format.pageBreakPolicy().testFlag(QTextFormat::PageBreak_AlwaysBefore);
        setProperty(xml, properties, u"pageBreakBefore", before ? u"1"_s : u"0"_s, ParagraphOrder);
    }
    const auto &format = paragraph.format;
    if (format.background() != original.background())
        writeShading(xml, properties, format.background(), ParagraphOrder);
    if (format.boolProperty(DocumentBlock::KeepLines) != original.boolProperty(DocumentBlock::KeepLines))
        setProperty(xml, properties, u"keepLines", format.boolProperty(DocumentBlock::KeepLines) ? u"1"_s : u"0"_s,
                    ParagraphOrder);
    if (format.boolProperty(DocumentBlock::ContextualSpacing) != original.boolProperty(DocumentBlock::ContextualSpacing))
        setProperty(xml, properties, u"contextualSpacing",
                    format.boolProperty(DocumentBlock::ContextualSpacing) ? u"1"_s : u"0"_s, ParagraphOrder);
    if (format.property(QTextFormat::HeadingLevel) != original.property(QTextFormat::HeadingLevel))
        setProperty(xml, properties, u"outlineLvl",
                    QString::number(format.headingLevel() > 0 ? format.headingLevel() - 1 : 9), ParagraphOrder);
    const auto twips = [](qreal pixels) { return QString::number(qRound(pixels / Twip)); };
    const auto clearAttribute = [](QDomElement &element, QStringView name) {
        const auto attribute = wordAttribute(element, name);
        if (!attribute.isNull())
            element.removeAttributeNode(attribute);
    };
    for (const auto &[name, key] : {std::pair{u"autoSpaceDE", DocumentBlock::AutoSpaceLetters},
                                    {u"autoSpaceDN", DocumentBlock::AutoSpaceNumbers}}) {
        if (format.hasProperty(key) && format.property(key) != original.property(key))
            setProperty(xml, properties, name, format.boolProperty(key) ? u"1"_s : u"0"_s, ParagraphOrder);
    }
    const auto &originalSpacing = source ? original : paragraphDefaults;
    for (const auto &[before, margin, oldMargin] : {std::tuple{true, format.topMargin(), originalSpacing.topMargin()},
                                                   {false, format.bottomMargin(), originalSpacing.bottomMargin()}}) {
        const auto key = before ? DocumentBlock::BeforeSpacingLines : DocumentBlock::AfterSpacingLines;
        const auto automatic = before ? DocumentBlock::BeforeAutoSpacing : DocumentBlock::AfterAutoSpacing;
        if (margin == oldMargin && format.property(key) == originalSpacing.property(key)
            && format.property(automatic) == originalSpacing.property(automatic))
            continue;
        auto spacing = ensureProperty(xml, properties, u"spacing", ParagraphOrder);
        setAttr(spacing, before ? u"before" : u"after", twips(margin));
        setAttr(spacing, before ? u"beforeLines" : u"afterLines", QString::number(format.intProperty(key)));
        setAttr(spacing, before ? u"beforeAutospacing" : u"afterAutospacing",
                format.boolProperty(automatic) ? u"1"_s : u"0"_s);
    }
    if (format.lineHeight() != originalSpacing.lineHeight() || format.lineHeightType() != originalSpacing.lineHeightType()) {
        auto spacing = ensureProperty(xml, properties, u"spacing", ParagraphOrder);
        const int type = format.lineHeightType();
        const bool explicitHeight = type == QTextBlockFormat::FixedHeight || type == QTextBlockFormat::MinimumHeight;
        setAttr(spacing, u"lineRule", type == QTextBlockFormat::FixedHeight ? u"exact"_s
            : type == QTextBlockFormat::MinimumHeight ? u"atLeast"_s : u"auto"_s);
        setAttr(spacing, u"line", explicitHeight ? twips(format.lineHeight())
            : QString::number(type == QTextBlockFormat::ProportionalHeight ? qRound(format.lineHeight() * 2.4) : 240));
    }
    if (format.leftMargin() != original.leftMargin()) {
        auto indent = ensureProperty(xml, properties, u"ind", ParagraphOrder);
        clearAttribute(indent, u"start");
        clearAttribute(indent, u"startChars");
        clearAttribute(indent, u"leftChars");
        setAttr(indent, u"left", twips(format.leftMargin()));
    }
    if (format.rightMargin() != original.rightMargin()) {
        auto indent = ensureProperty(xml, properties, u"ind", ParagraphOrder);
        clearAttribute(indent, u"end");
        clearAttribute(indent, u"endChars");
        clearAttribute(indent, u"rightChars");
        setAttr(indent, u"right", twips(format.rightMargin()));
    }
    const int characters = format.intProperty(DocumentBlock::FirstLineChars);
    if (characters != original.intProperty(DocumentBlock::FirstLineChars) || format.textIndent() != original.textIndent()) {
        auto indent = ensureProperty(xml, properties, u"ind", ParagraphOrder);
        for (const auto name : {u"firstLine", u"hanging", u"firstLineChars", u"hangingChars"})
            clearAttribute(indent, name);
        if (characters)
            setAttr(indent, characters < 0 ? u"hangingChars" : u"firstLineChars", QString::number(qAbs(characters)));
        else
            setAttr(indent, format.textIndent() < 0 ? u"hanging" : u"firstLine", twips(qAbs(format.textIndent())));
    }
    if (format.tabPositions() != original.tabPositions()
        || format.boolProperty(Reference::TabLeader) != original.boolProperty(Reference::TabLeader)) {
        properties.removeChild(child(properties, u"tabs"));
        if (!format.tabPositions().isEmpty()) {
            auto tabs = ensureProperty(xml, properties, u"tabs", ParagraphOrder);
            for (const auto &position : format.tabPositions()) {
                auto tab = createWord(xml, u"tab");
                const auto align = position.type == QTextOption::RightTab ? u"right"_s
                    : position.type == QTextOption::CenterTab ? u"center"_s
                    : position.type == QTextOption::DelimiterTab ? u"decimal"_s : u"left"_s;
                setAttr(tab, u"val", align);
                setAttr(tab, u"pos", twips(position.position));
                if (position.type == QTextOption::RightTab && format.boolProperty(Reference::TabLeader))
                    setAttr(tab, u"leader", u"dot"_s);
                tabs.appendChild(tab);
            }
        }
    }
    // An empty paragraph gets its line height from the paragraph mark.
    const auto markSize = paragraph.textFormat.fontPointSize();
    const auto originalMarkSize = source ? source->snapshot.textFormat.fontPointSize() : 0;
    if (paragraph.runs.isEmpty() && markSize != originalMarkSize) {
        if (markSize > 0) {
            auto markProperties = ensureProperty(xml, properties, u"rPr", ParagraphOrder);
            const auto halfPoints = QString::number(qRound(markSize * 2));
            setProperty(xml, markProperties, u"sz", halfPoints, RunOrder);
            setProperty(xml, markProperties, u"szCs", halfPoints, RunOrder);
        } else if (auto markProperties = child(properties, u"rPr"); !markProperties.isNull()) {
            markProperties.removeChild(child(markProperties, u"sz"));
            markProperties.removeChild(child(markProperties, u"szCs"));
        }
    }
    if (properties.hasAttributes() || properties.hasChildNodes())
        result.appendChild(properties);
    QList<QDomElement> pendingBookmarks;
    QHash<QString, qsizetype> bookmarkPositions;
    if (source && keepAttributes) {
        bool hasContent = false;
        for (auto item = source->element.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (isWord(item, u"bookmarkStart") || isWord(item, u"bookmarkEnd")) {
                if (hasContent) {
                    pendingBookmarks.append(item);
                    bookmarkPositions.insert(bookmarkBoundary(item), pendingBookmarks.size());
                } else {
                    result.appendChild(xml.importNode(item, true));
                }
            } else if (!isWord(item, u"pPr") && !isWord(item, u"proofErr") && !isWord(item, u"commentRangeStart")
                       && !isWord(item, u"commentRangeEnd") && commentReference(item).isEmpty()) {
                hasContent = true;
            }
        }
    }
    QString generatedBookmarkId;
    const auto bookmark = format.stringProperty(Reference::Bookmark);
    if (!bookmark.isEmpty() && (!source || keepAttributes)) {
        bool existing = false;
        if (source) {
            for (auto item = source->element.firstChildElement(); !item.isNull(); item = item.nextSiblingElement())
                existing |= isWord(item, u"bookmarkStart") && attr(item, u"name") == bookmark;
        }
        if (!existing) {
            generatedBookmarkId = pictures.bookmarkId(bookmark);
            if (!generatedBookmarkId.isEmpty()) {
                auto marker = createWord(xml, u"bookmarkStart");
                setAttr(marker, u"id", generatedBookmarkId);
                setAttr(marker, u"name", bookmark);
                result.appendChild(marker);
            }
        }
    }
    if (const auto instruction = format.stringProperty(Reference::GroupStart); !instruction.isEmpty())
        appendFieldStart(xml, result, instruction);
    QString previousLink;
    QDomElement wrapper;
    QDomElement originalWrapper;
    QStringList activeComments;
    RevisionMark activeRevision;
    QDomElement changeWrapper;
    qsizetype nextBookmark = 0;
    const auto writeBookmarks = [&](qsizetype until) {
        for (; nextBookmark < until; ++nextBookmark)
            result.appendChild(xml.importNode(pendingBookmarks.at(nextBookmark), true));
    };
    const bool annotated = std::ranges::any_of(paragraph.runs, [](const Run &run) {
        return run.format.hasProperty(DocumentBlock::CommentIds);
    });
    const auto changeComments = [&](const QStringList &next) {
        if (activeComments == next)
            return;
        previousLink.clear();
        activeRevision = {};
        changeWrapper = {};
        for (const auto &id : activeComments) {
            if (next.contains(id))
                continue;
            auto end = createWord(xml, u"commentRangeEnd");
            setAttr(end, u"id", id);
            result.appendChild(end);
            auto note = createWord(xml, u"r");
            auto reference = createWord(xml, u"commentReference");
            setAttr(reference, u"id", id);
            note.appendChild(reference);
            result.appendChild(note);
        }
        for (const auto &id : next) {
            if (activeComments.contains(id))
                continue;
            auto start = createWord(xml, u"commentRangeStart");
            setAttr(start, u"id", id);
            result.appendChild(start);
        }
        activeComments = next;
    };
    for (qsizetype index = 0; index < paragraph.runs.size(); ++index) {
        const auto &run = paragraph.runs.at(index);
        if (annotated)
            changeComments(run.format.property(DocumentBlock::CommentIds).toStringList());
        const auto boundary = run.format.stringProperty(DocumentBlock::BookmarkBoundary);
        if (!bookmarkPositions.isEmpty()) {
            const qsizetype until = bookmarkPositions.value(boundary);
            if (until > nextBookmark) {
                writeBookmarks(until);
                previousLink.clear();
                activeRevision = {};
                changeWrapper = {};
            }
        }
        const auto revision = RevisionMark::from(run.format);
        if (revision != activeRevision) {
            previousLink.clear();
            changeWrapper = {};
            activeRevision = revision;
            if (revision.isValid()) {
                changeWrapper = createWord(xml, revision.isDeletion() ? u"del" : u"ins");
                pictures.deferRevisionId(changeWrapper, revision.id);
                setAttr(changeWrapper, u"author", revision.author);
                if (!revision.date.isEmpty())
                    setAttr(changeWrapper, u"date", revision.date);
                result.appendChild(changeWrapper);
            }
        }
        auto destination = changeWrapper.isNull() ? result : changeWrapper;
        if (const auto instruction = instructionForSaving(run.format); !instruction.isEmpty()) {
            auto field = createWord(xml, u"fldSimple");
            setAttr(field, u"instr", instruction);
            const auto identity = run.format.property(Reference::FieldIdentity);
            while (index < paragraph.runs.size()) {
                const auto &piece = paragraph.runs.at(index);
                if (instructionForSaving(piece.format) != instruction
                    || piece.format.property(Reference::FieldIdentity) != identity
                    || piece.format.stringProperty(DocumentBlock::BookmarkBoundary) != boundary
                    || piece.format.property(DocumentBlock::CommentIds) != run.format.property(DocumentBlock::CommentIds)
                    || RevisionMark::from(piece.format) != revision)
                    break;
                const auto content = writeRun(xml, piece, runs, pictures);
                if (content.isNull())
                    return {};
                field.appendChild(content);
                ++index;
            }
            --index;
            destination.appendChild(field);
            previousLink.clear();
            continue;
        }
        const auto *runSource = sourceForRun(run, runs);
        const auto tag = runSource ? runSource->element.parentNode().toElement() : QDomElement{};
        if (!annotated && !revision.isValid() && isWord(tag, u"smartTag")) {
            const auto end = smartTagEnd(tag, paragraph.runs, index, runs);
            if (end > index) {
                auto annotation = xml.importNode(tag, false).toElement();
                const auto properties = child(tag, u"smartTagPr");
                if (!properties.isNull())
                    annotation.appendChild(xml.importNode(properties, true));
                for (; index < end; ++index)
                    annotation.appendChild(writeRun(xml, paragraph.runs.at(index), runs, pictures));
                result.appendChild(annotation);
                --index;
                previousLink.clear();
                continue;
            }
        }
        const auto element = writeRun(xml, run, runs, pictures);
        if (element.isNull())
            return {};
        const auto target = run.format.isAnchor() && !run.picture ? run.format.anchorHref() : QString{};
        if (target.isEmpty()) {
            previousLink.clear();
            wrapper = {};
            destination.appendChild(element);
            continue;
        }
        const auto originalLink = runSource && runSource->format.anchorHref() == target ? runSource->hyperlink : QDomElement{};
        if (previousLink != target || originalWrapper != originalLink) {
            originalWrapper = originalLink;
            wrapper = originalWrapper.isNull() ? pictures.hyperlink(xml, target)
                : xml.importNode(originalWrapper, false).toElement();
            if (wrapper.isNull())
                return {};
            destination.appendChild(wrapper);
            previousLink = target;
        }
        wrapper.appendChild(element);
    }
    changeComments({});
    if (format.boolProperty(Reference::GroupEnd))
        appendFieldEnd(xml, result);
    if (!generatedBookmarkId.isEmpty()) {
        auto marker = createWord(xml, u"bookmarkEnd");
        setAttr(marker, u"id", generatedBookmarkId);
        result.appendChild(marker);
    }
    writeBookmarks(pendingBookmarks.size());
    return result;
}

}
