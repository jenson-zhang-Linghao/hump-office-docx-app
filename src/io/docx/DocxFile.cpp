#include "io/docx/DocxFile.h"
#include "io/doc/DocImport.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxParagraph.h"
#include "io/docx/reference/DocxReferences.h"
#include "io/docx/DocxSourceIndex.h"
#include "io/docx/DocxXml.h"
#include "io/docx/drawing/MetafilePreview.h"
#include "io/docx/table/DocxTable.h"
#include "io/zip/ZipPackage.h"

#include <QDir>
#include <QDateTime>
#include <limits>
#include <QFileInfo>
#include <QHash>
#include <QPainter>
#include "model/style/GalleryStyles.h"
#include "model/document/CoverPage.h"
#include <algorithm>
#include <array>
#include <QDomDocument>
#include <QSet>
#include <QTextBlock>
#include <QUrl>

using namespace Docx;
using namespace Qt::StringLiterals;

namespace {

const QString PackageRelsNs = u"http://schemas.openxmlformats.org/package/2006/relationships"_s;
const QString MainPart = u"word/document.xml"_s;

QList<QDomElement> bodyBlocks(const QDomElement &body, const Styles &styles)
{
    QList<QDomElement> blocks;
    for (auto item = body.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        if (isWord(item, u"sectPr"))
            continue;
        const auto content = contentsControl(item, styles);
        if (content.isNull()) {
            blocks.append(item);
        } else {
            for (auto paragraph = content.firstChildElement(); !paragraph.isNull(); paragraph = paragraph.nextSiblingElement())
                blocks.append(paragraph);
        }
    }
    return blocks;
}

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

void scanProtectedText(const QDomElement &element, DocumentStatistics &stats, QString &text)
{
    if (isWord(element, u"del") || isWord(element, u"moveFrom"))
        return;
    if (isWord(element, u"t")) {
        text += element.text();
        return;
    }
    if (isWord(element, u"tab") || isWord(element, u"br") || isWord(element, u"cr")) {
        text += u' ';
        return;
    }
    if (isAlternateContent(element)) {
        scanProtectedText(alternateBranch(element), stats, text);
        return;
    }
    const bool paragraph = isWord(element, u"p");
    QString paragraphText;
    auto &output = paragraph ? paragraphText : text;
    for (const auto &node : compatibleChildren(element))
        scanProtectedText(node, stats, output);
    if (paragraph)
        stats.addParagraph(paragraphText);
}

DocumentStatistics protectedStatistics(const QDomElement &element)
{
    DocumentStatistics result;
    QString text;
    scanProtectedText(element, result, text);
    if (!text.isEmpty())
        result.addParagraph(text);
    return result;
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

PartRelationships readRelationships(const DocxPackage &parts, const QString &source)
{
    const qsizetype slash = source.lastIndexOf(u'/');
    const QString base = source.left(slash + 1);
    const QString rels = base + u"_rels/"_s + source.mid(slash + 1) + u".rels"_s;
    QDomDocument xml;
    if (!readXml(xml, parts.value(rels).readAll()))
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

DrawingImage decodeAsset(const ZipPart &asset, const QString &part, const DrawingImage::CacheRef &cache)
{
    const auto read = [asset] { return asset.readAll(); };
    auto image = DrawingImage::fromEncoded(read, cache);
    const auto extension = QFileInfo(part).suffix().toLower();
    if (!image.isNull() || (extension != u"emf" && extension != u"wmf") || !asset.size())
        return image;
    if (extension == u"emf")
        image = readEnhancedMetafilePreview(read(), cache);
    if (!image.isNull())
        return image;
    static const QImage placeholder = [] {
        QImage result(128, 96, QImage::Format_ARGB32_Premultiplied);
        result.fill(QColor(u"#f2f5f9"_s));
        QPainter painter(&result);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(u"#8597ad"_s), 2));
        painter.drawRoundedRect(QRectF(36, 27, 56, 42), 4, 4);
        painter.drawEllipse(QPointF(53, 41), 4, 4);
        painter.drawPolyline(QPolygonF{{39, 64}, {55, 51}, {64, 59}, {75, 47}, {89, 61}});
        painter.end();
        return result;
    }();
    image = DrawingImage(placeholder);
    image.keepMetafile(extension, read, true);
    return image;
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
        return twips(element, key, fallback / Twip) * Twip;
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
    const auto grid = child(properties, u"docGrid");
    const auto gridType = attr(grid, u"type");
    section.lineGridPitch = gridType == u"lines" || gridType == u"linesAndChars"
        ? qBound(0.0, twips(grid, u"linePitch"), 31680.0) * Twip : 0;
    const auto numbering = child(properties, u"pgNumType");
    section.firstPageNumber = qMax(-1, integer(numbering, u"start", -1));
    section.numberFormat = attr(numbering, u"fmt");
    return section;
}

}

struct DocxFile::Data
{
    DocxPackage parts;
    QString mainPart = MainPart;
    QDomDocument document;
    QDomDocument styles;
    ThemeFonts theme;
    QChar decimal = u'.';
    bool fixedAutoSpacing = false;
    bool implicitStyles = false;
    bool legacyImport = false;
    QString legacySource;
    QStringList importWarnings;
    QHash<QString, GalleryStyle> addedStyles;
    QSet<int> addedNumbering;
    QList<BlockSource> blocks;
    QList<RunSource> runs;
    qsizetype protectedCount = 0;
    Document model;
    QList<Table> previews;
    QList<TableSource> editableTables;
    SourceIndex bodySources;
    QHash<QString, int> bookmarks;
    QSet<QString> crossParagraphBookmarks;
    std::array<QMap<int, QString>, 2> notes;
    std::array<QSet<int>, 2> addedNotes;
    QList<CitationSource> citations;
    QList<CitationSource> addedCitations;
    QString bibliographyPart;
    QMap<int, DocumentComment> comments;
    QSet<int> newComments;
    QSet<int> bodyCommentIds;
    qint64 nextRevisionId = 0;
    int reviewRevision = 0;
    bool savedTracking = false;
    bool hasSignatures = false;
    bool bandsModified = false;
    int bandRevision = 0;
    struct BandReference { int section; bool header; int slot; QString id; };
    QList<BandReference> newBandReferences;
    DrawingImage::CacheRef imageCache = DrawingImage::createCache();
    struct CachedAsset { ZipPart source; DrawingImage drawing; };
    mutable QHash<QString, CachedAsset> images;

    void readModel();
    DrawingImage imageAt(const DocxPackage &package, const QString &part) const;
    Styles bandStyles(const DocxPackage &package, const QString &part) const;
};

DrawingImage DocxFile::Data::imageAt(const DocxPackage &package, const QString &part) const
{
    if (part.isEmpty())
        return {};
    const auto asset = package.value(part);
    auto image = images.constFind(part);
    if (image == images.cend() || image->source.directory != asset.directory
        || image->source.offset != asset.offset || image->source.length != asset.length || image->source.bytes != asset.bytes)
        image = images.insert(part, {asset, decodeAsset(asset, part, imageCache)});
    return image->drawing;
}

