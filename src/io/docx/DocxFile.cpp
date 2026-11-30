#include "io/docx/DocxFile.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxParagraph.h"
#include "io/docx/DocxXml.h"
#include "io/docx/table/DocxTable.h"
#include "io/zip/ZipPackage.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include "model/style/GalleryStyles.h"
#include <algorithm>
#include <QDomDocument>
#include <QSet>
#include <QTextBlock>
#include <QUrl>

using namespace Docx;
using namespace Qt::StringLiterals;

namespace {

const QString PackageRelsNs = u"http://schemas.openxmlformats.org/package/2006/relationships"_s;
const QString MainPart = u"word/document.xml"_s;

qsizetype countTextCharacters(QStringView text)
{
    qsizetype count = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto ch = text.at(i);
        if (ch.isSpace() || ch == QChar(0xfeff) || ch == QChar::ObjectReplacementCharacter)
            continue;
        if (ch.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
            ++i;
        ++count;
    }
    return count;
}

qsizetype countProtectedCharacters(const QDomElement &element)
{
    if (isWord(element, u"del") || isWord(element, u"moveFrom"))
        return 0;
    if (isWord(element, u"t"))
        return countTextCharacters(element.text());
    if (localName(element.tagName()) == u"AlternateContent"
        && elementNamespace(element) == u"http://schemas.openxmlformats.org/markup-compatibility/2006")
        return countProtectedCharacters(element.firstChildElement());
    qsizetype count = 0;
    for (auto node = element.firstChildElement(); !node.isNull(); node = node.nextSiblingElement())
        count += countProtectedCharacters(node);
    return count;
}

const QByteArray DefaultContentTypes = R"(<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
  <Default Extension="xml" ContentType="application/xml"/>
  <Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
</Types>)";
const QByteArray DefaultRelationships = R"(<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
</Relationships>)";
const QByteArray DefaultDocument = R"(<?xml version="1.0" encoding="UTF-8"?>
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:body>
    <w:p/>
    <w:sectPr>
      <w:pgSz w:w="11906" w:h="16838"/>
      <w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440" w:header="720" w:footer="720" w:gutter="0"/>
    </w:sectPr>
  </w:body>
</w:document>)";

struct PartRelationships
{
    QHash<QString, QString> firstByType;
    QHash<QString, QHash<QString, QString>> partsById;

    QString find(const QString &type, const QString &id = {}) const
    {
        if (id.isEmpty())
            return firstByType.value(type);
        const auto matches = partsById.constFind(type);
        return matches == partsById.cend() ? QString{} : matches->value(id);
    }
};

PartRelationships readRelationships(const ZipPackage &parts, const QString &source)
{
    const qsizetype slash = source.lastIndexOf(u'/');
    const QString base = source.left(slash + 1);
    const QString rels = base + u"_rels/"_s + source.mid(slash + 1) + u".rels"_s;
    QDomDocument xml;
    if (!readXml(xml, parts.value(rels)))
        return {};
    PartRelationships result;
    for (auto rel = xml.documentElement().firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement()) {
        const auto tag = rel.tagName();
        if (elementNamespace(rel) != PackageRelsNs || localName(tag) != u"Relationship"
            || rel.attribute(u"TargetMode"_s) == u"External")
            continue;
        const auto qualifiedType = rel.attribute(u"Type"_s);
        const auto slash = qualifiedType.lastIndexOf(u'/');
        if (slash < 0)
            continue;
        const auto type = qualifiedType.mid(slash + 1);
        const QString target = QUrl::fromPercentEncoding(rel.attribute(u"Target"_s).toUtf8());
        const QString path = QDir::cleanPath(target.startsWith(u'/') ? target.mid(1) : base + target);
        if (!parts.contains(path))
            continue;
        if (!result.firstByType.contains(type))
            result.firstByType.insert(type, path);
        const auto id = rel.attribute(u"Id"_s);
        auto &byId = result.partsById[type];
        if (!byId.contains(id))
            byId.insert(id, path);
    }
    return result;
}

std::shared_ptr<const Story> readPageBand(const QByteArray &part, QStringView path, StoryKind kind, const Styles &styles)
{
    QDomDocument xml;
    if (!readXml(xml, part) || !isWord(xml.documentElement(), kind == StoryKind::Header ? u"hdr" : u"ftr"))
        return {};
    auto band = std::make_shared<Story>();
    band->kind = kind;
    band->partName = path.toString();
    const auto root = xml.documentElement();
    for (auto item = root.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (!isWord(item, u"p"))
            continue;
        Paragraph paragraph;
        const auto properties = child(item, u"pPr");
        readParagraphStyle(styles, properties, paragraph);
        paragraph.format.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
        const auto border = child(child(properties, u"pBdr"), u"bottom");
        const auto style = attr(border, u"val");
        if (style == u"single") {
            paragraph.bottomBorder.color = wordColor(attr(border, u"color"));
            if (!paragraph.bottomBorder.color.isValid())
                paragraph.bottomBorder.color = Qt::black;
            paragraph.bottomBorder.width = qBound(1, integer(border, u"sz", 4), 96) / 6.0;
            paragraph.bottomBorder.offset = qBound(0, integer(border, u"space", 0), 31) * (96.0 / 72.0);
            paragraph.format.setBottomMargin(qMax(paragraph.format.bottomMargin(),
                                                  paragraph.bottomBorder.offset + paragraph.bottomBorder.width));
        }
        paragraph.runs = readDisplayRuns(item, styles, paragraph.textFormat);
        band->blocks.append(std::move(paragraph));
    }
    return band;
}

