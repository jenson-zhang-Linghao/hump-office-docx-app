#include "io/docx/reference/DocxReferences.h"
#include "io/docx/DocxParagraph.h"
#include "io/docx/DocxXml.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUuid>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace Docx {
namespace {

QString fieldControl(const QDomElement &run)
{
    return isWord(run, u"r") ? attr(child(run, u"fldChar"), u"fldCharType") : QString{};
}

bool supportedInlineField(QStringView instruction)
{
    const auto name = Reference::fieldName(instruction);
    return name == u"CITATION" || name == u"REF" || name == u"PAGEREF" || name == u"SEQ" || name == u"STYLEREF"
        || name == u"PAGE" || name == u"NUMPAGES" || name == u"SECTIONPAGES"
        || (name == u"HYPERLINK" && !hyperlinkFieldTarget(instruction).isEmpty());
}

QDomElement runPayload(const QDomElement &run)
{
    auto token = run.firstChildElement();
    if (isWord(token, u"rPr"))
        token = token.nextSiblingElement();
    return token;
}

bool standaloneControl(const QDomElement &run, QStringView name)
{
    const auto token = runPayload(run);
    return isWord(run, u"r") && isWord(token, name) && token.nextSiblingElement().isNull();
}

void appendControl(QDomDocument &xml, QDomElement paragraph, const QString &type)
{
    auto run = createWord(xml, u"r");
    auto control = createWord(xml, u"fldChar");
    setAttr(control, u"fldCharType", type);
    run.appendChild(control);
    paragraph.appendChild(run);
}

constexpr auto BibNs = u"http://schemas.openxmlformats.org/officeDocument/2006/bibliography";
constexpr auto LegacyBibNs = u"http://schemas.microsoft.com/office/word/2004/10/bibliography";

QDomElement bibliographyChild(const QDomElement &element, QStringView key)
{
    for (auto node = element.firstChildElement(); !node.isNull(); node = node.nextSiblingElement())
        if (localName(node.tagName()) == key && elementNamespace(node) == elementNamespace(element))
            return node;
    return {};
}

QDomElement appendBib(QDomDocument &xml, QDomElement parent, QStringView name, const QString &value = {})
{
    auto node = xml.createElementNS(elementNamespace(parent), u"b:"_s + name);
    if (!value.isEmpty())
        node.appendChild(xml.createTextNode(value));
    parent.appendChild(node);
    return node;
}

}

