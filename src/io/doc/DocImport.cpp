#include "io/doc/DocImport.h"
#include "io/doc/BinaryWord.h"
#include "io/doc/DocFormatting.h"
#include "io/doc/DocPictures.h"
#include "io/doc/DocTable.h"
#include "io/doc/DocXml.h"

#include <QFile>
#include <QImageReader>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <array>
#include <cmath>
#include <vector>

namespace LegacyDoc {
namespace {

constexpr auto WordContentType = u"application/vnd.openxmlformats-officedocument.wordprocessingml.";
constexpr auto MainPart = u"word/document.xml";
constexpr auto ContentTypesNamespace = u"http://schemas.openxmlformats.org/package/2006/content-types";

QDomDocument partRoot(QStringView name, QStringView nameSpace)
{
    QDomDocument xml;
    auto root = xml.createElement(name.toString());
    root.setAttribute(u"xmlns"_s, nameSpace.toString());
    xml.appendChild(root);
    return xml;
}

struct Relationships {
    QDomDocument xml = partRoot(u"Relationships", PackageRelationshipNamespace);
    QHash<QPair<QString, QString>, QString> ids;

    QString add(QStringView type, const QString &target, bool external = false)
    {
        const auto key = qMakePair(type.toString(), target);
        if (const auto found = ids.constFind(key); found != ids.cend())
            return *found;
        const auto id = u"rId%1"_s.arg(ids.size() + 1);
        ids.insert(key, id);
        auto node = element(xml.documentElement(), u"Relationship");
        node.setAttribute(u"Id"_s, id);
        node.setAttribute(u"Type"_s, QString(RelationshipNamespace) + u'/' + type);
        node.setAttribute(u"Target"_s, target);
        if (external)
            node.setAttribute(u"TargetMode"_s, u"External"_s);
        return id;
    }
};

struct Story {
    QDomDocument xml;
    Relationships relationships;
};

struct Band {
    QString type;
    QString id;
    bool header;
};

struct Section {
    qsizetype start;
    Properties properties;
    QList<Band> bands;
};

struct Field {
    qsizetype start;
    bool hasResult = false;
    QString instruction;
    QString link;
    QDomElement paragraph;
    QDomElement container;
};

struct ImageAsset {
    QString target;
    qint64 widthEmu = 0;
    qint64 heightEmu = 0;
};

class Import
{
public:
    explicit Import(Bytes source) : m_word(source), m_format(m_word) {}

    DocxPackage read();
    QStringList warnings() const;

private:
    QList<Section> readSections() const;
    void readBands(QList<Section> &sections, Relationships &main);
    void writeSection(QDomElement target, const Section &section) const;
    void writeStory(Story &story, QDomElement parent, qsizetype start, qsizetype end,
                    const QList<Section> &sections = {});
    QDomElement readParagraph(Story &story, qsizetype start, qsizetype end,
                              const ParagraphRun &format, QList<Field> &fields, bool startPage = false);
    void appendRun(Story &story, QDomElement paragraph, qsizetype start, qsizetype end, int style,
                   const Properties &properties, QList<Field> &fields);
    void advanceField(QList<Field> &fields, int control, qsizetype cp) const;
    QDomElement runParent(QDomElement paragraph, QList<Field> &fields, Relationships &relationships);
    void writePicture(QDomElement run, const Properties &properties, Relationships &relationships);
    void writeStoryPart(const QString &path, const QString &type, const Story &story);
    void overrideContentType(const QString &path, const QString &contentType);
    void defaultContentType(const QString &extension, const QString &contentType);