Styles DocxFile::Data::bandStyles(const DocxPackage &package, const QString &part) const
{
    Styles result(styles, theme, decimal, fixedAutoSpacing);
    result.loadImage = [this, &package, relationships = readRelationships(package, part)](const QString &id) {
        return id.isEmpty() ? DrawingImage{} : imageAt(package, relationships.find(u"image"_s, id));
    };
    return result;
}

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
                if (!simpleParagraph(single, styles))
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
    if (!readXml(xml, m_data->parts.value(part).readAll())
        || !editableBand(xml, m_data->bandStyles(m_data->parts, part), story, blocks, runs, fields))
        return false;
    DocumentAdapter::populateFragment(document, story);
    PictureObject::registerRenderer(document);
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
    const auto styles = data.bandStyles(data.parts, part);
    const auto edited = DocumentAdapter::captureBody(document, {}, part);
    if (data.hasSignatures || !edited || !readXml(xml, data.parts.value(part).readAll())
        || !editableBand(xml, styles, original, blocks, runs, fields))
        return false;
    auto root = xml.documentElement();
    for (const auto &source : blocks)
        root.removeChild(source.element);
    auto output = data.parts;
    PictureWriter pictures(output, part, xml);
    QSet<int> used;
    QSet<int> usedFields;
    for (const auto &entry : edited->blocks) {
        const auto *paragraph = std::get_if<Paragraph>(&entry);
        if (!paragraph)
            return false;
        const int index = paragraph->sourceIndex;
        const auto *source = index >= 0 && index < blocks.size() ? &blocks.at(index) : nullptr;
        const auto restored = restoreBandFields(*paragraph, fields, usedFields);
        if (!restored)
            return false;
        auto node = writeParagraph(xml, *restored, source, !used.contains(index), runs, pictures,
                                   styles.model.paragraphDefaults);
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
    pictures.finish(xml);
    const auto bytes = xml.toByteArray(-1);
    const auto replacement = readPageBand(bytes, part, original.kind, data.bandStyles(output, part));
    if (!replacement)
        return false;
    for (auto &section : data.model.sections) {
        auto &bands = original.kind == StoryKind::Header ? section.headers : section.footers;
        for (auto &band : bands) {
            if (band && band->partName == part)
                band = replacement;
        }
    }
    output.insert(part, bytes);
    data.parts = std::move(output);
    data.bandsModified = true;
    ++data.bandRevision;
    return true;
}

bool DocxFile::hasBandChanges() const { return m_data->bandsModified; }
int DocxFile::bandRevision() const { return m_data->bandRevision; }

void DocxFile::markBandsSaved() { m_data->bandsModified = false; }

static QString ensureDocumentPart(DocxPackage &parts, const QString &source, const QString &type, bool strict);
static QDomDocument wordDefaultStyles(const QString &ns);

DocxFile::DocxFile() : m_data(std::make_unique<Data>())
{
    m_data->parts.insert(u"[Content_Types].xml"_s, DefaultContentTypes);
    m_data->parts.insert(u"_rels/.rels"_s, DefaultRelationships);
    m_data->parts.insert(MainPart, DefaultDocument);
    readXml(m_data->document, DefaultDocument);
    m_data->styles = wordDefaultStyles(elementNamespace(m_data->document.documentElement()));
    const auto part = ensureDocumentPart(m_data->parts, MainPart, u"styles"_s, false);
    m_data->parts.insert(part, m_data->styles.toByteArray(-1));
    m_data->readModel();
}

DocxFile::~DocxFile() = default;

bool DocxFile::open(const QString &path, QString &error)
{
    auto incoming = std::make_unique<Data>();
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) {
        error = source.errorString();
        return false;
    }
    const auto header = source.peek(8);
    source.close();
    incoming->legacyImport = LegacyDoc::isCompoundFile(header);
    if (incoming->legacyImport) {
        if (!LegacyDoc::importFile(path, incoming->parts, incoming->importWarnings, error))
            return false;
        incoming->legacySource = QFileInfo(path).canonicalFilePath();
    } else {
        if (path.endsWith(u".doc", Qt::CaseInsensitive) && !header.startsWith("PK")) {
            error = u"不是可识别的 Word 97–2003 二进制 .doc 文件。"_s;
            return false;
        }
        if (!readZip(path, incoming->parts, error))
            return false;
    }
    incoming->mainPart = readRelationships(incoming->parts, {}).find(u"officeDocument"_s);
    if (incoming->mainPart.isEmpty()
        || !readXml(incoming->document, incoming->parts.value(incoming->mainPart).readAll())
        || !isWord(incoming->document.documentElement(), u"document")
        || child(incoming->document.documentElement(), u"body").isNull()) {
        error = u"找不到有效的 DOCX 正文。"_s;
        return false;
    }
    const auto styles = readRelationships(incoming->parts, incoming->mainPart).find(u"styles"_s);
    if (styles.isEmpty() || !incoming->parts.contains(styles)) {
        incoming->styles = wordDefaultStyles(elementNamespace(incoming->document.documentElement()));
        incoming->implicitStyles = true;
    } else {
        readXml(incoming->styles, incoming->parts.value(styles).readAll());
    }
    for (auto it = incoming->parts.cbegin(); it != incoming->parts.cend(); ++it)
        incoming->hasSignatures |= it.key().startsWith(u"_xmlsignatures/");
    incoming->readModel();
    m_data = std::move(incoming);
    return true;
}

bool DocxFile::isLegacyImport() const { return m_data->legacyImport; }