QString relationshipId(const QDomElement &reference)
{
    const auto attributes = reference.attributes();
    for (int i = 0; i < attributes.count(); ++i) {
        const auto attribute = attributes.item(i).toAttr();
        const auto name = attribute.nodeName();
        const auto prefix = prefixOf(name);
        if (localName(name) != u"id" || prefix.isEmpty())
            continue;
        const auto ns = resolveNamespace(reference, prefix);
        if (ns == u"http://schemas.openxmlformats.org/officeDocument/2006/relationships"
            || ns == u"http://purl.oclc.org/ooxml/officeDocument/relationships")
            return attribute.value();
    }
    return {};
}

PageSection readSection(const QDomElement &properties, const PageSection &previous, const QDomElement &settings)
{
    auto section = previous;
    const auto page = child(properties, u"pgSz");
    if (section.paper.isEmpty()) {
        section.paper = QSizeF(11906 * Twip, 16838 * Twip);
        section.margins = QMarginsF(96, 96, 96, 96);
    }
    const auto measure = [](const QDomElement &element, QStringView key, qreal fallback) {
        return integer(element, key, qRound(fallback / Twip)) * Twip;
    };
    section.paper = QSizeF(qBound(96.0, measure(page, u"w", section.paper.width()), 2112.0),
                           qBound(96.0, measure(page, u"h", section.paper.height()), 2112.0));
    const auto margins = child(properties, u"pgMar");
    section.margins = QMarginsF(qMax(0.0, measure(margins, u"left", section.margins.left())),
                               measure(margins, u"top", section.margins.top()),
                               qMax(0.0, measure(margins, u"right", section.margins.right())),
                               measure(margins, u"bottom", section.margins.bottom()));
    section.headerDistance = qBound(0.0, measure(margins, u"header", section.headerDistance), section.paper.height());
    section.footerDistance = qBound(0.0, measure(margins, u"footer", section.footerDistance), section.paper.height());
    section.gutter = qMax(0.0, measure(margins, u"gutter", section.gutter));
    section.mirrorMargins = enabled(child(settings, u"mirrorMargins"));
    section.gutterPosition = !section.mirrorMargins && enabled(child(settings, u"gutterAtTop"))
        ? GutterPosition::Top : enabled(child(properties, u"rtlGutter")) ? GutterPosition::Right : GutterPosition::Left;
    const auto type = attr(child(properties, u"type"), u"val");
    section.start = type == u"continuous" || type == u"nextColumn" ? SectionStart::Continuous
        : type == u"evenPage" ? SectionStart::EvenPage : type == u"oddPage" ? SectionStart::OddPage
        : SectionStart::NextPage;
    section.differentFirst = enabled(child(properties, u"titlePg"));
    section.differentEven = enabled(child(settings, u"evenAndOddHeaders"));
    const auto numbering = child(properties, u"pgNumType");
    section.firstPageNumber = qMax(-1, integer(numbering, u"start", -1));
    section.numberFormat = attr(numbering, u"fmt");
    return section;
}

}

struct DocxFile::Data
{
    ZipPackage parts;
    QString mainPart = MainPart;
    QDomDocument document;
    QDomDocument styles;
    QHash<QString, GalleryStyle> addedStyles;
    QSet<int> addedNumbering;
    QList<BlockSource> blocks;
    QList<RunSource> runs;
    qsizetype protectedCount = 0;
    Document model;
    QList<Table> previews;
    QList<TableSource> editableTables;
    bool hasSignatures = false;
    bool bandsModified = false;
    int bandRevision = 0;

    void readModel();
};