    BinaryWord m_word;
    DocFormatting m_format;
    DocxPackage m_parts;
    QDomDocument m_contentTypes = partRoot(u"Types", ContentTypesNamespace);
    QSet<QString> m_extensions;
    QHash<qsizetype, ImageAsset> m_images;
    int m_pictureId = 0;
    bool m_pictureWarnings = false;
    bool m_numberingWarnings = false;
};

void Import::overrideContentType(const QString &path, const QString &contentType)
{
    auto node = element(m_contentTypes.documentElement(), u"Override");
    node.setAttribute(u"PartName"_s, u'/' + path);
    node.setAttribute(u"ContentType"_s, contentType);
}

void Import::defaultContentType(const QString &extension, const QString &contentType)
{
    if (m_extensions.contains(extension))
        return;
    m_extensions.insert(extension);
    auto node = element(m_contentTypes.documentElement(), u"Default");
    node.setAttribute(u"Extension"_s, extension);
    node.setAttribute(u"ContentType"_s, contentType);
}

void Import::writeStoryPart(const QString &path, const QString &type, const Story &story)
{
    overrideContentType(u"word/"_s + path, QString(WordContentType) + type + u"+xml");
    m_parts.insert(u"word/"_s + path, story.xml.toByteArray(-1));
    if (!story.relationships.ids.isEmpty())
        m_parts.insert(u"word/_rels/"_s + path + u".rels", story.relationships.xml.toByteArray(-1));
}

DocxPackage Import::read()
{
    defaultContentType(u"rels"_s, u"application/vnd.openxmlformats-package.relationships+xml"_s);
    defaultContentType(u"xml"_s, u"application/xml"_s);
    Relationships root;
    root.add(u"officeDocument", QString(MainPart));
    m_parts.insert(u"_rels/.rels"_s, root.xml.toByteArray(-1));

    Story main{wordPart(u"document", true), {}};
    main.relationships.add(u"styles", u"styles.xml"_s);
    overrideContentType(u"word/styles.xml"_s, QString(WordContentType) + u"styles+xml");
    m_parts.insert(u"word/styles.xml"_s, m_format.stylesXml());
    if (const auto numbering = m_format.numberingXml(m_word); !numbering.isEmpty()) {
        main.relationships.add(u"numbering", u"numbering.xml"_s);
        overrideContentType(u"word/numbering.xml"_s, QString(WordContentType) + u"numbering+xml");
        m_parts.insert(u"word/numbering.xml"_s, numbering);
    }
    if (const auto settings = m_word.table(SettingsTable); settings.has(0, 12)) {
        auto xml = wordPart(u"settings");
        if (settings.u16(10))
            wordValue(xml.documentElement(), u"defaultTabStop", settings.u16(10));
        if (settings.u8(0) & 1)
            wordElement(xml.documentElement(), u"evenAndOddHeaders");
        // Dop97 stores the character spacing mode in DopTypography.iJustification.
        if (settings.has(90, 2)) {
            const auto compression = (settings.u16(90) >> 1) & 3;
            if (compression == 1 || compression == 2)
                wordValue(xml.documentElement(), u"characterSpacingControl",
                          compression == 1 ? u"compressPunctuation"_s : u"compressPunctuationAndJapaneseKana"_s);
        }
        main.relationships.add(u"settings", u"settings.xml"_s);
        overrideContentType(u"word/settings.xml"_s, QString(WordContentType) + u"settings+xml");
        m_parts.insert(u"word/settings.xml"_s, xml.toByteArray(-1));
    }

    auto sections = readSections();
    readBands(sections, main.relationships);
    auto body = wordElement(main.xml.documentElement(), u"body");
    writeStory(main, body, 0, m_word.bodyLength, sections);
    writeSection(wordElement(body, u"sectPr"), sections.constLast());
    writeStoryPart(u"document.xml"_s, u"document.main"_s, main);
    m_parts.insert(u"[Content_Types].xml"_s, m_contentTypes.toByteArray(-1));
    return std::move(m_parts);
}

QStringList Import::warnings() const
{
    QStringList result;
    if (m_pictureWarnings)
        result.append(u"部分图片和绘图对象"_s);
    if (m_numberingWarnings || m_format.listsIncomplete())
        result.append(u"部分自动编号"_s);
    if (m_word.hasOtherStories)
        result.append(u"脚注、尾注、批注或文本框"_s);
    if (m_word.hasObjects)
        result.append(u"嵌入对象"_s);
    return result;
}

QList<Section> Import::readSections() const
{
    QList<Section> sections;
    const auto data = m_word.table(SectionsTable);
    if (!data.empty()) {
        const Plc plc(data, 12);
        const Bytes word(m_word.word);
        for (qsizetype i = 0; i < plc.count(); ++i) {
            const auto start = plc.position(i);
            if ((!i && start != 0) || (i > 0 && (start <= plc.position(i - 1) || start > m_word.bodyLength)))
                throw Error{u".doc 节起始位置无效。"_s};
            const auto offset = plc.record(i).i32(2);
            const auto properties = offset == -1 ? Properties{}
                : readProperties(word.slice(qsizetype(offset) + 2, word.u16(offset)));
            sections.append({start, properties, {}});
        }
    }
    if (sections.isEmpty())
        sections.append({0, {}, {}});
    return sections;
}

void Import::readBands(QList<Section> &sections, Relationships &main)
{
    const auto data = m_word.table(HeadersTable);
    if (!m_word.headerLength || data.empty())
        return;
    const auto base = m_word.bodyLength + m_word.footnoteLength;
    const Plc positions(data);
    const QStringList types{u"even"_s, u"default"_s, u"even"_s, u"default"_s, u"first"_s, u"first"_s};
    int serial = 0;
    for (qsizetype section = 0; section < sections.size(); ++section) {
        for (int slot = 0; slot < 6; ++slot) {
            const auto index = 6 + section * 6 + slot;
            if (index >= positions.count())
                break;
            const auto start = positions.position(index);
            const auto end = positions.position(index + 1);
            if (start == end)
                continue;
            if (start > end || end > m_word.headerLength)
                throw Error{u".doc 页眉页脚的文本范围无效。"_s};
            const bool header = slot == 0 || slot == 1 || slot == 4;
            const auto type = header ? u"header"_s : u"footer"_s;
            const auto path = type + QString::number(++serial) + u".xml";
            Story band{wordPart(header ? u"hdr" : u"ftr", true), {}};
            writeStory(band, band.xml.documentElement(), base + start, base + end - 1);
            writeStoryPart(path, type, band);
            sections[section].bands.append({types.at(slot), main.add(type, path), header});
        }
    }
}

void Import::writeSection(QDomElement target, const Section &section) const
{
    for (const bool header : {true, false}) {
        for (const auto &band : section.bands) {
            if (band.header == header) {
                auto node = wordElement(target, header ? u"headerReference" : u"footerReference");
                wordAttr(node, u"type", band.type);
                node.setAttribute(u"r:id"_s, band.id);
            }
        }
    }
    const auto &props = section.properties;
    const auto number = [&props](quint16 code, int fallback) {
        const auto data = property(props, code);
        return data.has(0, 2) ? data.u16(0) : fallback;
    };
    const auto margin = [&props](quint16 code, int fallback) {
        const auto data = property(props, code);
        return data.has(0, 2) ? std::abs(int(data.i16(0))) : fallback;
    };
    const QStringList breaks{u"continuous"_s,u"continuous"_s,u"nextPage"_s,u"evenPage"_s,u"oddPage"_s};
    wordValue(target, u"type", breaks.value(byteProperty(props, 0x3009, 2), u"nextPage"_s));
    auto size = wordElement(target, u"pgSz");
    const auto width = number(0xb01f, 11906);
    const auto height = number(0xb020, 16838);
    wordAttr(size, u"w", width);
    wordAttr(size, u"h", height);
    if (width > height)
        wordAttr(size, u"orient", u"landscape"_s);
    auto margins = wordElement(target, u"pgMar");
    wordAttr(margins, u"top", margin(0x9023, 1440));
    wordAttr(margins, u"bottom", margin(0x9024, 1440));
    wordAttr(margins, u"left", number(0xb021, 1440));
    wordAttr(margins, u"right", number(0xb022, 1440));
    wordAttr(margins, u"header", number(0xb017, 720));
    wordAttr(margins, u"footer", number(0xb018, 720));
    wordAttr(margins, u"gutter", number(0xb025, 0));
    const QStringList formats{u"decimal"_s,u"upperRoman"_s,u"lowerRoman"_s,u"upperLetter"_s,u"lowerLetter"_s};
    auto numbering = wordElement(target, u"pgNumType");
    wordAttr(numbering, u"fmt", formats.value(byteProperty(props, 0x300e), u"decimal"_s));
    if (byteProperty(props, 0x3011) == 1) {
        const auto start = property(props, 0x7044);
        wordAttr(numbering, u"start", start.has(0, 4) ? start.u32(0) : number(0x501c, 0));
    }
    if (byteProperty(props, 0x300a) == 1)
        wordElement(target, u"titlePg");
    const auto gridType = number(0x5032, -1);
    const auto pitch = number(0x9031, 0);
    if (gridType >= 0 || pitch > 0) {
        const QStringList gridTypes{u"default"_s,u"linesAndChars"_s,u"lines"_s,u"snapToChars"_s};
        auto grid = wordElement(target, u"docGrid");
        wordAttr(grid, u"type", gridTypes.value(gridType, u"default"_s));
        if (pitch > 0)
            wordAttr(grid, u"linePitch", pitch);
    }
}

void Import::writeStory(Story &story, QDomElement parent, qsizetype start, qsizetype end,
                        const QList<Section> &sections)
{
    std::vector<DocTable> tables;
    const auto closeTables = [&](int depth) {
        while (std::ssize(tables) > depth) {
            tables.back().finish();
            tables.pop_back();
        }
    };
    QList<Field> fields;
    qsizetype paragraphStart = start;
    qsizetype sectionIndex = 0;
    bool startPage = false;
    for (qsizetype cp = start; cp < end; ++cp) {
        const auto ch = m_word.text.at(cp).unicode();
        const bool sectionEnd = sectionIndex + 1 < sections.size() && sections.at(sectionIndex + 1).start == cp + 1;
        const bool pageBreak = ch == 0x0c && !sections.isEmpty() && !sectionEnd;
        if (ch != 0x0d && ch != 0x07 && !pageBreak && !sectionEnd && cp + 1 != end)
            continue;
        const auto format = m_word.paragraphAt(cp);
        const bool inTable = byteProperty(format.properties, 0x2416) == 1;
        const bool splitPage = pageBreak && !inTable;
        if (pageBreak && inTable && cp + 1 != end)
            continue;
        if (splitPage && cp == paragraphStart && !startPage) {
            startPage = true;
            paragraphStart = cp + 1;
            continue;
        }
        const auto depthValue = property(format.properties, 0x6649);
        const auto depth = inTable ? qBound(1, depthValue.has(0, 4) ? depthValue.i32(0) : 1, 63) : 0;
        closeTables(depth);
        if (startPage && depth && tables.empty())
            wordValue(wordElement(wordElement(parent, u"p"), u"pPr"), u"pageBreakBefore", 1);
        while (std::ssize(tables) < depth) {
            auto cell = tables.empty() ? parent : tables.back().activeCell();
            tables.emplace_back(cell);
        }
        const bool rowEnd = depth && byteProperty(format.properties, depth == 1 ? 0x2417 : 0x244c) == 1;
        const bool cellEnd = depth && (depth == 1 ? ch == 0x07 : byteProperty(format.properties, 0x244b) == 1);
        const bool terminates = ch == 0x0d || ch == 0x07 || splitPage || (ch == 0x0c && sectionEnd);
        auto paragraph = readParagraph(story, paragraphStart, terminates ? cp : cp + 1, format, fields, startPage && !depth);
        startPage = splitPage;
        if (!depth) {
            parent.appendChild(paragraph);
        } else if (rowEnd) {
            if (hasParagraphContent(paragraph)) {
                tables.back().activeCell().appendChild(paragraph);
                tables.back().endCell();
            }
            tables.back().endRow(format.properties);
        } else {
            tables.back().activeCell().appendChild(paragraph);
            if (cellEnd)
                tables.back().endCell();
        }
        if (sectionEnd) {
            closeTables(0);
            auto tail = parent.lastChildElement();
            if (tail.tagName() != u"w:p" || hasParagraphContent(tail)) {
                tail = wordElement(parent, u"p");
                auto marker = wordElement(tail, u"pPr");
                wordValue(marker, u"snapToGrid", 0);
                auto spacing = wordElement(marker, u"spacing");
                wordAttr(spacing, u"before", 0);
                wordAttr(spacing, u"after", 0);
                wordAttr(spacing, u"line", 1);
                wordAttr(spacing, u"lineRule", u"exact"_s);
            }
            auto properties = tail.firstChildElement(u"w:pPr"_s);
            if (properties.isNull())
                properties = wordElement(tail, u"pPr");
            writeSection(wordElement(properties, u"sectPr"), sections.at(sectionIndex++));
        }
        paragraphStart = cp + 1;
    }
    closeTables(0);
    if (startPage) {
        auto properties = wordElement(wordElement(parent, u"p"), u"pPr");
        wordValue(properties, u"pageBreakBefore", 1);
    }
    if (parent.firstChildElement().isNull())
        wordElement(parent, u"p");
}

QDomElement Import::readParagraph(Story &story, qsizetype start, qsizetype end, const ParagraphRun &format,
                                  QList<Field> &fields, bool startPage)
{
    auto paragraph = story.xml.createElement(u"w:p"_s);
    auto pPr = wordElement(paragraph, u"pPr");
    if (m_format.hasParagraphStyle(format.style))
        wordValue(pPr, u"pStyle", styleId(format.style));
    writeParagraphProperties(pPr, format.properties);
    if (startPage) {
        auto pageBreak = pPr.firstChildElement(u"w:pageBreakBefore"_s);
        if (pageBreak.isNull()) {
            pageBreak = story.xml.createElement(u"w:pageBreakBefore"_s);
            auto after = pPr.firstChildElement();
            while (!after.isNull() && (after.tagName() == u"w:pStyle" || after.tagName() == u"w:keepNext"
                                        || after.tagName() == u"w:keepLines"))
                after = after.nextSiblingElement();
            if (after.isNull())
                pPr.appendChild(pageBreak);
            else
                pPr.insertBefore(pageBreak, after);
        }
        wordAttr(pageBreak, u"val", 1);
    }
    const auto number = property(format.properties, 0x460b);
    if (number.has(0, 2) && number.i16(0) != -1 && number.i16(0) != 0
        && !m_format.hasNumbering(std::abs(int(number.i16(0))), byteProperty(format.properties, 0x260a)))
        m_numberingWarnings = true;
    for (qsizetype cp = start; cp < end;) {
        const auto run = m_word.characterAt(cp);
        auto next = qMin(end, run.end);
        if (next < end && m_word.text.at(next).isLowSurrogate() && m_word.text.at(next - 1).isHighSurrogate())
            ++next;
        appendRun(story, paragraph, cp, next, format.style, run.properties, fields);
        cp = next;
    }
    return paragraph;
}

void Import::advanceField(QList<Field> &fields, int control, qsizetype cp) const
{
    if (control == 0x13) {
        fields.append({cp + 1});
    } else if (!fields.isEmpty() && control == 0x15) {
        fields.removeLast();
    } else if (!fields.isEmpty() && control == 0x14 && !fields.last().hasResult) {
        auto &field = fields.last();
        field.hasResult = true;
        const auto code = m_word.text.mid(field.start, cp - field.start).trimmed();
        const auto opcode = code.section(u' ', 0, 0).toUpper();
        if (opcode == u"PAGE" || opcode == u"NUMPAGES" || opcode == u"SECTIONPAGES") {
            field.instruction = code;
        } else if (opcode == u"HYPERLINK") {
            static const QRegularExpression pattern(uR"doc(^HYPERLINK\s+(?:"([^"]+)"|(\S+)))doc"_s,
                                                     QRegularExpression::CaseInsensitiveOption);
            const auto match = pattern.match(code);
            const auto url = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
            const auto scheme = QUrl(url).scheme().toLower();
            if (scheme == u"https" || scheme == u"http" || scheme == u"mailto")
                field.link = url;
        }
    }
}

QDomElement Import::runParent(QDomElement paragraph, QList<Field> &fields, Relationships &relationships)
{
    if (fields.isEmpty())
        return paragraph;
    auto &field = fields.last();
    if (field.instruction.isEmpty() && field.link.isEmpty())
        return paragraph;
    if (field.container.isNull() || field.paragraph != paragraph) {
        field.paragraph = paragraph;
        if (field.link.isEmpty()) {
            field.container = wordElement(paragraph, u"fldSimple");
            wordAttr(field.container, u"instr", field.instruction);
        } else {
            field.container = wordElement(paragraph, u"hyperlink");
            field.container.setAttribute(u"r:id"_s, relationships.add(u"hyperlink", field.link, true));
        }
    }
    return field.container;
}

void Import::appendRun(Story &story, QDomElement paragraph, qsizetype start, qsizetype end, int style,
                       const Properties &properties, QList<Field> &fields)
{
    const auto visible = [&] { return std::none_of(fields.cbegin(), fields.cend(), [](const Field &f) { return !f.hasResult; }); };
    const auto run = [&] {
        auto target = wordElement(runParent(paragraph, fields, story.relationships), u"r");
        if (!properties.isEmpty())
            m_format.writeRunProperties(wordElement(target, u"rPr"), properties, style);
        return target;
    };
    const auto writeText = [&](QString content) {
        if (content.isEmpty() || !visible())
            return;
        auto text = wordElement(run(), u"t");
        text.setAttribute(u"xml:space"_s, u"preserve"_s);
        text.appendChild(story.xml.createTextNode(content));
    };
    auto chunk = start;
    for (auto cp = start; cp < end; ++cp) {
        const auto ch = m_word.text.at(cp).unicode();
        if (ch >= 32 && ch != 0xfffe && ch != 0xffff)
            continue;
        writeText(m_word.text.mid(chunk, cp - chunk));
        chunk = cp + 1;
        if (ch >= 0x13 && ch <= 0x15) {
            advanceField(fields, ch, cp);
            continue;
        }
        if (!visible())
            continue;
        switch (ch) {
        case 0x01:
            if (byteProperty(properties, 0x0806) != 1)
                writePicture(run(), properties, story.relationships);
            break;
        case 0x08: m_pictureWarnings = true; break;
        case 0x09: wordElement(run(), u"tab"); break;
        case 0x0b: case 0x0c: wordElement(run(), u"br"); break;
        case 0x1e: writeText(u"\u2011"_s); break;
        case 0x1f: writeText(u"\u00ad"_s); break;
        }
    }
    writeText(m_word.text.mid(chunk, end - chunk));
}

void Import::writePicture(QDomElement run, const Properties &properties, Relationships &relationships)
{
    const auto location = property(properties, 0x6a03);
    const auto offset = location.has(0, 4) && byteProperty(properties, 0x0856) != 1 ? location.i32(0) : -1;
    auto found = m_images.constFind(offset);
    if (found == m_images.cend()) {
        ImageAsset asset;
        if (offset >= 0) {
            auto picture = readInlinePicture(m_word.data, m_word.word, offset);
            if (!picture.bytes.isEmpty()) {
                const auto &ext = picture.extension;
                auto type = u"image/"_s + ext;
                if (ext == u"jpg")
                    type = u"image/jpeg"_s;
                else if (ext == u"tif")
                    type = u"image/tiff"_s;
                else if (ext == u"emf" || ext == u"wmf")
                    type = u"image/x-"_s + ext;
                defaultContentType(ext, type);
                if (ext != u"emf" && !QImageReader::supportedImageFormats().contains(ext.toLatin1()))
                    m_pictureWarnings = true;
                asset = {u"media/image%1.%2"_s.arg(m_images.size() + 1).arg(ext), picture.widthEmu, picture.heightEmu};
                m_parts.insert(u"word/"_s + asset.target, std::move(picture.bytes));
            }
        }
        found = m_images.insert(offset, asset);
    }
    if (found->target.isEmpty()) {
        m_pictureWarnings = true;
        run.parentNode().removeChild(run);
        return;
    }
    const auto extent = [&found](QDomElement node) {
        node.setAttribute(u"cx"_s, found->widthEmu);
        node.setAttribute(u"cy"_s, found->heightEmu);
    };
    auto inlineNode = element(wordElement(run, u"drawing"), u"wp:inline");
    extent(element(inlineNode, u"wp:extent"));
    auto docPr = element(inlineNode, u"wp:docPr");
    docPr.setAttribute(u"id"_s, ++m_pictureId);
    docPr.setAttribute(u"name"_s, u"图片 %1"_s.arg(m_pictureId));
    auto graphic = element(element(inlineNode, u"a:graphic"), u"a:graphicData");
    graphic.setAttribute(u"uri"_s, QString(PictureNamespace));
    auto pic = element(graphic, u"pic:pic");
    auto nvPr = element(pic, u"pic:nvPicPr");
    auto cNvPr = element(nvPr, u"pic:cNvPr");
    cNvPr.setAttribute(u"id"_s, 0);
    cNvPr.setAttribute(u"name"_s, u"图片"_s);
    element(nvPr, u"pic:cNvPicPr");
    auto fill = element(pic, u"pic:blipFill");
    element(fill, u"a:blip").setAttribute(u"r:embed"_s, relationships.add(u"image", found->target));
    element(element(fill, u"a:stretch"), u"a:fillRect");
    auto shape = element(pic, u"pic:spPr");
    auto transform = element(shape, u"a:xfrm");
    auto offsetNode = element(transform, u"a:off");
    offsetNode.setAttribute(u"x"_s, 0);
    offsetNode.setAttribute(u"y"_s, 0);
    extent(element(transform, u"a:ext"));
    auto geometry = element(shape, u"a:prstGeom");
    geometry.setAttribute(u"prst"_s, u"rect"_s);
    element(geometry, u"a:avLst");
}

}

bool importFile(const QString &path, DocxPackage &parts, QStringList &warnings, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return false;
    }
    try {
        Import importer(bytes);
        auto output = importer.read();
        warnings = importer.warnings();
        parts = std::move(output);
        return true;
    } catch (const Error &failure) {
        error = failure.message;
        return false;
    }
}

}