void DocxFile::Data::readModel()
{
    const auto body = child(document.documentElement(), u"body");
    std::array<QHash<int, int>, 2> noteNumbers;
    QHash<QString, QDomNode> bookmarkStarts;
    visitElements(body, [&](const QDomElement &node) {
        if (isTrackChangeElement(node)) {
            const auto id = attr(node, u"id").toLongLong();
            if (id < std::numeric_limits<qint64>::max())
                nextRevisionId = qMax(nextRevisionId, id + 1);
        }
        const auto tag = node.tagName();
        const auto name = localName(tag);
        if ((name == u"bookmarkStart" || name == u"bookmarkEnd") && isWord(node, name)) {
            const auto paragraph = node.parentNode();
            const auto id = attr(node, u"id");
            if (!id.isEmpty() && paragraph.parentNode() == body && isWord(paragraph.toElement(), u"p")) {
                if (name == u"bookmarkStart") {
                    bookmarkStarts.insert(id, paragraph);
                } else if (const auto start = bookmarkStarts.take(id); !start.isNull() && start != paragraph) {
                    crossParagraphBookmarks.insert(id);
                }
            }
        }
        if ((name == u"footnoteReference" || name == u"endnoteReference") && isWord(node, name)) {
            auto &numbers = noteNumbers[name == u"footnoteReference" ? 0 : 1];
            const int id = integer(node, u"id", -1);
            if (id >= 0 && !numbers.contains(id))
                numbers.insert(id, int(numbers.size()) + 1);
        }
    });
    QHash<QString, PartRelationships> links;
    const auto relationship = [&](const QString &source, const QString &type, const QString &id = QString{}) {
        auto entry = links.constFind(source);
        if (entry == links.cend())
            entry = links.insert(source, readRelationships(parts, source));
        return entry->find(type, id);
    };
    QDomDocument settings;
    readXml(settings, parts.value(relationship(mainPart, u"settings"_s)).readAll());
    const auto preferences = settings.documentElement();
    QDomDocument themeXml;
    const auto themePart = relationship(mainPart, u"theme"_s);
    if (!themePart.isEmpty())
        readXml(themeXml, parts.value(themePart).readAll());
    theme = ThemeFonts(themeXml, preferences);
    const auto separator = attr(child(preferences, u"decimalSymbol"), u"val");
    if (!separator.isEmpty())
        decimal = separator.front();
    fixedAutoSpacing = enabled(child(child(preferences, u"compat"), u"doNotUseHTMLParagraphAutoSpacing"));
    Styles styleReader(styles, theme, decimal, fixedAutoSpacing);
    const auto defaults = child(styles.documentElement(), u"docDefaults");
    const auto defaultRun = child(child(defaults, u"rPrDefault"), u"rPr");
    model.settings.useDefaultWordFontMetrics = child(defaultRun, u"rFonts").isNull()
        && themePart.isEmpty();
    styleReader.noteNumber = [&noteNumbers](NoteKind kind, int id) { return noteNumbers.at(int(kind)).value(id, id); };
    for (const auto kind : {NoteKind::Footnote, NoteKind::Endnote}) {
        QDomDocument noteXml;
        if (readXml(noteXml, parts.value(relationship(mainPart, notePartType(kind))).readAll()))
            notes.at(int(kind)) = readNotes(noteXml, kind, styleReader);
    }
    auto customParts = readRelationships(parts, mainPart).partsById.value(u"customXml"_s).values();
    customParts.sort();
    customParts.removeDuplicates();
    for (const auto &part : customParts) {
        QDomDocument sources;
        if (!readXml(sources, parts.value(part).readAll()))
            continue;
        auto style = CitationStyle::APA;
        if (readCitationSources(sources, style, citations) && bibliographyPart.isEmpty()) {
            bibliographyPart = part;
            model.settings.citationStyle = style;
        }
    }
    QDomDocument commentXml;
    if (readXml(commentXml, parts.value(relationship(mainPart, u"comments"_s)).readAll())) {
        for (auto note = commentXml.documentElement().firstChildElement(); !note.isNull(); note = note.nextSiblingElement()) {
            if (!isWord(note, u"comment"))
                continue;
            const int id = integer(note, u"id", -1);
            if (id < 0)
                continue;
            QStringList lines;
            for (auto paragraph = note.firstChildElement(); !paragraph.isNull(); paragraph = paragraph.nextSiblingElement()) {
                QString line;
                for (const auto &run : readDisplayRuns(paragraph, styleReader, {}))
                    line += run.text;
                lines.append(line);
            }
            comments.insert(id, {lines.join(u'\n'), attr(note, u"author"), attr(note, u"date")});
        }
    }
    const auto imageLoader = [&](const QString &source) -> ImageLoader {
        return [&, source](const QString &id) -> DrawingImage {
            if (id.isEmpty())
                return {};
            const auto part = relationship(source, u"image"_s, id);
            return imageAt(parts, part);
        };
    };
    styleReader.loadImage = imageLoader(mainPart);
    QHash<QString, QString> hyperlinks;
    const auto relPart = QFileInfo(mainPart).path() + u"/_rels/"_s + QFileInfo(mainPart).fileName() + u".rels"_s;
    QDomDocument relationships;
    if (readXml(relationships, parts.value(QDir::cleanPath(relPart)).readAll())) {
        for (auto rel = relationships.documentElement().firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement()) {
            if (rel.attribute(u"TargetMode"_s) == u"External" && rel.attribute(u"Type"_s).endsWith(u"/hyperlink"))
                hyperlinks.insert(rel.attribute(u"Id"_s), rel.attribute(u"Target"_s));
        }
    }
    styleReader.loadLink = [&hyperlinks](const QString &id) { return hyperlinks.value(id); };
    model.styles = styleReader.model;
    QDomDocument numbering;
    if (readXml(numbering, parts.value(relationship(mainPart, u"numbering"_s)).readAll()))
        model.numbering = readNumbering(numbering, styleReader);
    model.body.partName = mainPart;
    model.settings.trackingRevisions = savedTracking = enabled(child(preferences, u"trackRevisions"));
    const auto compression = attr(child(preferences, u"characterSpacingControl"), u"val");
    model.settings.useLegacyPunctuationMetrics = legacyImport;
    if (compression == u"compressPunctuation")
        model.settings.characterSpacingControl = CharacterSpacingControl::Punctuation;
    else if (compression == u"compressPunctuationAndJapaneseKana")
        model.settings.characterSpacingControl = CharacterSpacingControl::PunctuationAndKana;
    const qreal tabStop = twips(child(preferences, u"defaultTabStop"), u"val", 720);
    model.settings.defaultTabStop = (tabStop > 0 ? qMin(tabStop, 14400.0) : 720) * Twip;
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
                bandsByPart.insert(part, readPageBand(parts.value(part).readAll(), part,
                                                      header ? StoryKind::Header : StoryKind::Footer, bandStyles));
            }
            const auto slot = attr(reference, u"type");
            const auto type = slot == u"first" ? HeaderFooterType::First : slot == u"even" ? HeaderFooterType::Even
                : HeaderFooterType::Default;
            (header ? section.headers : section.footers)[int(type)] = bandsByPart.value(part);
        }
        model.sections.append(std::move(section));
    };

    std::optional<ReferenceSection> generatedSection;
    for (const auto &item : bodyBlocks(body, styleReader)) {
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
        const auto pageBreak = isParagraph ? readParagraphPageBreak(item) : ParagraphPageBreak{};
        const bool leadingPageBreak = !pageBreak.leading.isNull();
        if (pageBreak.present) {
            const auto flag = leadingPageBreak ? QTextFormat::PageBreak_AlwaysBefore : QTextFormat::PageBreak_AlwaysAfter;
            paragraph.format.setPageBreakPolicy(paragraph.format.pageBreakPolicy() | flag);
        }
        const bool startsReference = isParagraph && !generatedSection
            && bool(generatedSection = referenceSection(item, styleReader));
        const bool endsReference = generatedSection && generatedSection->last == item;
        if (generatedSection) {
            paragraph.format.setProperty(Reference::GroupKind, int(generatedSection->kind));
            if (startsReference)
                paragraph.format.setProperty(Reference::GroupStart, generatedSection->instruction);
            if (endsReference)
                paragraph.format.setProperty(Reference::GroupEnd, true);
        }
        const bool simple = isParagraph
            && (generatedSection || simpleParagraph(item, styleReader, pageBreak.leading, crossParagraphBookmarks));
        const bool contentsResult = generatedSection && generatedSection->kind == Reference::Group::Contents;
        if (endsReference)
            generatedSection.reset();
        if (simple) {
            for (auto marker = item.firstChildElement(); !marker.isNull(); marker = marker.nextSiblingElement()) {
                if (!isWord(marker, u"bookmarkStart"))
                    continue;
                const auto name = attr(marker, u"name");
                if (!name.isEmpty() && !name.startsWith(CoverPage::BookmarkPrefix)
                    && !paragraph.format.hasProperty(Reference::Bookmark))
                    paragraph.format.setProperty(Reference::Bookmark, name);
                if (QStringView(name).startsWith(CoverPage::BookmarkPrefix)) {
                    const auto cover = name.mid(CoverPage::BookmarkPrefix.size());
                    if (CoverPage::find(cover.section(u'_', 0, 0)))
                        paragraph.format.setProperty(DocumentBlock::CoverPage, cover.section(u'_', 0, 1));
                    break;
                }
            }
            blocks[paragraph.sourceIndex].leadingPageBreak = leadingPageBreak;
            paragraph.runs = readEditableRuns(item, styleReader, paragraph.textFormat, runs, pageBreak.leading, contentsResult);
            if (contentsResult) {
                const auto styleName = styleReader.model.definitions.value(paragraph.styleId).name.trimmed();
                const auto level = styleName.startsWith(u"toc", Qt::CaseInsensitive) ? styleName.mid(3).toInt() : 0;
                const bool linked = std::ranges::any_of(paragraph.runs, [](const Run &run) {
                    return run.format.anchorHref().startsWith(u'#')
                        || Reference::fieldName(run.format.stringProperty(Reference::Instruction)) == u"PAGEREF";
                });
                if (linked || (level >= 1 && level <= 9))
                    paragraph.format.setProperty(Reference::ContentsEntry, true);
            }
        } else {
            auto display = isParagraph ? readDisplayRuns(item, styleReader, paragraph.textFormat, pageBreak.leading)
                                       : QList<Run>{};
            if (std::ranges::any_of(display, [](const Run &run) { return bool(run.picture); })) {
                paragraph.runs = std::move(display);
            } else {
                QString preview;
                previewText(item, preview);
                if (!(pageBreak.present && preview.isEmpty())) {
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
            blocks[paragraph.sourceIndex].protectedStatistics = protectedStatistics(item);
            const auto kind = isTable ? ProtectedBlockKind::Table
                : paragraph.endsSection ? ProtectedBlockKind::SectionEnd : ProtectedBlockKind::Unsupported;
            auto previewTable = table.isEmpty() ? nullptr : std::make_shared<const Table>(std::move(table));
            model.body.blocks.append(ProtectedBlock{std::move(paragraph), std::move(previewTable), kind});
        }
    }
    addSection(child(body, u"sectPr"));
    for (qsizetype i = 0; i < blocks.size(); ++i) {
        const auto node = blocks.at(i).element;
        for (auto marker = node.firstChildElement(); !marker.isNull(); marker = marker.nextSiblingElement()) {
            if (isWord(marker, u"bookmarkStart"))
                bookmarks.insert(attr(marker, u"name"), int(i));
        }
    }
    for (const auto &run : runs) {
        for (const auto &id : run.format.property(DocumentBlock::CommentIds).toStringList())
            bodyCommentIds.insert(id.toInt());
    }
    // The package already owns the original XML bytes. Keep source locations
    // and editing snapshots until a save needs the tree again.
    if (bodySources.detach(blocks, runs, editableTables))
        document.clear();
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

static std::pair<QString, QString> createDocumentPart(DocxPackage &parts, const QString &source, const QString &type,
                                                       bool strict, const QString &contentType = {})
{
    const qsizetype slash = source.lastIndexOf(u'/');
    const auto base = source.left(slash + 1);
    QString target = type + u".xml"_s;
    for (int i = 1; parts.contains(base + target); ++i)
        target = type + QString::number(i) + u".xml"_s;
    const auto path = base + target;
    const auto relsPath = base + u"_rels/"_s + source.mid(slash + 1) + u".rels"_s;
    QDomDocument rels;
    if (!readXml(rels, parts.value(relsPath).readAll()))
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
    if (!readXml(types, parts.value(u"[Content_Types].xml"_s).readAll()))
        readXml(types, DefaultContentTypes);
    auto typesRoot = types.documentElement();
    auto content = types.createElementNS(elementNamespace(typesRoot), u"Override"_s);
    content.setAttribute(u"PartName"_s, u"/"_s + path);
    content.setAttribute(u"ContentType"_s,
                         contentType.isEmpty() ? u"application/vnd.openxmlformats-officedocument.wordprocessingml."_s + type + u"+xml"_s
                                               : contentType);
    typesRoot.appendChild(content);
    parts.insert(u"[Content_Types].xml"_s, types.toByteArray(-1));
    return {path, id};
}

static QString ensureDocumentPart(DocxPackage &parts, const QString &source, const QString &type, bool strict)
{
    const auto existing = readRelationships(parts, source).find(type);
    return existing.isEmpty() ? createDocumentPart(parts, source, type, strict).first : existing;
}

static QDomDocument readOrCreatePart(const QByteArray &bytes, const QString &ns, const QString &tag)
{
    QDomDocument xml;
    if (!readXml(xml, bytes))
        xml.appendChild(xml.createElementNS(ns, u"w:"_s + tag));
    return xml;
}

static QDomDocument wordDefaultStyles(const QString &ns)
{
    auto xml = readOrCreatePart({}, ns, u"styles"_s);
    auto root = xml.documentElement();
    auto defaults = createWord(xml, u"docDefaults");
    auto paragraphDefaults = createWord(xml, u"pPrDefault");
    auto properties = createWord(xml, u"pPr");
    auto spacing = createWord(xml, u"spacing");
    // Match the paragraph defaults in Word's Normal template.
    setAttr(spacing, u"before", u"0"_s);
    setAttr(spacing, u"after", u"160"_s);
    setAttr(spacing, u"line", u"278"_s);
    setAttr(spacing, u"lineRule", u"auto"_s);
    properties.appendChild(spacing);
    paragraphDefaults.appendChild(properties);
    defaults.appendChild(paragraphDefaults);
    root.appendChild(defaults);
    return xml;
}

int DocxFile::bookmarkSource(const QString &name) const
{
    return m_data->bookmarks.value(name, -1);
}

QMap<int, QString> DocxFile::notes(NoteKind kind) const
{
    return m_data->notes.at(int(kind));
}

int DocxFile::createNote(NoteKind kind, const QString &text)
{
    auto &data = *m_data;
    if (data.hasSignatures || text.trimmed().isEmpty())
        return -1;
    auto &notes = data.notes.at(int(kind));
    const int last = notes.isEmpty() ? 0 : notes.lastKey();
    if (last == std::numeric_limits<int>::max())
        return -1;
    const int id = last + 1;
    notes.insert(id, text.trimmed());
    data.addedNotes.at(int(kind)).insert(id);
    return id;
}

const QList<CitationSource> &DocxFile::citationSources() const
{
    return m_data->citations;
}

QString DocxFile::addCitationSource(CitationSource source)
{
    auto &data = *m_data;
    source.title = source.title.trimmed();
    if (data.hasSignatures || source.title.isEmpty())
        return {};
    int id = int(data.citations.size()) + 1;
    do {
        source.tag = u"Ref%1"_s.arg(id++);
    } while (std::ranges::find(data.citations, source.tag, &CitationSource::tag) != data.citations.end());
    if (source.type != u"JournalArticle" && source.type != u"InternetSite")
        source.type = u"Book"_s;
    data.citations.append(source);
    data.addedCitations.append(source);
    return source.tag;
}

int DocxFile::createComment(const QString &text)
{
    auto &data = *m_data;
    if (data.hasSignatures || text.trimmed().isEmpty())
        return -1;
    const int last = data.comments.isEmpty() ? -1 : data.comments.lastKey();
    if (last == std::numeric_limits<int>::max())
        return -1;
    const int id = last + 1;
    data.comments.insert(id, {text, u"HumpWord"_s, QDateTime::currentDateTimeUtc().toString(Qt::ISODate)});
    data.newComments.insert(id);
    return id;
}

QMap<int, QString> DocxFile::comments() const
{
    QMap<int, QString> result;
    for (auto it = m_data->comments.cbegin(); it != m_data->comments.cend(); ++it)
        result.insert(it.key(), it.value().text);
    return result;
}

QMap<int, DocumentComment> DocxFile::commentRecords() const
{
    return m_data->comments;
}

bool DocxFile::isOriginallyUnlocatedComment(int id) const
{
    return !m_data->bodyCommentIds.contains(id) && !m_data->newComments.contains(id);
}

bool DocxFile::trackingRevisions() const { return m_data->model.settings.trackingRevisions; }
bool DocxFile::hasRevisionMarks() const { return m_data->nextRevisionId > 0; }
int DocxFile::reviewRevision() const { return m_data->reviewRevision; }
bool DocxFile::hasReviewChanges() const { return trackingRevisions() != m_data->savedTracking; }
void DocxFile::markReviewSaved() { m_data->savedTracking = trackingRevisions(); }

RevisionMark DocxFile::createRevision(RevisionKind kind)
{
    auto &data = *m_data;
    return {QString::number(data.nextRevisionId++), u"HumpWord"_s,
            QDateTime::currentDateTimeUtc().toString(Qt::ISODate), kind};
}

bool DocxFile::setTrackingRevisions(bool track)
{
    auto &data = *m_data;
    if (track == trackingRevisions())
        return true;
    if (data.hasSignatures)
        return false;
    QDomDocument body = data.document;
    if (body.isNull() && !readXml(body, data.parts.value(data.mainPart).readAll()))
        return false;
    const auto ns = elementNamespace(body.documentElement());
    auto parts = data.parts;
    const auto part = ensureDocumentPart(parts, data.mainPart, u"settings"_s, ns == StrictWordNs);
    QDomDocument settings;
    if (parts.contains(part)) {
        if (!readXml(settings, parts.value(part).readAll()) || !isWord(settings.documentElement(), u"settings"))
            return false;
    } else {
        settings = readOrCreatePart({}, ns, u"settings"_s);
    }
    auto root = settings.documentElement();
    auto element = child(root, u"trackRevisions");
    if (track) {
        if (element.isNull()) {
            element = createWord(settings, u"trackRevisions");
            // Settings is an ordered sequence. The preceding revision option is revisionView.
            const QStringView preceding = u"|writeProtection|view|zoom|removePersonalInformation|removeDateAndTime|"
                u"doNotDisplayPageBoundaries|displayBackgroundShape|printPostScriptOverText|printFractionalCharacterWidth|"
                u"printFormsData|embedTrueTypeFonts|embedSystemFonts|saveSubsetFonts|saveFormsData|mirrorMargins|"
                u"alignBordersAndEdges|bordersDoNotSurroundHeader|bordersDoNotSurroundFooter|gutterAtTop|hideSpellingErrors|"
                u"hideGrammaticalErrors|activeWritingStyle|proofState|formsDesign|attachedTemplate|linkStyles|"
                u"stylePaneFormatFilter|stylePaneSortMethod|documentType|mailMerge|revisionView|";
            auto before = root.firstChildElement();
            while (!before.isNull() && preceding.contains(u'|' + localName(before.tagName()).toString() + u'|'))
                before = before.nextSiblingElement();
            if (before.isNull())
                root.appendChild(element);
            else
                root.insertBefore(element, before);
        }
        setAttr(element, u"val", u"1"_s);
    } else if (!element.isNull()) {
        root.removeChild(element);
    }
    parts.insert(part, settings.toByteArray(-1));
    data.parts = std::move(parts);
    data.model.settings.trackingRevisions = track;
    ++data.reviewRevision;
    return true;
}

QString DocxFile::ensurePageBand(int sectionIndex, HeaderFooterType type, bool header)
{
    auto &data = *m_data;
    if (data.hasSignatures || sectionIndex < 0 || sectionIndex >= data.model.sections.size())
        return {};
    const int slot = int(type);
    const auto bandsFor = [header](PageSection &section) -> auto & { return header ? section.headers : section.footers; };
    if (const auto &existing = bandsFor(data.model.sections[sectionIndex])[slot])
        return existing->partName;

    QDomDocument source;
    if (!readXml(source, data.parts.value(data.mainPart).readAll()))
        return {};
    const auto ns = elementNamespace(source.documentElement());
    auto output = data.parts;
    const auto [part, id] = createDocumentPart(output, data.mainPart, header ? u"header"_s : u"footer"_s, ns == StrictWordNs);
    auto xml = readOrCreatePart({}, ns, header ? u"hdr"_s : u"ftr"_s);
    xml.documentElement().appendChild(createWord(xml, u"p"));
    const auto bytes = xml.toByteArray(-1);
    const auto band = readPageBand(bytes, part, header ? StoryKind::Header : StoryKind::Footer, Styles(data.styles));
    if (!band)
        return {};
    output.insert(part, bytes);
    data.parts = std::move(output);
    for (int i = sectionIndex; i < data.model.sections.size(); ++i) {
        auto &current = bandsFor(data.model.sections[i])[slot];
        if (current)
            break;
        current = band;
    }
    data.newBandReferences.append({sectionIndex, header, slot, id});
    data.bandsModified = true;
    ++data.bandRevision;
    return part;
}

bool DocxFile::insertPageNumber(int section, HeaderFooterType type, bool header)
{
    const auto part = ensurePageBand(section, type, header);
    if (part.isEmpty())
        return false;
    auto &data = *m_data;
    const auto &sectionModel = data.model.sections.at(section);
    const auto &band = (header ? sectionModel.headers : sectionModel.footers)[int(type)];
    for (const auto &block : band->blocks) {
        if (const auto *paragraph = std::get_if<Paragraph>(&block);
            paragraph && std::ranges::any_of(paragraph->runs, [](const Run &run) { return run.field == PageField::Page; }))
            return true;
    }
    QDomDocument xml;
    if (!readXml(xml, data.parts.value(part).readAll()))
        return false;
    auto paragraph = createWord(xml, u"p");
    auto properties = createWord(xml, u"pPr");
    addWordValue(xml, properties, u"jc", u"center"_s);
    paragraph.appendChild(properties);
    auto field = createWord(xml, u"fldSimple");
    setAttr(field, u"instr", u" PAGE "_s);
    auto run = createWord(xml, u"r");
    auto text = createWord(xml, u"t");
    text.appendChild(xml.createTextNode(u"1"_s));
    run.appendChild(text);
    field.appendChild(run);
    paragraph.appendChild(field);
    auto root = xml.documentElement();
    const auto first = root.firstChildElement();
    const bool replaceEmpty = first == root.lastChildElement() && isWord(first, u"p") && first.firstChildElement().isNull();
    if (replaceEmpty)
        root.replaceChild(paragraph, first);
    else
        root.appendChild(paragraph);
    const auto bytes = xml.toByteArray(-1);
    auto replacement = std::make_shared<Story>(*band);
    if (replaceEmpty && !replacement->blocks.isEmpty())
        replacement->blocks.removeLast();
    const Styles styles(data.styles);
    Paragraph pageNumber;
    readParagraphStyle(styles, properties, pageNumber);
    pageNumber.runs = readDisplayRuns(paragraph, styles, pageNumber.textFormat);
    replacement->blocks.append(std::move(pageNumber));
    for (auto &settings : data.model.sections) {
        for (auto &entry : header ? settings.headers : settings.footers) {
            if (entry && entry->partName == part)
                entry = replacement;
        }
    }
    data.parts.insert(part, bytes);
    data.bandsModified = true;
    ++data.bandRevision;
    return true;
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
        Styles(data.styles, data.theme, data.decimal, data.fixedAutoSpacing)
            .apply(id, preset.character ? nullptr : &result, result.textFormat);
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

static void writeGeneratedStyles(QDomDocument &xml, const QHash<QString, GalleryStyle> &styles,
                                 const QTextBlockFormat &paragraphDefaults, PictureWriter &pictures)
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
        appearance.format = paragraphDefaults;
        appearance.format.merge(preset.paragraphFormat());
        Run run;
        run.text = u" "_s;
        run.format = preset.textFormat();
        appearance.runs.append(run);
        const auto block = writeParagraph(xml, appearance, nullptr, false, {}, pictures, paragraphDefaults);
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
    if ((m_data->legacyImport && !path.endsWith(u".docx", Qt::CaseInsensitive))
        || path.endsWith(u".doc", Qt::CaseInsensitive)
        || (!m_data->legacySource.isEmpty() && m_data->legacySource == QFileInfo(path).canonicalFilePath())) {
        error = u"请使用 .docx 扩展名保存文档。"_s;
        return false;
    }
    const auto &data = *m_data;
    const auto story = DocumentAdapter::captureBody(document, data.previews, data.model.body.partName);
    if (!story) {
        error = u"文档中包含当前版本无法保存的内容。"_s;
        return false;
    }
    auto original = data.document;
    auto blocks = data.blocks;
    auto runs = data.runs;
    auto tables = data.editableTables;
    if (original.isNull()) {
        if (!readXml(original, data.parts.value(data.mainPart).readAll())
            || !data.bodySources.restore(child(original.documentElement(), u"body"), blocks, runs, tables)) {
            error = u"无法恢复 DOCX 正文来源。"_s;
            return false;
        }
    }

    QDomDocument xml = original.cloneNode(true).toDocument();
    auto body = child(xml.documentElement(), u"body");
    const auto section = child(body, u"sectPr");
    const auto expected = bodyBlocks(child(original.documentElement(), u"body"), Styles(data.styles));
    qsizetype expectedIndex = 0;
    for (auto item = body.firstChildElement(); !item.isNull();) {
        const auto next = item.nextSiblingElement();
        if (item != section)
            body.removeChild(item);
        item = next;
    }
    QSet<int> used;
    qsizetype restoredProtected = 0;
    DocxPackage output = data.parts;
    PictureWriter pictures(output, data.mainPart, original);
    qint64 bookmarkId = -1;
    const auto markCover = [&](const Paragraph &paragraph, QDomElement result) {
        const auto cover = paragraph.format.stringProperty(DocumentBlock::CoverPage);
        if (cover.isEmpty() || result.isNull())
            return result;
        for (auto node = result.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
            if (isWord(node, u"bookmarkStart") && QStringView(attr(node, u"name")).startsWith(CoverPage::BookmarkPrefix))
                return result;
        }
        if (bookmarkId < 0) {
            bookmarkId = 0;
            QList<QDomElement> pending{original.documentElement()};
            while (!pending.isEmpty()) {
                const auto node = pending.takeLast();
                if (isWord(node, u"bookmarkStart"))
                    bookmarkId = qMax(bookmarkId, attr(node, u"id").toLongLong());
                for (auto next = node.firstChildElement(); !next.isNull(); next = next.nextSiblingElement())
                    pending.append(next);
            }
        }
        auto start = createWord(xml, u"bookmarkStart");
        auto end = createWord(xml, u"bookmarkEnd");
        const auto id = QString::number(++bookmarkId);
        setAttr(start, u"id", id);
        setAttr(end, u"id", id);
        setAttr(start, u"name", CoverPage::BookmarkPrefix.toString() + cover + u'_' + id);
        const auto first = result.firstChildElement();
        if (isWord(first, u"pPr"))
            result.insertAfter(start, first);
        else
            result.insertBefore(start, result.firstChild());
        result.appendChild(end);
        return result;
    };
    QSet<int> rewrittenComments;
    const auto writeBlock = [&](const Paragraph &paragraph) -> WrittenBlock {
        const int index = paragraph.sourceIndex;
        const auto *source = index >= 0 && index < blocks.size() ? &std::as_const(blocks).at(index) : nullptr;
        const bool firstUse = source && !used.contains(index);
        const bool unchanged = firstUse && source->snapshot.format == paragraph.format
            && source->snapshot.runs == paragraph.runs && source->snapshot.styleId == paragraph.styleId
            && (!paragraph.runs.isEmpty() || source->snapshot.textFormat.fontPointSize() == paragraph.textFormat.fontPointSize())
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
        for (const auto &run : paragraph.runs) {
            for (const auto &id : run.format.property(DocumentBlock::CommentIds).toStringList())
                rewrittenComments.insert(id.toInt());
        }
        return {markCover(paragraph, writeParagraph(xml, paragraph, source, firstUse, runs, pictures,
                                                  data.model.styles.paragraphDefaults)), {}};
    };
    qsizetype sectionIndex = 0;
    bool unchanged = true;
    QDomElement activeControl;
    QDomElement controlContent;
    const auto appendBody = [&](const QDomElement &element) {
        if (section.isNull())
            body.appendChild(element);
        else
            body.insertBefore(element, section);
    };
    for (const auto &block : story->blocks) {
        WrittenBlock written;
        QDomElement sourceControl;
        if (const auto *table = std::get_if<std::shared_ptr<const Table>>(&block)) {
            const auto &geometry = data.model.sections.at(sectionIndex);
            const auto margins = geometry.layoutMargins();
            written = writeTable(xml, **table, tables, geometry.paper.width() - margins.left() - margins.right(),
                                 writeBlock);
            if (written.element.isNull()) {
                error = pictures.error().isEmpty() ? u"无法保存当前表格的结构。"_s : pictures.error();
                return false;
            }
        } else {
            const auto *protect = std::get_if<ProtectedBlock>(&block);
            const auto &paragraph = protect ? protect->placeholder : std::get<Paragraph>(block);
            if (paragraph.sourceIndex >= 0 && paragraph.sourceIndex < blocks.size() && !used.contains(paragraph.sourceIndex)) {
                const auto source = std::as_const(blocks).at(paragraph.sourceIndex).element.parentNode().toElement();
                if (isWord(source, u"sdtContent"))
                    sourceControl = source.parentNode().toElement();
            } else if (paragraph.format.intProperty(Reference::GroupKind) == int(Reference::Group::Contents)) {
                sourceControl = activeControl;
            }
            written = writeBlock(paragraph);
            if (written.element.isNull()) {
                error = pictures.error().isEmpty() ? u"选区涉及当前版本只能预览的 DOCX 内容。"_s : pictures.error();
                return false;
            }
            if (paragraph.endsSection && sectionIndex + 1 < data.model.sections.size())
                ++sectionIndex;
        }
        unchanged = unchanged && expectedIndex < expected.size()
            && !written.unchangedSource.isNull() && written.unchangedSource == expected.at(expectedIndex);
        ++expectedIndex;
        if (activeControl != sourceControl) {
            activeControl = sourceControl;
            controlContent.clear();
            if (!activeControl.isNull()) {
                auto control = xml.importNode(activeControl, true).toElement();
                controlContent = child(control, u"sdtContent");
                while (controlContent.hasChildNodes())
                    controlContent.removeChild(controlContent.firstChild());
                appendBody(control);
            }
        }
        if (controlContent.isNull())
            appendBody(written.element);
        else
            controlContent.appendChild(written.element);
    }
    if (restoredProtected != data.protectedCount) {
        error = u"已取消保存，避免丢失当前版本只能预览的 DOCX 内容。"_s;
        return false;
    }
    const auto citationStyle = CitationStyle(document.rootFrame()->frameFormat().intProperty(Reference::BibliographyStyle));
    const bool writeBibliography = citationStyle != data.model.settings.citationStyle || !data.addedCitations.isEmpty();
    if (unchanged && !writeBibliography && data.newBandReferences.isEmpty() && expectedIndex == expected.size())
        return writeZip(path, data.parts, error);
    if (data.hasSignatures) {
        error = u"此文档含数字签名。修改后保存会使签名失效。"_s;
        return false;
    }
    if (!data.crossParagraphBookmarks.isEmpty()) {
        // Deleting a paragraph can remove one end of a bookmark spanning several paragraphs.
        QHash<QString, QDomElement> starts;
        QList<QDomElement> orphanedEnds;
        visitElements(body, [&](const QDomElement &node) {
            const auto name = localName(node.tagName());
            if ((name != u"bookmarkStart" && name != u"bookmarkEnd") || !isWord(node, name))
                return;
            const auto id = attr(node, u"id");
            if (!data.crossParagraphBookmarks.contains(id))
                return;
            if (name == u"bookmarkStart")
                starts.insert(id, node);
            else if (!starts.remove(id))
                orphanedEnds.append(node);
        });
        for (const auto &node : starts)
            node.parentNode().removeChild(node);
        for (const auto &node : orphanedEnds)
            node.parentNode().removeChild(node);
    }
    if (!data.newBandReferences.isEmpty()) {
        QList<QDomElement> sections;
        for (auto block = body.firstChildElement(); !block.isNull(); block = block.nextSiblingElement()) {
            const auto section = child(child(block, u"pPr"), u"sectPr");
            if (!section.isNull())
                sections.append(section);
        }
        auto last = child(body, u"sectPr");
        if (last.isNull()) {
            last = createWord(xml, u"sectPr");
            body.appendChild(last);
        }
        sections.append(last);
        const auto ns = elementNamespace(xml.documentElement());
        const auto relationships = ns == StrictWordNs ? u"http://purl.oclc.org/ooxml/officeDocument/relationships"_s
            : u"http://schemas.openxmlformats.org/officeDocument/2006/relationships"_s;
        const QString slotNames[] = {u"default"_s, u"first"_s, u"even"_s};
        for (const auto &band : data.newBandReferences) {
            auto target = sections.value(band.section);
            if (target.isNull()) {
                error = u"无法定位要保存的页眉或页脚。"_s;
                return false;
            }
            auto reference = createWord(xml, band.header ? u"headerReference" : u"footerReference");
            setAttr(reference, u"type", slotNames[band.slot]);
            reference.setAttribute(u"xmlns:r"_s, relationships);
            reference.setAttribute(u"r:id"_s, band.id);
            auto next = target.firstChildElement();
            while (isWord(next, u"headerReference") || (!band.header && isWord(next, u"footerReference")))
                next = next.nextSiblingElement();
            if (next.isNull())
                target.appendChild(reference);
            else
                target.insertBefore(reference, next);
        }
    }
    pictures.finish(xml);
    const auto ns = elementNamespace(xml.documentElement());
    if (!rewrittenComments.isEmpty() || !data.bodyCommentIds.isEmpty()) {
        struct Markers { QList<QDomElement> starts, ends, references; };
        QMap<int, Markers> markers;
        QSet<int> referencedComments;
        visitElements(body, [&](const QDomElement &node) {
            if (!isWord(node, u"commentRangeStart") && !isWord(node, u"commentRangeEnd")
                && !isWord(node, u"commentReference"))
                return;
            const int id = integer(node, u"id", -1);
            if (isWord(node, u"commentReference"))
                referencedComments.insert(id);
            if (!rewrittenComments.contains(id))
                return;
            if (isWord(node, u"commentRangeStart"))
                markers[id].starts.append(node);
            else if (isWord(node, u"commentRangeEnd"))
                markers[id].ends.append(node);
            else
                markers[id].references.append(node.parentNode().toElement());
        });
        QDomDocument notes;
        QString notePart;
        const auto removed = data.bodyCommentIds - referencedComments;
        if (!removed.isEmpty()) {
            notePart = readRelationships(output, data.mainPart).find(u"comments"_s);
            if (!notePart.isEmpty()) {
                notes = readOrCreatePart(output.value(notePart).readAll(), ns, u"comments"_s);
                auto root = notes.documentElement();
                for (auto note = root.firstChildElement(); !note.isNull();) {
                    const auto next = note.nextSiblingElement();
                    if (isWord(note, u"comment") && removed.contains(integer(note, u"id", -1)))
                        root.removeChild(note);
                    note = next;
                }
            }
        }
        for (auto it = markers.cbegin(); it != markers.cend(); ++it) {
            const auto id = it.key();
            const auto &entry = it.value();
            // Splitting a paragraph or formatting a fragment can divide one annotation into runs.
            // Keep one pair surrounding the complete range in the resulting DOCX.
            for (qsizetype i = 1; i < entry.starts.size(); ++i)
                entry.starts.at(i).parentNode().removeChild(entry.starts.at(i));
            for (const auto *list : {&entry.ends, &entry.references}) {
                for (qsizetype i = 0; i + 1 < list->size(); ++i)
                    list->at(i).parentNode().removeChild(list->at(i));
            }
            if (entry.references.isEmpty() || !data.newComments.contains(id))
                continue;
            if (notePart.isEmpty()) {
                notePart = ensureDocumentPart(output, data.mainPart, u"comments"_s, ns == StrictWordNs);
                notes = readOrCreatePart(output.value(notePart).readAll(), ns, u"comments"_s);
            }
            auto comment = createWord(notes, u"comment");
            setAttr(comment, u"id", QString::number(id));
            const auto &note = data.comments[id];
            setAttr(comment, u"author", note.author);
            setAttr(comment, u"date", note.date);
            for (const auto &line : note.text.split(u'\n')) {
                auto paragraph = createWord(notes, u"p");
                auto run = createWord(notes, u"r");
                auto text = createWord(notes, u"t");
                text.setAttribute(u"xml:space"_s, u"preserve"_s);
                text.appendChild(notes.createTextNode(line));
                run.appendChild(text);
                paragraph.appendChild(run);
                comment.appendChild(paragraph);
            }
            notes.documentElement().appendChild(comment);
        }
        if (!notePart.isEmpty())
            output.insert(notePart, notes.toByteArray(-1));
    }
    if (!data.addedStyles.isEmpty()) {
        const auto part = ensureDocumentPart(output, data.mainPart, u"styles"_s, ns == StrictWordNs);
        auto styles = data.implicitStyles ? data.styles.cloneNode(true).toDocument()
                                         : readOrCreatePart(output.value(part).readAll(), ns, u"styles"_s);
        writeGeneratedStyles(styles, data.addedStyles, data.model.styles.paragraphDefaults, pictures);
        output.insert(part, styles.toByteArray(-1));
    }
    if (!data.addedNumbering.isEmpty()) {
        const auto part = ensureDocumentPart(output, data.mainPart, u"numbering"_s, ns == StrictWordNs);
        auto numbering = readOrCreatePart(output.value(part).readAll(), ns, u"numbering"_s);
        writeGeneratedNumbering(numbering, data.model.numbering, data.addedNumbering);
        output.insert(part, numbering.toByteArray(-1));
    }
    for (const auto kind : {NoteKind::Footnote, NoteKind::Endnote}) {
        const auto &added = data.addedNotes.at(int(kind));
        if (added.isEmpty())
            continue;
        QSet<int> referenced;
        const auto reference = noteTag(kind).toString() + u"Reference";
        visitElements(body, [&](const QDomElement &node) {
            if (isWord(node, reference)) {
                const int id = integer(node, u"id", -1);
                if (added.contains(id))
                    referenced.insert(id);
            }
        });
        if (referenced.isEmpty())
            continue;
        const auto type = notePartType(kind);
        const auto part = ensureDocumentPart(output, data.mainPart, type, ns == StrictWordNs);
        auto notes = readOrCreatePart(output.value(part).readAll(), ns, type);
        auto ids = referenced.values();
        std::ranges::sort(ids);
        for (const int id : ids)
            appendNote(notes, kind, id, data.notes.at(int(kind)).value(id));
        output.insert(part, notes.toByteArray(-1));
    }
    if (writeBibliography) {
        auto part = data.bibliographyPart;
        QDomDocument sources;
        if (part.isEmpty()) {
            const bool strict = ns == StrictWordNs;
            part = createDocumentPart(output, data.mainPart, u"customXml"_s, strict, u"application/xml"_s).first;
            const auto props = createDocumentPart(output, part, u"customXmlProps"_s, strict,
                u"application/vnd.openxmlformats-officedocument.customXmlProperties+xml"_s).first;
            output.insert(props, citationProperties());
        } else {
            readXml(sources, output.value(part).readAll());
        }
        writeCitationSources(sources, citationStyle, data.addedCitations);
        output.insert(part, sources.toByteArray(-1));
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
                count += sources.at(source).protectedStatistics.characters;
                continue;
            }
        }
        const auto text = block.text();
        if (!hasRevisionMarks())
            count += countTextCharacters(text);
        if (!hasRevisionMarks() && !text.contains(QChar::ObjectReplacementCharacter))
            continue;
        for (auto item = block.begin(); !item.atEnd(); ++item) {
            const auto fragment = item.fragment();
            const auto format = fragment.charFormat();
            if (RevisionMark::from(format).isDeletion())
                continue;
            if (hasRevisionMarks())
                count += countTextCharacters(fragment.text());
            const auto picture = PictureObject::fromFormat(format);
            if (picture && picture->shape && picture->shape->text) {
                qsizetype shapeCount = 0;
                for (const auto &paragraph : picture->shape->text->paragraphs)
                    for (const auto &run : paragraph.runs)
                        if (!RevisionMark::from(run.format).isDeletion())
                            shapeCount += countTextCharacters(run.text);
                count += fragment.text().count(QChar::ObjectReplacementCharacter) * shapeCount;
            }
        }
    }
    return count;
}