namespace {

constexpr int BandField = QTextFormat::UserProperty + 21;

struct BandFieldSource
{
    QList<QDomElement> elements;
    QString label;
};

bool editableBand(const QDomDocument &xml, const Styles &styles, Story &story,
                  QList<BlockSource> &blocks, QList<RunSource> &runs, QList<BandFieldSource> &fields)
{
    const auto root = xml.documentElement();
    if (!isWord(root, u"hdr") && !isWord(root, u"ftr"))
        return false;
    story.kind = isWord(root, u"hdr") ? StoryKind::Header : StoryKind::Footer;
    for (auto item = root.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (!isWord(item, u"p"))
            return false;
        Paragraph paragraph;
        readParagraphStyle(styles, child(item, u"pPr"), paragraph);
        for (auto node = item.firstChildElement(); !node.isNull();) {
            if (isWord(node, u"pPr")) {
                node = node.nextSiblingElement();
                continue;
            }
            BandFieldSource field;
            QString instruction;
            if (isWord(node, u"fldSimple")) {
                instruction = attr(node, u"instr");
                field.elements.append(node);
                node = node.nextSiblingElement();
            } else if (isWord(node, u"r") && attr(child(node, u"fldChar"), u"fldCharType") == u"begin") {
                int depth = 0;
                do {
                    if (!isWord(node, u"r"))
                        return false;
                    const auto type = attr(child(node, u"fldChar"), u"fldCharType");
                    if (type == u"begin")
                        ++depth;
                    else if (type == u"end")
                        --depth;
                    if (const auto code = child(node, u"instrText"); !code.isNull())
                        instruction += code.text();
                    field.elements.append(node);
                    node = node.nextSiblingElement();
                } while (depth > 0);
            } else {
                if (!isWord(node, u"r"))
                    return false;
                auto single = item.cloneNode(false).toElement();
                single.appendChild(node.cloneNode(true));
                if (!simpleParagraph(single, styles) || !child(node, u"drawing").isNull())
                    return false;
                auto plain = readEditableRuns(single, styles, paragraph.textFormat, runs);
                if (!plain.isEmpty())
                    runs.last().element = node;
                paragraph.runs.append(std::move(plain));
                node = node.nextSiblingElement();
                continue;
            }
            const auto code = instruction.trimmed().section(u' ', 0, 0).toUpper();
            field.label = code == u"PAGE" ? u"〔页码〕"_s
                : code == u"NUMPAGES" ? u"〔总页数〕"_s
                : code == u"SECTIONPAGES" ? u"〔节页数〕"_s : u"〔域〕"_s;
            auto format = paragraph.textFormat;
            format.setBackground(QColor(u"#e1edfc"_s));
            format.setProperty(BandField, int(fields.size()));
            paragraph.runs.append({field.label, format});
            fields.append(std::move(field));
        }
        paragraph.sourceIndex = int(blocks.size());
        blocks.append({item, paragraph});
        story.blocks.append(std::move(paragraph));
    }
    return true;
}

std::optional<Paragraph> restoreBandFields(const Paragraph &input, const QList<BandFieldSource> &fields, QSet<int> &used)
{
    Paragraph paragraph = input;
    paragraph.runs.clear();
    for (const auto &run : input.runs) {
        if (!run.format.hasProperty(BandField)) {
            paragraph.runs.append(run);
            continue;
        }
        const int index = run.format.intProperty(BandField);
        if (index < 0 || index >= fields.size() || used.contains(index))
            return {};
        const auto &field = fields.at(index);
        const auto marker = run.text.indexOf(field.label);
        if (marker < 0)
            return {};
        used.insert(index);
        auto text = run;
        text.format.clearProperty(BandField);
        text.format.clearBackground();
        if (marker > 0) {
            text.text = run.text.left(marker);
            paragraph.runs.append(text);
        }
        auto placeholder = run;
        placeholder.text = field.label;
        paragraph.runs.append(placeholder);
        if (marker + field.label.size() < run.text.size()) {
            text.text = run.text.mid(marker + field.label.size());
            paragraph.runs.append(text);
        }
    }
    return paragraph;
}

}

bool DocxFile::populateEditableBand(const QString &part, QTextDocument &document) const
{
    if (m_data->hasSignatures)
        return false;
    QDomDocument xml;
    Story story;
    QList<BlockSource> blocks;
    QList<RunSource> runs;
    QList<BandFieldSource> fields;
    if (!readXml(xml, m_data->parts.value(part)) || !editableBand(xml, Styles(m_data->styles), story, blocks, runs, fields))
        return false;
    DocumentAdapter::populateFragment(document, story);
    document.setModified(false);
    return true;
}

bool DocxFile::updateBand(const QString &part, const QTextDocument &document)
{
    auto &data = *m_data;
    QDomDocument xml;
    Story original;
    QList<BlockSource> blocks;
    QList<RunSource> runs;
    QList<BandFieldSource> fields;
    const Styles styles(data.styles);
    const auto edited = DocumentAdapter::captureBody(document, {}, part);
    if (data.hasSignatures || !edited || !readXml(xml, data.parts.value(part))
        || !editableBand(xml, styles, original, blocks, runs, fields))
        return false;
    auto root = xml.documentElement();
    for (const auto &source : blocks)
        root.removeChild(source.element);
    PictureWriter pictures(data.parts, part, xml);
    QSet<int> used;
    QSet<int> usedFields;
    for (const auto &entry : edited->blocks) {
        const auto *paragraph = std::get_if<Paragraph>(&entry);
        if (!paragraph || std::ranges::any_of(paragraph->runs, [](const Run &run) { return bool(run.picture); }))
            return false;
        const int index = paragraph->sourceIndex;
        const auto *source = index >= 0 && index < blocks.size() ? &blocks.at(index) : nullptr;
        const auto restored = restoreBandFields(*paragraph, fields, usedFields);
        if (!restored)
            return false;
        auto node = writeParagraph(xml, *restored, source, !used.contains(index), runs, pictures);
        if (node.isNull())
            return false;
        auto runNode = node.firstChildElement();
        if (isWord(runNode, u"pPr"))
            runNode = runNode.nextSiblingElement();
        for (const auto &run : restored->runs) {
            const auto next = runNode.nextSiblingElement();
            if (run.format.hasProperty(BandField)) {
                for (const auto &original : fields.at(run.format.intProperty(BandField)).elements)
                    node.insertBefore(xml.importNode(original, true), runNode);
                node.removeChild(runNode);
            }
            runNode = next;
        }
        used.insert(index);
        root.appendChild(node);
    }
    if (usedFields.size() != fields.size())
        return false;
    const auto bytes = xml.toByteArray(-1);
    const auto replacement = readPageBand(bytes, part, original.kind, styles);
    if (!replacement)
        return false;
    for (auto &section : data.model.sections) {
        auto &bands = original.kind == StoryKind::Header ? section.headers : section.footers;
        for (auto &band : bands) {
            if (band && band->partName == part)
                band = replacement;
        }
    }
    data.parts.insert(part, bytes);
    data.bandsModified = true;
    ++data.bandRevision;
    return true;
}