QString hyperlinkFieldTarget(QStringView instruction)
{
    if (Reference::fieldName(instruction) != u"HYPERLINK")
        return {};
    static const QRegularExpression location(uR"rx((?:^|\s)\\l\s+(?:"([^"]+)"|([^\s\\]+)))rx"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    const auto match = location.matchView(instruction);
    const auto bookmark = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
    const auto target = Reference::fieldArgument(instruction);
    if (target.isEmpty())
        return bookmark.isEmpty() ? QString{} : u'#' + bookmark;
    if (target.startsWith(u'#'))
        return target.size() > 1 ? target : QString{};
    auto url = QUrl(target);
    const auto scheme = url.scheme();
    const bool website = (scheme == u"http" || scheme == u"https") && !url.host().isEmpty();
    const bool email = scheme == u"mailto" && !url.path().isEmpty();
    if (!url.isValid() || (!website && !email))
        return {};
    if (bookmark.isEmpty())
        return target;
    url.setFragment(bookmark);
    return url.toString();
}

std::optional<InlineReference> inlineReference(const QDomElement &first)
{
    InlineReference field;
    if (isWord(first, u"fldSimple")) {
        field.instruction = attr(first, u"instr");
        field.last = first;
        for (auto run = first.firstChildElement(); !run.isNull(); run = run.nextSiblingElement())
            field.runs.append(run);
    } else if (fieldControl(first) == u"begin" && standaloneControl(first, u"fldChar")) {
        bool separated = false;
        for (auto run = first.nextSiblingElement(); isWord(run, u"r"); run = run.nextSiblingElement()) {
            const auto token = fieldControl(run);
            if (!separated && token == u"separate" && standaloneControl(run, u"fldChar")) {
                separated = true;
            } else if (separated && token == u"end" && standaloneControl(run, u"fldChar")) {
                field.last = run;
                break;
            } else if (!separated && standaloneControl(run, u"instrText")) {
                field.instruction += child(run, u"instrText").text();
            } else if (!separated && runPayload(run).isNull()) {
                // Word can put a formatting-only run between the instruction and its result.
                continue;
            } else if (separated && token.isEmpty()) {
                field.runs.append(run);
            } else {
                return {};
            }
        }
    }
    if (field.last.isNull() || field.runs.isEmpty() || !supportedInlineField(field.instruction))
        return {};
    return field;
}

std::optional<ReferenceSection> referenceSection(const QDomElement &first, const Styles &styles)
{
    if (!isWord(first, u"p"))
        return {};
    auto begin = first.firstChildElement();
    if (isWord(begin, u"pPr"))
        begin = begin.nextSiblingElement();
    if (fieldControl(begin) != u"begin" || !standaloneControl(begin, u"fldChar"))
        return {};

    QString instruction;
    auto separator = begin.nextSiblingElement();
    while (standaloneControl(separator, u"instrText")) {
        instruction += child(separator, u"instrText").text();
        separator = separator.nextSiblingElement();
    }
    const auto kind = Reference::groupForInstruction(instruction);
    if (kind == Reference::Group::None || fieldControl(separator) != u"separate" || !standaloneControl(separator, u"fldChar"))
        return {};

    int depth = 1;
    for (auto paragraph = first; isWord(paragraph, u"p"); paragraph = paragraph.nextSiblingElement()) {
        if (!child(child(paragraph, u"pPr"), u"sectPr").isNull())
            return {};
        auto cleaned = paragraph.cloneNode(false).toElement();
        const auto properties = child(paragraph, u"pPr");
        if (!properties.isNull())
            cleaned.appendChild(properties.cloneNode(true));
        const auto start = paragraph == first ? separator.nextSiblingElement() : paragraph.firstChildElement();
        for (auto node = start; !node.isNull(); node = node.nextSiblingElement()) {
            if (isWord(node, u"pPr"))
                continue;
            const auto control = fieldControl(node);
            if (control == u"begin")
                ++depth;
            else if (control == u"end")
                --depth;
            if (depth == 0) {
                if (node.nextSiblingElement().isNull() && standaloneControl(node, u"fldChar") && simpleParagraph(cleaned, styles))
                    return ReferenceSection{kind, instruction, paragraph};
                return {};
            }
            cleaned.appendChild(node.cloneNode(true));
        }
        if (!simpleParagraph(cleaned, styles))
            return {};
    }
    return {};
}

QDomElement contentsControl(const QDomElement &element, const Styles &styles)
{
    if (!isWord(element, u"sdt"))
        return {};
    const auto gallery = child(child(child(element, u"sdtPr"), u"docPartObj"), u"docPartGallery");
    if (attr(gallery, u"val").compare(u"Table of Contents", Qt::CaseInsensitive) != 0)
        return {};
    const auto content = child(element, u"sdtContent");
    bool found = false;
    for (auto paragraph = content.firstChildElement(); !paragraph.isNull(); paragraph = paragraph.nextSiblingElement()) {
        if (!isWord(paragraph, u"p") || !child(child(paragraph, u"pPr"), u"sectPr").isNull())
            return {};
        if (!found) {
            if (const auto group = referenceSection(paragraph, styles); group && group->kind == Reference::Group::Contents) {
                found = true;
                paragraph = group->last;
                continue;
            }
        }
        if (!simpleParagraph(paragraph, styles))
            return {};
    }
    return found ? content : QDomElement{};
}

void appendFieldStart(QDomDocument &xml, QDomElement paragraph, const QString &instruction)
{
    appendControl(xml, paragraph, u"begin"_s);
    auto run = createWord(xml, u"r");
    auto code = createWord(xml, u"instrText");
    code.setAttribute(u"xml:space"_s, u"preserve"_s);
    code.appendChild(xml.createTextNode(instruction));
    run.appendChild(code);
    paragraph.appendChild(run);
    appendControl(xml, paragraph, u"separate"_s);
}

void appendFieldEnd(QDomDocument &xml, QDomElement paragraph)
{
    appendControl(xml, paragraph, u"end"_s);
}

QStringView noteTag(NoteKind kind)
{
    return kind == NoteKind::Footnote ? u"footnote" : u"endnote";
}

QString notePartType(NoteKind kind)
{
    return noteTag(kind).toString() + u's';
}

QMap<int, QString> readNotes(const QDomDocument &xml, NoteKind kind, const Styles &styles)
{
    QMap<int, QString> notes;
    for (auto item = xml.documentElement().firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
        const int id = integer(item, u"id", -1);
        const auto role = attr(item, u"type");
        if (id < 0 || !isWord(item, noteTag(kind)) || (!role.isEmpty() && role != u"normal"))
            continue;
        QStringList lines;
        for (auto paragraph = item.firstChildElement(); !paragraph.isNull(); paragraph = paragraph.nextSiblingElement()) {
            if (!isWord(paragraph, u"p"))
                continue;
            QString line;
            for (const auto &run : readDisplayRuns(paragraph, styles, {}))
                line += run.text;
            lines.append(line);
        }
        notes.insert(id, lines.join(u'\n').trimmed());
    }
    return notes;
}

void appendNote(QDomDocument &xml, NoteKind kind, int id, const QString &text)
{
    auto root = xml.documentElement();
    const auto element = noteTag(kind);
    if (root.firstChildElement().isNull()) {
        for (const auto &[index, label] : {std::pair{-1, u"separator"_s}, {0, u"continuationSeparator"_s}}) {
            auto reserved = createWord(xml, element);
            setAttr(reserved, u"id", QString::number(index));
            setAttr(reserved, u"type", label);
            auto paragraph = createWord(xml, u"p");
            auto run = createWord(xml, u"r");
            run.appendChild(createWord(xml, label));
            paragraph.appendChild(run);
            reserved.appendChild(paragraph);
            root.appendChild(reserved);
        }
    }
    auto item = createWord(xml, element);
    setAttr(item, u"id", QString::number(id));
    const auto lines = text.split(u'\n');
    for (qsizetype i = 0; i < lines.size(); ++i) {
        auto paragraph = createWord(xml, u"p");
        if (i == 0) {
            auto marker = createWord(xml, u"r");
            auto properties = createWord(xml, u"rPr");
            auto vertical = createWord(xml, u"vertAlign");
            setAttr(vertical, u"val", u"superscript"_s);
            properties.appendChild(vertical);
            marker.appendChild(properties);
            marker.appendChild(createWord(xml, element.toString() + u"Ref"));
            paragraph.appendChild(marker);
        }
        auto run = createWord(xml, u"r");
        auto value = createWord(xml, u"t");
        value.setAttribute(u"xml:space"_s, u"preserve"_s);
        value.appendChild(xml.createTextNode(i == 0 ? u' ' + lines.at(i) : lines.at(i)));
        run.appendChild(value);
        paragraph.appendChild(run);
        item.appendChild(paragraph);
    }
    root.appendChild(item);
}

bool readCitationSources(const QDomDocument &xml, CitationStyle &style, QList<CitationSource> &sources)
{
    const auto root = xml.documentElement();
    const auto ns = elementNamespace(root);
    if (localName(root.tagName()) != u"Sources" || (ns != BibNs && ns != LegacyBibNs))
        return false;
    const auto selected = root.attribute(u"StyleName"_s) + u' ' + root.attribute(u"SelectedStyle"_s);
    if (selected.contains(u"MLA", Qt::CaseInsensitive))
        style = CitationStyle::MLA;
    for (auto node = root.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (localName(node.tagName()) != u"Source" || elementNamespace(node) != ns)
            continue;
        const auto value = [&](QStringView key) { return bibliographyChild(node, key).text().trimmed(); };
        const auto tag = value(u"Tag");
        if (tag.isEmpty() || std::ranges::find(sources, tag, &CitationSource::tag) != sources.end())
            continue;
        const auto authors = bibliographyChild(bibliographyChild(node, u"Author"), u"Author");
        QStringList names;
        const auto list = bibliographyChild(authors, u"NameList");
        for (auto person = list.firstChildElement(); !person.isNull(); person = person.nextSiblingElement()) {
            if (localName(person.tagName()) != u"Person")
                continue;
            const auto last = bibliographyChild(person, u"Last").text().trimmed();
            QStringList given{bibliographyChild(person, u"First").text().trimmed(),
                              bibliographyChild(person, u"Middle").text().trimmed()};
            given.removeAll(QString());
            if (!last.isEmpty())
                names.append(given.isEmpty() ? last : last + u", " + given.join(u' '));
        }
        const auto corporate = bibliographyChild(authors, u"Corporate").text().trimmed();
        auto container = value(u"JournalName");
        if (container.isEmpty())
            container = value(u"InternetSiteTitle");
        if (container.isEmpty())
            container = value(u"Publisher");
        sources.append({tag, value(u"SourceType"), corporate.isEmpty() ? names.join(u'；') : corporate,
                        value(u"Title").isEmpty() ? tag : value(u"Title"), value(u"Year"), container, value(u"URL")});
    }
    return true;
}

void writeCitationSources(QDomDocument &xml, CitationStyle style, const QList<CitationSource> &additions)
{
    auto root = xml.documentElement();
    if (root.isNull()) {
        root = xml.createElementNS(QString(BibNs), u"b:Sources"_s);
        xml.appendChild(root);
    }
    root.setAttribute(u"StyleName"_s, style == CitationStyle::MLA ? u"MLA"_s : u"APA"_s);
    root.setAttribute(u"SelectedStyle"_s, style == CitationStyle::MLA ? u"/MLA.XSL"_s : u"/APA.XSL"_s);
    QSet<QString> tags;
    for (auto node = root.firstChildElement(); !node.isNull(); node = node.nextSiblingElement())
        tags.insert(bibliographyChild(node, u"Tag").text());
    for (const auto &source : additions) {
        if (tags.contains(source.tag))
            continue;
        auto node = appendBib(xml, root, u"Source");
        appendBib(xml, node, u"Tag", source.tag);
        appendBib(xml, node, u"SourceType", source.type);
        const auto names = Reference::authorNames(source.author);
        if (!names.isEmpty()) {
            auto authors = appendBib(xml, appendBib(xml, node, u"Author"), u"Author");
            auto list = appendBib(xml, authors, u"NameList");
            for (const auto &name : names) {
                const auto [given, last] = Reference::splitAuthor(name);
                auto person = appendBib(xml, list, u"Person");
                appendBib(xml, person, u"Last", last);
                if (!given.isEmpty())
                    appendBib(xml, person, u"First", given);
            }
        }
        appendBib(xml, node, u"Title", source.title);
        if (!source.year.isEmpty())
            appendBib(xml, node, u"Year", source.year);
        if (!source.container.isEmpty())
            appendBib(xml, node, source.type == u"JournalArticle" ? u"JournalName" :
                   source.type == u"InternetSite" ? u"InternetSiteTitle" : u"Publisher", source.container);
        if (!source.url.isEmpty())
            appendBib(xml, node, u"URL", source.url);
    }
}

QByteArray citationProperties()
{
    QDomDocument xml;
    const QString ns = u"http://schemas.openxmlformats.org/officeDocument/2006/customXml"_s;
    auto item = xml.createElementNS(ns, u"ds:datastoreItem"_s);
    item.setAttributeNS(ns, u"ds:itemID"_s, QUuid::createUuid().toString().toUpper());
    auto refs = xml.createElementNS(ns, u"ds:schemaRefs"_s);
    auto ref = xml.createElementNS(ns, u"ds:schemaRef"_s);
    ref.setAttributeNS(ns, u"ds:uri"_s, QString(BibNs));
    refs.appendChild(ref);
    item.appendChild(refs);
    xml.appendChild(item);
    return xml.toByteArray(-1);
}

}
