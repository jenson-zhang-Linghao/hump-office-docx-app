#include "io/doc/DocFormatting.h"
#include "io/doc/DocXml.h"

#include <QMap>
#include <QSet>
#include <array>
#include <cmath>

namespace LegacyDoc {
namespace {

using Attributes = QMap<QString, QString>;

void emitAttributes(QDomElement parent, QStringView name, const Attributes &attributes)
{
    if (attributes.isEmpty())
        return;
    auto target = wordElement(parent, name);
    for (auto it = attributes.cbegin(); it != attributes.cend(); ++it)
        wordAttr(target, it.key(), it.value());
}

QStringList readFonts(Bytes bytes)
{
    QStringList fonts;
    if (bytes.empty())
        return fonts;
    const int header = bytes.u16(0) == 0xffff ? 2 : 0;
    const auto count = bytes.u16(header);
    const auto extra = bytes.u16(header + 2);
    qsizetype at = header + 4;
    for (int i = 0; i < count; ++i) {
        const qsizetype size = bytes.u8(at) + 1;
        auto font = bytes.slice(at, size);
        auto name = size >= 40 ? decodeText(font.slice(40, (size - 40) / 2 * 2)) : QString();
        const auto end = name.indexOf(QChar::Null);
        if (end >= 0)
            name.truncate(end);
        fonts.append(name);
        at += size + extra;
    }
    return fonts;
}

QString numberedFormat(int code)
{
    static const QHash<int, QString> formats{
        {0,u"decimal"_s}, {1,u"upperRoman"_s}, {2,u"lowerRoman"_s}, {3,u"upperLetter"_s}, {4,u"lowerLetter"_s},
        {5,u"ordinal"_s}, {6,u"cardinalText"_s}, {7,u"ordinalText"_s}, {8,u"hex"_s}, {10,u"ideographDigital"_s},
        {11,u"japaneseCounting"_s}, {14,u"decimalFullWidth"_s}, {18,u"decimalEnclosedCircle"_s}, {22,u"decimalZero"_s},
        {23,u"bullet"_s}, {24,u"ganada"_s}, {25,u"chosung"_s}, {26,u"decimalEnclosedFullstop"_s}, {27,u"decimalEnclosedParen"_s},
        {28,u"decimalEnclosedCircleChinese"_s}, {30,u"ideographTraditional"_s}, {31,u"ideographZodiac"_s},
        {33,u"taiwaneseCounting"_s}, {35,u"taiwaneseDigital"_s}, {37,u"chineseCounting"_s}, {38,u"chineseLegalSimplified"_s},
        {39,u"chineseCountingThousand"_s}, {255,u"none"_s}
    };
    return formats.value(code, u"decimal"_s);
}

struct Level {
    int start = 1;
    int format = 0;
    int alignment = 0;
    int suffix = 0;
    bool legal = false;
    QString label;
    Properties paragraph;
    Properties character;
};

Level readLevel(Bytes bytes, qsizetype &offset)
{
    const auto base = bytes.slice(offset, 28);
    const auto papx = base.u8(25);
    const auto chpx = base.u8(24);
    offset += 28;
    Level level;
    level.start = qMax(0, base.i32(0));
    level.format = base.u8(4);
    level.alignment = base.u8(5) & 3;
    level.legal = base.u8(5) & 4;
    level.suffix = base.u8(15);
    level.paragraph = readProperties(bytes.slice(offset, papx));
    level.character = readProperties(bytes.slice(offset + papx, chpx));
    offset += papx + chpx;
    const auto length = bytes.u16(offset);
    const auto text = decodeText(bytes.slice(offset + 2, length * 2));
    offset += 2 + length * 2;
    for (const auto ch : text) {
        if (ch.unicode() < 9)
            level.label += u'%' + QString::number(ch.unicode() + 1);
        else if (ch.unicode() >= 32)
            level.label += ch;
    }
    return level;
}

}

QString indexedColor(int index)
{
    static const QStringList palette{{}, u"000000"_s, u"0000FF"_s, u"00FFFF"_s, u"00FF00"_s, u"FF00FF"_s,
        u"FF0000"_s, u"FFFF00"_s, u"FFFFFF"_s, u"000080"_s, u"008080"_s, u"008000"_s,
        u"800080"_s, u"800000"_s, u"808000"_s, u"808080"_s, u"C0C0C0"_s};
    return palette.value(index, u"auto"_s).isEmpty() ? u"auto"_s : palette.value(index);
}

QString colorRef(Bytes bytes, qsizetype offset)
{
    return bytes.u8(offset + 3) == 0xff ? u"auto"_s
        : QString::fromLatin1(bytes.slice(offset, 3).view().toByteArray().toHex());
}

QString styleId(int index) { return u"DocStyle%1"_s.arg(index); }

void writeParagraphProperties(QDomElement target, const Properties &properties, int outline)
{
    Attributes flags, spacing, indents;
    int list = -1, level = -1;
    QString align;
    Bytes tabs;
    const auto value = [](auto number) { return QString::number(number); };
    for (const auto &[code, data] : properties) {
        switch (code) {
        case 0x2403: case 0x2461:
            align = QStringList{u"left"_s, u"center"_s, u"right"_s, u"both"_s, u"distribute"_s, u"distribute"_s}.value(data.u8(0));
            break;
        case 0x2405: flags[u"keepLines"_s] = value(data.u8(0)); break;
        case 0x2406: flags[u"keepNext"_s] = value(data.u8(0)); break;
        case 0x2407: flags[u"pageBreakBefore"_s] = value(data.u8(0)); break;
        case 0x2431: flags[u"widowControl"_s] = value(data.u8(0)); break;
        case 0x2433: flags[u"kinsoku"_s] = value(data.u8(0)); break;
        case 0x2435: flags[u"overflowPunct"_s] = value(data.u8(0)); break;
        case 0x2437: flags[u"autoSpaceDE"_s] = value(data.u8(0)); break;
        case 0x2438: flags[u"autoSpaceDN"_s] = value(data.u8(0)); break;
        case 0x2447: flags[u"snapToGrid"_s] = value(!data.u8(0)); break;
        case 0x260a: level = data.u8(0); break;
        case 0x460b: list = data.i16(0) == -1 ? 0 : std::abs(int(data.i16(0))); break;
        case 0x2640: outline = qMin(9, int(data.u8(0))); break;
        case 0x840e: case 0x845d: indents[u"right"_s] = value(data.i16(0)); break;
        case 0x840f: case 0x845e: indents[u"left"_s] = value(data.i16(0)); break;
        case 0x8411: case 0x8460:
            indents[u"firstLine"_s] = value(qMax(0, int(data.i16(0))));
            indents[u"hanging"_s] = value(qMax(0, -int(data.i16(0))));
            break;
        case 0x6412:
            spacing[u"line"_s] = value(std::abs(int(data.i16(0))));
            spacing[u"lineRule"_s] = data.i16(2) ? u"auto"_s : data.i16(0) < 0 ? u"exact"_s : u"atLeast"_s;
            break;
        case 0xa413: spacing[u"before"_s] = value(data.u16(0)); break;
        case 0xa414: spacing[u"after"_s] = value(data.u16(0)); break;
        case 0x4455: indents[u"rightChars"_s] = value(data.i16(0)); break;
        case 0x4456: indents[u"leftChars"_s] = value(data.i16(0)); break;
        case 0x4457:
            indents[u"firstLineChars"_s] = value(qMax(0, int(data.i16(0))));
            indents[u"hangingChars"_s] = value(qMax(0, -int(data.i16(0))));
            break;
        case 0x4458: spacing[u"beforeLines"_s] = value(data.i16(0)); break;
        case 0x4459: spacing[u"afterLines"_s] = value(data.i16(0)); break;
        case 0x245b: spacing[u"beforeAutospacing"_s] = value(data.u8(0)); break;
        case 0x245c: spacing[u"afterAutospacing"_s] = value(data.u8(0)); break;
        case 0xc60d: tabs = data; break;
        }
    }
    for (const auto flag : {u"keepNext", u"keepLines", u"pageBreakBefore", u"widowControl"})
        if (flags.contains(QString(flag)))
            wordValue(target, flag, flags.take(QString(flag)));
    if (list >= 0 || level >= 0) {
        auto num = wordElement(target, u"numPr");
        if (level >= 0)
            wordValue(num, u"ilvl", level);
        if (list >= 0)
            wordValue(num, u"numId", list);
    }
    if (tabs.has(0, 1)) {
        const auto deleted = tabs.u8(0);
        const qsizetype offset = 1 + deleted * 2;
        if (tabs.has(offset, 1) && tabs.has(offset + 1, tabs.u8(offset) * 3)) {
            auto entries = wordElement(target, u"tabs");
            const auto add = [&](int position, const QString &type, int leader) {
                auto tab = wordElement(entries, u"tab");
                wordAttr(tab, u"val", type);
                wordAttr(tab, u"pos", position);
                const auto leaderName = QStringList{{}, u"dot"_s, u"hyphen"_s, u"underscore"_s, u"heavy"_s, u"middleDot"_s}.value(leader);
                if (!leaderName.isEmpty())
                    wordAttr(tab, u"leader", leaderName);
            };
            for (int i = 0; i < deleted; ++i)
                add(tabs.i16(1 + i * 2), u"clear"_s, 0);
            const auto count = tabs.u8(offset);
            const QStringList types{u"left"_s, u"center"_s, u"right"_s, u"decimal"_s, u"bar"_s};
            for (int i = 0; i < count; ++i) {
                const auto format = tabs.u8(offset + 1 + count * 2 + i);
                add(tabs.i16(offset + 1 + 2 * i), types.value(format & 7, u"left"_s), (format >> 3) & 7);
            }
        }
    }
    for (const auto flag : {u"kinsoku", u"overflowPunct", u"autoSpaceDE", u"autoSpaceDN", u"snapToGrid"})
        if (flags.contains(QString(flag)))
            wordValue(target, flag, flags.value(QString(flag)));
    emitAttributes(target, u"spacing", spacing);
    emitAttributes(target, u"ind", indents);
    if (!align.isEmpty())
        wordValue(target, u"jc", align);
    if (outline >= 0)
        wordValue(target, u"outlineLvl", outline);
}

DocFormatting::DocFormatting(const BinaryWord &binary) : m_fonts(readFonts(binary.table(FontsTable)))
{
    const auto styles = binary.table(StylesTable);
    if (styles.empty())
        return;
    const auto headerSize = styles.u16(0);
    const auto header = styles.slice(2, headerSize);
    const auto count = header.u16(0);
    const auto base = header.u16(2);
    if (headerSize >= 18)
        for (int i = 0; i < 3; ++i)
            m_defaultFonts[i] = header.u16(12 + 2 * i);
    m_styles.resize(count);
    qsizetype at = 2 + headerSize;
    for (int i = 0; i < count; ++i) {
        const auto size = styles.u16(at);
        const auto bytes = styles.slice(at + 2, size);
        at += 2 + size;
        if (base < 6 || size < base + 4)
            continue;
        auto &style = m_styles[i];
        const auto info = bytes.u16(2);
        const auto kind = info & 15;
        if (kind != 1 && kind != 2)
            continue;
        style.kind = kind;
        style.builtin = bytes.u16(0) & 0xfff;
        style.base = info >> 4;
        const auto nameBytes = bytes.u16(base) * 2;
        style.name = decodeText(bytes.slice(base + 2, nameBytes));
        qsizetype prop = base + nameBytes + 4;
        const auto upxCount = qMin<int>(bytes.u16(4) & 15, kind == 1 ? 2 : 1);
        for (int index = 0; index < upxCount; ++index) {
            const auto length = bytes.u16(prop);
            const auto operand = bytes.slice(prop + 2, length);
            if (kind == 1 && index == 0) {
                if (length >= 2)
                    style.paragraph = readProperties(operand.tail(2));
            } else {
                style.character = readProperties(operand);
            }
            prop += 2 + length + (length % 2);
        }
    }
}

bool DocFormatting::hasParagraphStyle(int index) const
{
    return index >= 0 && index < m_styles.size() && m_styles.at(index).kind == 1;
}

bool DocFormatting::effectiveToggle(quint16 code, int paragraphStyle, int characterStyle) const
{
    const auto resolve = [&](int index, bool base) {
        QSet<int> visited;
        bool invert = false;
        while (index >= 0 && index < m_styles.size() && !visited.contains(index)) {
            visited.insert(index);
            const auto &style = m_styles.at(index);
            const auto value = byteProperty(style.character, code, -1);
            if (value == 0 || value == 1)
                return (value == 1) != invert;
            if (value == 129)
                invert = !invert;
            index = style.base;
        }
        return base != invert;
    };
    return resolve(characterStyle, resolve(paragraphStyle, false));
}

void DocFormatting::writeRunProperties(QDomElement target, const Properties &properties, int paragraphStyle) const
{
    const auto ref = property(properties, 0x4a30);
    const int style = ref.has(0, 2) ? ref.u16(0) : -1;
    if (style >= 0 && style < m_styles.size() && m_styles.at(style).kind == 2)
        wordValue(target, u"rStyle", styleId(style));
    Attributes fonts, values;
    const QStringList underline{u"none"_s, u"single"_s, u"words"_s, u"double"_s, u"dotted"_s, {},
        u"thick"_s, u"dash"_s, u"dotDash"_s, u"dotDotDash"_s, {}, u"wave"_s};
    const QStringList highlight{u"none"_s, u"black"_s, u"blue"_s, u"cyan"_s, u"green"_s, u"magenta"_s, u"red"_s,
        u"yellow"_s, u"white"_s, u"darkBlue"_s, u"darkCyan"_s, u"darkGreen"_s, u"darkMagenta"_s, u"darkRed"_s,
        u"darkYellow"_s, u"darkGray"_s, u"lightGray"_s};
    const auto setFont = [&](QStringView slot, Bytes data) {
        const auto font = m_fonts.value(data.u16(0));
        if (!font.isEmpty())
            fonts[slot.toString()] = font;
    };
    const auto toggle = [&](const Sprm &sprm) {
        const auto value = sprm.operand.u8(0);
        if (value == 128 || value == 129)
            return effectiveToggle(sprm.code, paragraphStyle, style) != (value == 129);
        return value == 1;
    };
    for (const auto &sprm : properties) {
        const auto &[code, data] = sprm;
        switch (code) {
        case 0x0835: values[u"b"_s] = QString::number(toggle(sprm)); break;
        case 0x0836: values[u"i"_s] = QString::number(toggle(sprm)); break;
        case 0x0837: values[u"strike"_s] = QString::number(toggle(sprm)); break;
        case 0x083a: values[u"smallCaps"_s] = QString::number(toggle(sprm)); break;
        case 0x2a3e: values[u"u"_s] = underline.value(data.u8(0)); break;
        case 0x2a42: values[u"color"_s] = indexedColor(data.u8(0)); break;
        case 0x6870: values[u"color"_s] = colorRef(data); break;
        case 0x2a0c: values[u"highlight"_s] = highlight.value(data.u8(0)); break;
        case 0x4a43: if (data.u16(0) > 0 && data.u16(0) <= 3276) values[u"sz"_s] = QString::number(data.u16(0)); break;
        case 0x2a48: values[u"vertAlign"_s] = QStringList{u"baseline"_s, u"superscript"_s, u"subscript"_s}.value(data.u8(0)); break;
        case 0x4a4f: setFont(u"ascii", data); break;
        case 0x4a50: setFont(u"eastAsia", data); break;
        case 0x4a51: setFont(u"hAnsi", data); break;
        case 0x4a5e: setFont(u"cs", data); break;
        case 0x286f:
            if (const auto hint = data.u8(0); hint <= 2)
                fonts[u"hint"_s] = QStringList{u"default"_s, u"eastAsia"_s, u"cs"_s}.at(hint);
            break;
        }
    }
    emitAttributes(target, u"rFonts", fonts);
    for (const auto field : {u"b", u"i", u"smallCaps", u"strike", u"color", u"sz", u"highlight", u"u", u"vertAlign"}) {
        const auto value = values.value(QString(field));
        if (!value.isEmpty())
            wordValue(target, field, value);
    }
}

QByteArray DocFormatting::stylesXml() const
{
    auto xml = wordPart(u"styles");
    auto root = xml.documentElement();
    auto defaults = wordElement(root, u"docDefaults");
    auto rPr = wordElement(wordElement(defaults, u"rPrDefault"), u"rPr");
    Attributes fonts;
    const std::array names{u"ascii", u"eastAsia", u"hAnsi"};
    for (int i = 0; i < 3; ++i) {
        const auto name = m_fonts.value(m_defaultFonts[i]);
        if (!name.isEmpty())
            fonts[QString(names[i])] = name;
    }
    emitAttributes(rPr, u"rFonts", fonts);
    wordValue(rPr, u"sz", 20);
    emitAttributes(wordElement(wordElement(defaults, u"pPrDefault"), u"pPr"), u"spacing",
                   {{u"before"_s,u"0"_s},{u"after"_s,u"0"_s},{u"line"_s,u"240"_s},{u"lineRule"_s,u"auto"_s}});
    for (int i = 0; i < m_styles.size(); ++i) {
        const auto &style = m_styles.at(i);
        if (!style.kind)
            continue;
        auto node = wordElement(root, u"style");
        wordAttr(node, u"type", style.kind == 1 ? u"paragraph"_s : u"character"_s);
        wordAttr(node, u"styleId", styleId(i));
        if (i == 0 && style.kind == 1)
            wordAttr(node, u"default", 1);
        wordValue(node, u"name", style.name);
        if (style.base >= 0 && style.base < m_styles.size() && style.base != i && m_styles.at(style.base).kind == style.kind)
            wordValue(node, u"basedOn", styleId(style.base));
        if (style.kind == 1)
            writeParagraphProperties(wordElement(node, u"pPr"), style.paragraph,
                                     style.builtin >= 1 && style.builtin <= 9 ? style.builtin - 1 : -1);
        if (!style.character.isEmpty())
            writeRunProperties(wordElement(node, u"rPr"), style.character, style.base);
    }
    return xml.toByteArray(-1);
}

bool DocFormatting::hasNumbering(int id, int level) const
{
    return level >= 0 && level < m_numberingLevels.value(id);
}

QByteArray DocFormatting::numberingXml(const BinaryWord &binary)
{
    try {
        const auto definitions = binary.table(ListsTable);
        const auto overrides = binary.table(ListOverrides);
        if (definitions.empty() || overrides.empty())
            return {};
        const auto bytes = binary.listLevels();
        QHash<quint32, QList<Level>> lists;
        const auto count = definitions.u16(0);
        if (!definitions.has(2, count * 28))
            throw Error{u".doc 列表定义不完整。"_s};
        qsizetype offset = 0;
        for (int i = 0; i < count; ++i) {
            const qsizetype at = 2 + i * 28;
            const int levelCount = definitions.u8(at + 26) & 1 ? 1 : 9;
            auto &list = lists[definitions.u32(at)];
            for (int level = 0; level < levelCount; ++level)
                list.append(readLevel(bytes, offset));
        }
        auto xml = wordPart(u"numbering");
        auto root = xml.documentElement();
        const auto countInstances = overrides.u32(0);
        offset = 4 + qsizetype(countInstances) * 16;
        if (!overrides.has(4, offset - 4))
            throw Error{u".doc 列表实例不完整。"_s};
        for (quint32 index = 0; index < countInstances; ++index) {
            const qsizetype at = 4 + qsizetype(index) * 16;
            auto list = lists.value(overrides.u32(at));
            const auto count = overrides.u8(at + 12);
            offset += 4;
            for (int i = 0; i < count; ++i) {
                const auto start = overrides.i32(offset);
                const auto flags = overrides.u8(offset + 4);
                const int level = flags & 15;
                offset += 8;
                if (flags & 0x20) {
                    auto replacement = readLevel(overrides, offset);
                    if (level < list.size())
                        list[level] = std::move(replacement);
                } else if ((flags & 0x10) && level < list.size()) {
                    list[level].start = qMax(0, start);
                }
            }
            if (list.isEmpty())
                continue;
            auto abstract = wordElement(root, u"abstractNum");
            wordAttr(abstract, u"abstractNumId", index + 1);
            for (int i = 0; i < list.size(); ++i) {
                const auto &level = list.at(i);
                auto node = wordElement(abstract, u"lvl");
                wordAttr(node, u"ilvl", i);
                wordValue(node, u"start", level.start);
                wordValue(node, u"numFmt", numberedFormat(level.format));
                if (level.legal)
                    wordElement(node, u"isLgl");
                wordValue(node, u"suff", QStringList{u"tab"_s, u"space"_s, u"nothing"_s}.value(level.suffix, u"tab"_s));
                wordValue(node, u"lvlText", level.label);
                wordValue(node, u"lvlJc", QStringList{u"left"_s, u"center"_s, u"right"_s}.value(level.alignment, u"left"_s));
                if (!level.paragraph.isEmpty())
                    writeParagraphProperties(wordElement(node, u"pPr"), level.paragraph);
                if (!level.character.isEmpty())
                    writeRunProperties(wordElement(node, u"rPr"), level.character);
            }
            m_numberingLevels.insert(index + 1, list.size());
        }
        QList<int> ids = m_numberingLevels.keys();
        std::sort(ids.begin(), ids.end());
        for (const auto id : std::as_const(ids)) {
            auto number = wordElement(root, u"num");
            wordAttr(number, u"numId", id);
            wordValue(number, u"abstractNumId", id);
        }
        return m_numberingLevels.isEmpty() ? QByteArray{} : xml.toByteArray(-1);
    } catch (const Error &) {
        m_listsIncomplete = true;
        m_numberingLevels.clear();
        return {};
    }
}

}