bool DocxFile::hasBandChanges() const { return m_data->bandsModified; }
int DocxFile::bandRevision() const { return m_data->bandRevision; }

void DocxFile::markBandsSaved() { m_data->bandsModified = false; }

DocxFile::DocxFile() : m_data(std::make_unique<Data>())
{
    m_data->parts.insert(u"[Content_Types].xml"_s, DefaultContentTypes);
    m_data->parts.insert(u"_rels/.rels"_s, DefaultRelationships);
    m_data->parts.insert(MainPart, DefaultDocument);
    readXml(m_data->document, DefaultDocument);
    m_data->readModel();
}

DocxFile::~DocxFile() = default;

bool DocxFile::open(const QString &path, QString &error)
{
    auto incoming = std::make_unique<Data>();
    if (!readZip(path, incoming->parts, error))
        return false;
    incoming->mainPart = readRelationships(incoming->parts, {}).find(u"officeDocument"_s);
    if (incoming->mainPart.isEmpty()
        || !readXml(incoming->document, incoming->parts.value(incoming->mainPart))
        || !isWord(incoming->document.documentElement(), u"document")
        || child(incoming->document.documentElement(), u"body").isNull()) {
        error = u"找不到有效的 DOCX 正文。"_s;
        return false;
    }
    const auto styles = readRelationships(incoming->parts, incoming->mainPart).find(u"styles"_s);
    if (!styles.isEmpty())
        readXml(incoming->styles, incoming->parts.value(styles));
    for (auto it = incoming->parts.cbegin(); it != incoming->parts.cend(); ++it)
        incoming->hasSignatures |= it.key().startsWith(u"_xmlsignatures/");
    incoming->readModel();
    m_data = std::move(incoming);
    return true;
}

