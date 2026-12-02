#pragma once

#include "model/reference/References.h"

#include <QDomDocument>
#include <QMap>
#include <optional>

namespace Docx {

struct Styles;

struct InlineReference
{
    QString instruction;
    QList<QDomElement> runs;
    QDomElement last;
};
std::optional<InlineReference> inlineReference(const QDomElement &first);
QString hyperlinkFieldTarget(QStringView instruction);

struct ReferenceSection
{
    Reference::Group kind;
    QString instruction;
    QDomElement last;
};
std::optional<ReferenceSection> referenceSection(const QDomElement &first, const Styles &styles);
QDomElement contentsControl(const QDomElement &element, const Styles &styles);
void appendFieldStart(QDomDocument &xml, QDomElement paragraph, const QString &instruction);
void appendFieldEnd(QDomDocument &xml, QDomElement paragraph);

QStringView noteTag(NoteKind kind);
QString notePartType(NoteKind kind);
QMap<int, QString> readNotes(const QDomDocument &xml, NoteKind kind, const Styles &styles);
void appendNote(QDomDocument &xml, NoteKind kind, int id, const QString &text);

bool readCitationSources(const QDomDocument &xml, CitationStyle &style, QList<CitationSource> &sources);
void writeCitationSources(QDomDocument &xml, CitationStyle style, const QList<CitationSource> &additions);
QByteArray citationProperties();

}