DocumentStatistics DocxFile::bodyStatistics(const QTextDocument &document) const
{
    DocumentStatistics stats;
    const auto &sources = m_data->blocks;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        const auto format = block.blockFormat();
        if (block.text().isEmpty() && format.boolProperty(DocumentBlock::TableSeparator))
            continue;
        if (DocumentBlock::isProtected(block) && format.hasProperty(DocumentAdapter::SourceBlock)) {
            const int source = format.intProperty(DocumentAdapter::SourceBlock);
            if (source >= 0 && source < sources.size() && sources.at(source).protectedContent) {
                stats += sources.at(source).protectedStatistics;
                continue;
            }
        }
        QString text;
        for (auto item = block.begin(); !item.atEnd(); ++item) {
            const auto fragment = item.fragment();
            if (RevisionMark::from(fragment.charFormat()).isDeletion())
                continue;
            const auto picture = PictureObject::fromFormat(fragment.charFormat());
            if (picture && picture->shape && picture->shape->text) {
                for (const auto &paragraph : picture->shape->text->paragraphs) {
                    QString shapeText;
                    for (const auto &run : paragraph.runs)
                        if (!RevisionMark::from(run.format).isDeletion())
                            shapeText += run.text;
                    stats.addParagraph(shapeText);
                }
            } else {
                text += fragment.text();
            }
        }
        stats.addParagraph(text);
    }
    return stats;
}

QString DocxFile::previewNotice() const
{
    QStringList details;
    if (!m_data->importWarnings.isEmpty())
        details.append(u".doc 部分内容未能导入（%1）"_s.arg(m_data->importWarnings.join(u"、"_s)));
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