void DocxFile::Data::readModel()
{
    const auto body = child(document.documentElement(), u"body");
    QHash<QString, PartRelationships> links;
    const auto relationship = [&](const QString &source, const QString &type, const QString &id = QString{}) {
        auto entry = links.constFind(source);
        if (entry == links.cend())
            entry = links.insert(source, readRelationships(parts, source));
        return entry->find(type, id);
    };
    QHash<QString, QImage> images;
    const auto imageLoader = [&](const QString &source) -> ImageLoader {
        return [&, source](const QString &id) {
            if (id.isEmpty())
                return QImage{};
            const auto part = relationship(source, u"image"_s, id);
            if (part.isEmpty())
                return QImage{};
            auto image = images.constFind(part);
            if (image == images.cend())
                image = images.insert(part, QImage::fromData(parts.value(part)));
            return image.value();
        };
    };
    Styles styleReader(styles);
    styleReader.loadImage = imageLoader(mainPart);
    QHash<QString, QString> hyperlinks;
    const auto relPart = QFileInfo(mainPart).path() + u"/_rels/"_s + QFileInfo(mainPart).fileName() + u".rels"_s;
    QDomDocument relationships;
    if (readXml(relationships, parts.value(QDir::cleanPath(relPart)))) {
        for (auto rel = relationships.documentElement().firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement()) {
            if (rel.attribute(u"TargetMode"_s) == u"External" && rel.attribute(u"Type"_s).endsWith(u"/hyperlink"))
                hyperlinks.insert(rel.attribute(u"Id"_s), rel.attribute(u"Target"_s));
        }
    }
    styleReader.loadLink = [&hyperlinks](const QString &id) { return hyperlinks.value(id); };
    model.styles = styleReader.model;
    QDomDocument numbering;
    if (readXml(numbering, parts.value(relationship(mainPart, u"numbering"_s))))
        model.numbering = readNumbering(numbering);
    model.body.partName = mainPart;
    QDomDocument settings;
    readXml(settings, parts.value(relationship(mainPart, u"settings"_s)));
    const auto preferences = settings.documentElement();
    const int tabStop = integer(child(preferences, u"defaultTabStop"), u"val", 720);
    model.settings.defaultTabStop = (tabStop > 0 ? qMin(tabStop, 14400) : 720) * Twip;
    auto percent = attr(child(preferences, u"zoom"), u"percent");
    if (percent.endsWith(u'%'))
        percent.chop(1);
    model.settings.savedZoom = percent.toInt();

    QHash<QString, std::shared_ptr<const Story>> bandsByPart;
    const auto addSection = [&](const QDomElement &properties) {
        auto section = readSection(properties, model.sections.isEmpty() ? PageSection{} : model.sections.last(), preferences);
        for (auto reference = properties.firstChildElement(); !reference.isNull(); reference = reference.nextSiblingElement()) {
            const bool header = isWord(reference, u"headerReference");
            if (!header && !isWord(reference, u"footerReference"))
                continue;
            const auto id = relationshipId(reference);
            if (id.isEmpty())
                continue;
            const auto part = relationship(mainPart, header ? u"header"_s : u"footer"_s, id);
            if (!bandsByPart.contains(part)) {
                auto bandStyles = styleReader;
                bandStyles.loadImage = imageLoader(part);
                bandStyles.loadLink = {};
                bandsByPart.insert(part, readPageBand(parts.value(part), part,
                                                      header ? StoryKind::Header : StoryKind::Footer, bandStyles));
            }
            const auto slot = attr(reference, u"type");
            const auto type = slot == u"first" ? HeaderFooterType::First : slot == u"even" ? HeaderFooterType::Even
                : HeaderFooterType::Default;
            (header ? section.headers : section.footers)[int(type)] = bandsByPart.value(part);
        }
        model.sections.append(std::move(section));
    };

    for (auto item = body.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, u"sectPr"))
            continue;
        const bool isTable = isWord(item, u"tbl");
        auto table = isTable ? readTable(item, styleReader, mainPart) : Table{};
        if (isTable && isEditableTable(item, table, styleReader)) {
            bindEditableTable(table, item, styleReader, editableTables, blocks, runs);
            model.body.blocks.append(std::make_shared<const Table>(std::move(table)));
            continue;
        }

        Paragraph paragraph;
        paragraph.sourceIndex = int(blocks.size());
        blocks.append({item, {}});
        const auto properties = child(item, u"pPr");
        readParagraphStyle(styleReader, properties, paragraph);
        const bool isParagraph = isWord(item, u"p");
        const auto section = child(properties, u"sectPr");
        paragraph.endsSection = isParagraph && !section.isNull();
        if (paragraph.endsSection)
            addSection(section);
        const bool pageBreak = isParagraph && containsPageBreak(item);
        if (pageBreak)
            paragraph.format.setPageBreakPolicy(paragraph.format.pageBreakPolicy() | QTextFormat::PageBreak_AlwaysAfter);
        const bool simple = isParagraph && simpleParagraph(item, styleReader);
        if (simple) {
            paragraph.runs = readEditableRuns(item, styleReader, paragraph.textFormat, runs);
        } else {
            auto display = isParagraph ? readDisplayRuns(item, styleReader, paragraph.textFormat) : QList<Run>{};
            if (std::ranges::any_of(display, [](const Run &run) { return bool(run.picture); })) {
                paragraph.runs = std::move(display);
            } else {
                QString preview;
                previewText(item, preview);
                if (!(pageBreak && preview.isEmpty())) {
                    const auto kind = isTable ? u"表格"_s : paragraph.endsSection ? u"分节"_s : u"复杂内容"_s;
                    auto format = paragraph.textFormat;
                    format.setForeground(QColor(u"#566987"_s));
                    format.setFontItalic(true);
                    paragraph.runs.append({preview.isEmpty() ? u"［%1］"_s.arg(kind)
                                                            : u"［%1］%2"_s.arg(kind, preview), format});
                }
            }
        }
        if (simple && !paragraph.endsSection) {
            model.body.blocks.append(std::move(paragraph));
        } else {
            ++protectedCount;
            blocks[paragraph.sourceIndex].protectedContent = true;
            blocks[paragraph.sourceIndex].protectedCharacters = countProtectedCharacters(item);
            const auto kind = isTable ? ProtectedBlockKind::Table
                : paragraph.endsSection ? ProtectedBlockKind::SectionEnd : ProtectedBlockKind::Unsupported;
            auto previewTable = table.isEmpty() ? nullptr : std::make_shared<const Table>(std::move(table));
            model.body.blocks.append(ProtectedBlock{std::move(paragraph), std::move(previewTable), kind});
        }
    }
    addSection(child(body, u"sectPr"));
}

void DocxFile::populate(QTextDocument &document)
{
    auto &data = *m_data;
    data.previews = DocumentAdapter::populate(data.model, document);
    for (auto block = document.firstBlock(); block.isValid(); block = block.next()) {
        if (!block.blockFormat().hasProperty(DocumentAdapter::SourceBlock))
            continue;
        auto paragraph = DocumentAdapter::captureParagraph(block);
        data.blocks[paragraph.sourceIndex].snapshot = std::move(paragraph);
    }
}

static QDomElement addWordValue(QDomDocument &xml, QDomElement &parent, QStringView tag, const QString &value)
{
    auto element = createWord(xml, tag);
    setAttr(element, u"val", value);
    parent.appendChild(element);
    return element;
}

