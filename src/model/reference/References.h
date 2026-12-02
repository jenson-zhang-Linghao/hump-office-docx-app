#pragma once

#include <QStringList>
#include <QTextFormat>

enum class NoteKind { Footnote, Endnote };
enum class CitationStyle { APA, MLA };
enum class CaptionKind { Figure, Table };

struct CitationSource
{
    QString tag;
    QString type;
    QString author;
    QString title;
    QString year;
    QString container;
    QString url;
};

namespace Reference {

enum class Group { None, Contents, Figures, Bibliography };

inline constexpr int Instruction = QTextFormat::UserProperty + 44;
inline constexpr int FieldIdentity = QTextFormat::UserProperty + 45;
inline constexpr int NoteId = QTextFormat::UserProperty + 46;
inline constexpr int NoteType = QTextFormat::UserProperty + 47;
inline constexpr int Bookmark = QTextFormat::UserProperty + 48;
inline constexpr int GroupKind = QTextFormat::UserProperty + 49;
inline constexpr int GroupStart = QTextFormat::UserProperty + 50;
inline constexpr int GroupEnd = QTextFormat::UserProperty + 51;
inline constexpr int BibliographyStyle = QTextFormat::UserProperty + 52;
inline constexpr int TabLeader = QTextFormat::UserProperty + 53;
inline constexpr int ContentsEntry = QTextFormat::UserProperty + 57;

int outlineLevel(const QTextBlockFormat &format);
QString fieldName(QStringView instruction);
QString fieldArgument(QStringView instruction);
Group groupForInstruction(QStringView instruction);
QString sequenceName(CaptionKind kind);
QString captionLabel(CaptionKind kind);
QString citationText(const CitationSource &source, CitationStyle style, const QList<CitationSource> &sources);
QString bibliographyText(const CitationSource &source, CitationStyle style, const QList<CitationSource> &sources);
QStringList authorNames(const QString &authors);
QPair<QString, QString> splitAuthor(const QString &author);
QTextCharFormat textFormat(QTextCharFormat format);

}
