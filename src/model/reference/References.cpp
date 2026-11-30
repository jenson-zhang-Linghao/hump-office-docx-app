#include "model/reference/References.h"
#include "editor/qt/DocumentBlock.h"

#include <QRegularExpression>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace Reference {

int outlineLevel(const QTextBlockFormat &format)
{
    if (format.hasProperty(QTextFormat::HeadingLevel))
        return format.headingLevel();
    static const QRegularExpression name(u"^(?:heading|标题)\\s*([1-9])$"_s, QRegularExpression::CaseInsensitiveOption);
    return name.match(format.stringProperty(DocumentBlock::ParagraphStyle).trimmed()).captured(1).toInt();
}

QString fieldName(QStringView instruction)
{
    instruction = instruction.trimmed();
    const auto end = std::ranges::find_if(instruction, [](QChar ch) { return ch.isSpace(); });
    return instruction.first(end - instruction.begin()).toString().toUpper();
}

QString fieldArgument(QStringView instruction)
{
    static const QRegularExpression operand(u"^\\s*\\S+\\s+(?:\"([^\"]+)\"|([^\\s\\\\]+))"_s);
    const auto match = operand.matchView(instruction);
    return match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
}

Group groupForInstruction(QStringView instruction)
{
    const auto name = fieldName(instruction);
    if (name == u"BIBLIOGRAPHY")
        return Group::Bibliography;
    if (name != u"TOC")
        return Group::None;
    static const QRegularExpression captions(uR"re(\s\\(?:c\s+|t\s+"Caption,))re"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    return captions.matchView(instruction).hasMatch() ? Group::Figures : Group::Contents;
}

QString sequenceName(CaptionKind kind)
{
    return kind == CaptionKind::Figure ? u"Figure"_s : u"Table"_s;
}

QString captionLabel(CaptionKind kind)
{
    return kind == CaptionKind::Figure ? u"图"_s : u"表"_s;
}

QStringList authorNames(const QString &authors)
{
    static const QRegularExpression separator(u"[;；]"_s);
    auto names = authors.split(separator, Qt::SkipEmptyParts);
    for (auto &name : names)
        name = name.trimmed();
    names.removeAll(QString());
    return names;
}

QPair<QString, QString> splitAuthor(const QString &author)
{
    const auto comma = author.indexOf(u',');
    if (comma >= 0)
        return {author.mid(comma + 1).trimmed(), author.left(comma).trimmed()};
    const auto name = author.simplified();
    const auto last = name.lastIndexOf(u' ');
    static const QRegularExpression han(u"\\p{Han}"_s);
    if (last < 0 || name.contains(han))
        return {QString{}, name};
    return {name.left(last), name.mid(last + 1)};
}

namespace {

QString shortAuthor(const CitationSource &source, CitationStyle style)
{
    auto names = authorNames(source.author);
    if (names.isEmpty())
        return source.title;
    for (auto &name : names)
        name = splitAuthor(name).second;
    if (names.size() == 1)
        return names.first();
    if (names.size() == 2)
        return names.join(style == CitationStyle::APA ? u" & "_s : u" and "_s);
    return names.first() + u" et al.";
}

QString dateText(const CitationSource &source, const QList<CitationSource> &sources)
{
    const auto author = shortAuthor(source, CitationStyle::APA);
    const auto year = source.year.isEmpty() ? u"n.d."_s : source.year;
    QList<QPair<QString, QString>> peers;
    for (const auto &other : sources) {
        const auto date = other.year.isEmpty() ? u"n.d."_s : other.year;
        if (date == year && shortAuthor(other, CitationStyle::APA) == author)
            peers.append({other.title, other.tag});
    }
    std::ranges::sort(peers);
    if (peers.size() < 2)
        return year;
    const auto index = peers.indexOf({source.title, source.tag});
    return index >= 0 && index < 26 ? year + QChar(ushort(u'a' + index)) : year;
}

QString sentence(const QString &text)
{
    if (text.isEmpty() || QStringView(u".。!?！？").contains(text.back()))
        return text;
    return text + u'.';
}

}

QString citationText(const CitationSource &source, CitationStyle style, const QList<CitationSource> &sources)
{
    const auto author = shortAuthor(source, style);
    if (style == CitationStyle::MLA)
        return u"(%1)"_s.arg(author);
    return u"(%1, %2)"_s.arg(author, dateText(source, sources));
}

QString bibliographyText(const CitationSource &source, CitationStyle style, const QList<CitationSource> &sources)
{
    auto names = authorNames(source.author);
    static const QRegularExpression nameParts(u"[\\s-]+"_s);
    for (auto &name : names) {
        const auto [given, last] = splitAuthor(name);
        if (given.isEmpty()) {
            name = last;
        } else if (style == CitationStyle::MLA) {
            name = last + u", " + given;
        } else {
            auto initials = given.split(nameParts, Qt::SkipEmptyParts);
            for (auto &initial : initials)
                initial = initial.left(1) + u'.';
            name = last + u", " + initials.join(u' ');
        }
    }
    QStringList parts;
    if (style == CitationStyle::MLA) {
        const auto title = source.type == u"Book" ? source.title : u"“%1”"_s.arg(source.title);
        QStringList publisher{source.container, source.year};
        publisher.removeAll(QString());
        parts = {sentence(names.join(u", and "_s)), sentence(title), sentence(publisher.join(u", "_s)), sentence(source.url)};
    } else {
        auto authors = names.join(u", "_s);
        if (names.size() > 1) {
            const auto last = names.takeLast();
            authors = names.join(u", "_s) + u" & " + last;
        }
        parts = {sentence(authors), u"(%1)."_s.arg(dateText(source, sources)),
                 sentence(source.title), sentence(source.container), source.url};
    }
    parts.removeAll(QString());
    return parts.join(u' ');
}

QTextCharFormat textFormat(QTextCharFormat format)
{
    if (format.hasProperty(NoteId))
        format.clearProperty(QTextFormat::TextVerticalAlignment);
    if (format.hasProperty(Instruction) || format.hasProperty(NoteId)) {
        format.clearProperty(QTextFormat::IsAnchor);
        format.clearProperty(QTextFormat::AnchorHref);
    }
    for (const auto key : {Instruction, FieldIdentity, NoteId, NoteType})
        format.clearProperty(key);
    return format;
}

}