static QString ensureDocumentPart(ZipPackage &parts, const QString &source, const QString &type, bool strict)
{
    const auto existing = readRelationships(parts, source).find(type);
    if (!existing.isEmpty())
        return existing;
    const qsizetype slash = source.lastIndexOf(u'/');
    const auto base = source.left(slash + 1);
    QString target = type + u".xml"_s;
    for (int i = 1; parts.contains(base + target); ++i)
        target = type + QString::number(i) + u".xml"_s;
    const auto path = base + target;
    const auto relsPath = base + u"_rels/"_s + source.mid(slash + 1) + u".rels"_s;
    QDomDocument rels;
    if (!readXml(rels, parts.value(relsPath)))
        rels.appendChild(rels.createElementNS(PackageRelsNs, u"Relationships"_s));
    auto root = rels.documentElement();
    QSet<QString> ids;
    for (auto rel = root.firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement())
        ids.insert(rel.attribute(u"Id"_s));
    QString id = u"rId1"_s;
    for (int i = 2; ids.contains(id); ++i)
        id = u"rId"_s + QString::number(i);
    auto relation = rels.createElementNS(PackageRelsNs, u"Relationship"_s);
    relation.setAttribute(u"Id"_s, id);
    relation.setAttribute(u"Type"_s, (strict ? u"http://purl.oclc.org/ooxml/officeDocument/relationships/"_s
                                          : u"http://schemas.openxmlformats.org/officeDocument/2006/relationships/"_s) + type);
    relation.setAttribute(u"Target"_s, target);
    root.appendChild(relation);
    parts.insert(relsPath, rels.toByteArray(-1));

    QDomDocument types;
    if (!readXml(types, parts.value(u"[Content_Types].xml"_s)))
        readXml(types, DefaultContentTypes);
    auto typesRoot = types.documentElement();
    auto content = types.createElementNS(elementNamespace(typesRoot), u"Override"_s);
    content.setAttribute(u"PartName"_s, u"/"_s + path);
    content.setAttribute(u"ContentType"_s,
                         u"application/vnd.openxmlformats-officedocument.wordprocessingml."_s + type + u"+xml"_s);
    typesRoot.appendChild(content);
    parts.insert(u"[Content_Types].xml"_s, types.toByteArray(-1));
    return path;
}

static QDomDocument readOrCreatePart(const QByteArray &bytes, const QString &ns, const QString &tag)
{
    QDomDocument xml;
    if (!readXml(xml, bytes))
        xml.appendChild(xml.createElementNS(ns, u"w:"_s + tag));
    return xml;
}

Paragraph DocxFile::galleryStyle(const GalleryStyle &preset)
{
    auto &data = *m_data;
    auto &sheet = data.model.styles;
    const auto kind = preset.character ? StyleKind::Character : StyleKind::Paragraph;
    QString id = preset.id.toString();
    const auto normalized = [](QStringView value) {
        QString name = value.toString().toCaseFolded();
        name.remove(u' ');
        return name;
    };
    if (sheet.definitions.value(id).kind != kind) {
        for (auto it = sheet.definitions.cbegin(); it != sheet.definitions.cend(); ++it) {
            if (it->kind == kind && (normalized(it->name) == normalized(preset.name)
                || normalized(it->name) == normalized(preset.label))) {
                id = it.key();
                break;
            }
        }
        if (preset.id == u"Normal" && sheet.definitions.value(id).kind != kind && !sheet.defaultParagraph.isEmpty())
            id = sheet.defaultParagraph;
    }
    if (sheet.definitions.value(id).kind != kind) {
        const QString stem = id;
        for (int i = 1; sheet.definitions.contains(id); ++i)
            id = stem + QString::number(i);
        sheet.definitions.insert(id, {kind, preset.name.toString(), {}, {}, false});
        data.addedStyles.insert(id, preset);
    }
    Paragraph result;
    if (!preset.character) {
        result.format = sheet.paragraphDefaults;
        result.textFormat = sheet.runDefaults;
    }
    if (const auto generated = data.addedStyles.constFind(id); generated != data.addedStyles.cend()) {
        result.format.merge(generated->paragraphFormat());
        result.textFormat.merge(generated->textFormat());
    } else {
        Styles(data.styles).apply(id, preset.character ? nullptr : &result, result.textFormat);
    }
    if (preset.character) {
        result.textFormat.setProperty(DocumentBlock::CharacterStyle, id);
    } else {
        result.format.setProperty(DocumentBlock::ParagraphStyle, id);
        if (result.numbering) {
            result.format.setProperty(DocumentBlock::NumberingId, result.numbering->id);
            result.format.setProperty(DocumentBlock::NumberingLevel, result.numbering->level);
        }
    }
    return result;
}

int DocxFile::defineNumbering(QHash<int, NumberingLevel> levels, const QString &name)
{
    auto &data = *m_data;
    for (int existing : data.addedNumbering)
        if (data.model.numbering.lists.value(existing) == levels && data.model.numbering.names.value(existing) == name)
            return existing;
    int id = 1;
    while (data.model.numbering.lists.contains(id))
        ++id;
    data.model.numbering.lists.insert(id, std::move(levels));
    if (!name.isEmpty())
        data.model.numbering.names.insert(id, name);
    data.addedNumbering.insert(id);
    return id;
}

static void writeGeneratedStyles(QDomDocument &xml, const QHash<QString, GalleryStyle> &styles, PictureWriter &pictures)
{
    auto root = xml.documentElement();
    auto ids = styles.keys();
    std::sort(ids.begin(), ids.end());
    for (const auto &id : ids) {
        const auto &preset = styles.value(id);
        auto element = createWord(xml, u"style");
        setAttr(element, u"styleId", id);
        setAttr(element, u"type", preset.character ? u"character"_s : u"paragraph"_s);
        addWordValue(xml, element, u"name", preset.name.toString());
        if (!preset.character)
            element.appendChild(createWord(xml, u"qFormat"));
        Paragraph appearance;
        appearance.format = preset.paragraphFormat();
        Run run;
        run.text = u" "_s;
        run.format = preset.textFormat();
        appearance.runs.append(run);
        const auto block = writeParagraph(xml, appearance, nullptr, false, {}, pictures);
        const auto paragraph = child(block, u"pPr");
        if (!preset.character && !paragraph.isNull())
            element.appendChild(paragraph);
        const auto character = child(child(block, u"r"), u"rPr");
        if (!character.isNull())
            element.appendChild(character);
        root.appendChild(element);
    }
}

static void writeGeneratedNumbering(QDomDocument &xml, const Numbering &numbering, const QSet<int> &added)
{
    auto root = xml.documentElement();
    QSet<int> abstractIds;
    for (auto node = root.firstChildElement(); !node.isNull(); node = node.nextSiblingElement())
        if (isWord(node, u"abstractNum"))
            abstractIds.insert(integer(node, u"abstractNumId", -1));
    auto ids = added.values();
    std::sort(ids.begin(), ids.end());
    int abstractId = 0;
    for (const auto id : ids) {
        while (abstractIds.contains(abstractId))
            ++abstractId;
        const auto levels = numbering.lists.value(id);
        auto abstract = createWord(xml, u"abstractNum");
        setAttr(abstract, u"abstractNumId", QString::number(abstractId));
        addWordValue(xml, abstract, u"multiLevelType", levels.size() == 1 ? u"singleLevel"_s : u"multilevel"_s);
        if (numbering.names.contains(id))
            addWordValue(xml, abstract, u"name", numbering.names.value(id));
        for (int i = 0; i < levels.size(); ++i) {
            const auto level = levels.value(i);
            auto entry = createWord(xml, u"lvl");
            setAttr(entry, u"ilvl", QString::number(i));
            addWordValue(xml, entry, u"start", QString::number(level.start));
            addWordValue(xml, entry, u"numFmt", level.format);
            if (level.heading)
                addWordValue(xml, entry, u"pStyle", u"Heading"_s + QString::number(level.heading));
            if (level.legal)
                entry.appendChild(createWord(xml, u"isLgl"));
            if (!level.suffix.isEmpty())
                addWordValue(xml, entry, u"suff", level.suffix);
            addWordValue(xml, entry, u"lvlText", level.label);
            addWordValue(xml, entry, u"lvlJc", u"left"_s);
            auto pPr = createWord(xml, u"pPr");
            auto ind = createWord(xml, u"ind");
            setAttr(ind, u"left", QString::number(qRound(level.paragraphFormat.leftMargin() / Twip)));
            setAttr(ind, u"hanging", QString::number(qRound(-level.paragraphFormat.textIndent() / Twip)));
            pPr.appendChild(ind);
            entry.appendChild(pPr);
            abstract.appendChild(entry);
        }
        auto firstInstance = child(root, u"num");
        if (firstInstance.isNull())
            root.appendChild(abstract);
        else
            root.insertBefore(abstract, firstInstance);
        auto instance = createWord(xml, u"num");
        setAttr(instance, u"numId", QString::number(id));
        addWordValue(xml, instance, u"abstractNumId", QString::number(abstractId++));
        const auto cleanup = child(root, u"numIdMacAtCleanup");
        if (cleanup.isNull())
            root.appendChild(instance);
        else
            root.insertBefore(instance, cleanup);
    }
}

bool DocxFile::save(const QString &path, const QTextDocument &document, QString &error) const
{
    const auto &data = *m_data;
    const auto story = DocumentAdapter::captureBody(document, data.previews, data.model.body.partName);
    if (!story) {
        error = u"文档中包含当前版本无法保存的内容。"_s;
        return false;
    }
    QDomDocument xml = data.document.cloneNode(true).toDocument();
    auto body = child(xml.documentElement(), u"body");
    const auto section = child(body, u"sectPr");
    auto expected = child(data.document.documentElement(), u"body").firstChildElement();
    for (auto item = body.firstChildElement(); !item.isNull();) {
        const auto next = item.nextSiblingElement();
        if (item != section)
            body.removeChild(item);
        item = next;
    }
    QSet<int> used;
    qsizetype restoredProtected = 0;
    ZipPackage output = data.parts;
    PictureWriter pictures(output, data.mainPart, data.document);
    const auto writeBlock = [&](const Paragraph &paragraph) -> WrittenBlock {
        const int index = paragraph.sourceIndex;
        const auto *source = index >= 0 && index < data.blocks.size() ? &data.blocks.at(index) : nullptr;
        const bool firstUse = source && !used.contains(index);
        const bool unchanged = firstUse && source->snapshot.format == paragraph.format
            && source->snapshot.runs == paragraph.runs && source->snapshot.styleId == paragraph.styleId
            && source->snapshot.numbering == paragraph.numbering && source->snapshot.endsSection == paragraph.endsSection;
        const bool protectedContent = source && source->protectedContent;
        if (protectedContent && !unchanged)
            return {};
        if (protectedContent)
            ++restoredProtected;
        if (source)
            used.insert(index);
        if (unchanged)
            return {xml.importNode(source->element, true).toElement(), source->element};
        return {writeParagraph(xml, paragraph, source, firstUse, data.runs, pictures), {}};
    };
    qsizetype sectionIndex = 0;
    bool unchanged = true;
    for (const auto &block : story->blocks) {
        WrittenBlock written;
        if (const auto *table = std::get_if<std::shared_ptr<const Table>>(&block)) {
            const auto &geometry = data.model.sections.at(sectionIndex);
            const auto margins = geometry.layoutMargins();
            written = writeTable(xml, **table, data.editableTables, geometry.paper.width() - margins.left() - margins.right(),
                                 writeBlock);
            if (written.element.isNull()) {
                error = pictures.error().isEmpty() ? u"无法保存当前表格的结构。"_s : pictures.error();
                return false;
            }
        } else {
            const auto *protect = std::get_if<ProtectedBlock>(&block);
            const auto &paragraph = protect ? protect->placeholder : std::get<Paragraph>(block);
            written = writeBlock(paragraph);
            if (written.element.isNull()) {
                error = pictures.error().isEmpty() ? u"选区涉及当前版本只能预览的 DOCX 内容。"_s : pictures.error();
                return false;
            }
            if (paragraph.endsSection && sectionIndex + 1 < data.model.sections.size())
                ++sectionIndex;
        }
        unchanged = unchanged && !written.unchangedSource.isNull() && written.unchangedSource == expected;
        if (!expected.isNull())
            expected = expected.nextSiblingElement();
        if (section.isNull())
            body.appendChild(written.element);
        else
            body.insertBefore(written.element, section);
    }
    if (restoredProtected != data.protectedCount) {
        error = u"已取消保存，避免丢失当前版本只能预览的 DOCX 内容。"_s;
        return false;
    }
    if (unchanged && (expected.isNull() || isWord(expected, u"sectPr")))
        return writeZip(path, data.parts, error);
    if (data.hasSignatures) {
        error = u"此文档含数字签名。修改后保存会使签名失效。"_s;
        return false;
    }
    pictures.finish();
    const auto ns = elementNamespace(xml.documentElement());
    if (!data.addedStyles.isEmpty()) {
        const auto part = ensureDocumentPart(output, data.mainPart, u"styles"_s, ns == StrictWordNs);
        auto styles = readOrCreatePart(output.value(part), ns, u"styles"_s);
        writeGeneratedStyles(styles, data.addedStyles, pictures);
        output.insert(part, styles.toByteArray(-1));
    }
    if (!data.addedNumbering.isEmpty()) {
        const auto part = ensureDocumentPart(output, data.mainPart, u"numbering"_s, ns == StrictWordNs);
        auto numbering = readOrCreatePart(output.value(part), ns, u"numbering"_s);
        writeGeneratedNumbering(numbering, data.model.numbering, data.addedNumbering);
        output.insert(part, numbering.toByteArray(-1));
    }
    output.insert(story->partName, xml.toByteArray(-1));
    return writeZip(path, output, error);
}

qsizetype DocxFile::bodyCharacterCount(const QTextDocument &document) const
{
    qsizetype count = 0;
    const auto &sources = m_data->blocks;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        if (DocumentBlock::isProtected(block)) {
            const auto format = block.blockFormat();
            const int source = format.hasProperty(DocumentAdapter::SourceBlock)
                ? format.intProperty(DocumentAdapter::SourceBlock) : -1;
            if (source >= 0 && source < sources.size() && sources.at(source).protectedContent) {
                count += sources.at(source).protectedCharacters;
                continue;
            }
        }
        const auto text = block.text();
        count += countTextCharacters(text);
        if (!text.contains(QChar::ObjectReplacementCharacter))
            continue;
        for (auto item = block.begin(); !item.atEnd(); ++item) {
            const auto fragment = item.fragment();
            const auto picture = PictureObject::fromFormat(fragment.charFormat());
            if (picture && picture->shape && picture->shape->text) {
                count += fragment.text().count(QChar::ObjectReplacementCharacter)
                    * countTextCharacters(picture->shape->text->text);
            }
        }
    }
    return count;
}

QString DocxFile::previewNotice() const
{
    QStringList details;
    if (m_data->protectedCount)
        details.append(u"标记内容保留在 DOCX 中"_s);
    if (m_data->hasSignatures)
        details.append(u"已签名文档无法保存编辑"_s);
    return details.join(u" · "_s);
}

const Document &DocxFile::model() const
{
    return m_data->model;
}

const QList<PageSection> &DocxFile::sections() const
{
    return model().sections;
}

const QList<Table> &DocxFile::tables() const
{
    return m_data->previews;
}
