#pragma once

#include "io/doc/DocBytes.h"

#include <QHash>
#include <QList>

namespace LegacyDoc {

// FibRgFcLcb97 indices shared by the later binary Word versions.
enum TableIndex {
    StylesTable = 1, SectionsTable = 6, HeadersTable = 11, CharacterPages = 12,
    ParagraphPages = 13, FontsTable = 15, SettingsTable = 31, PiecesTable = 33,
    ListsTable = 73, ListOverrides = 74
};

class Plc
{
public:
    Plc(Bytes data = {}, qsizetype recordSize = 0);
    qsizetype count() const { return m_count; }
    quint32 position(qsizetype index) const;
    Bytes record(qsizetype index) const;
    qsizetype find(quint32 value) const;

private:
    Bytes m_data;
    qsizetype m_recordSize;
    qsizetype m_count = 0;
};

struct Sprm { quint16 code; Bytes operand; };
using Properties = QList<Sprm>;
Properties readProperties(Bytes data);
Bytes property(const Properties &properties, quint16 code);
int byteProperty(const Properties &properties, quint16 code, int fallback = 0);

struct CharacterRun { qsizetype end; Properties properties; };
struct ParagraphRun { int style = 0; Properties properties; };

class BinaryWord
{
public:
    explicit BinaryWord(Bytes source);
    Bytes table(TableIndex index) const;
    Bytes listLevels() const;
    CharacterRun characterAt(qsizetype cp) const;
    ParagraphRun paragraphAt(qsizetype cp) const;

    QByteArray word;
    QByteArray data;
    QString text;
    qsizetype bodyLength = 0;
    qsizetype footnoteLength = 0;
    qsizetype headerLength = 0;
    bool hasOtherStories = false;
    bool hasObjects = false;

private:
    struct Piece { qsizetype start, end, offset; int width; Properties properties; };
    struct Format { quint32 end = 0; Bytes bytes; };
    const Piece &pieceAt(qsizetype cp) const;
    void readPieces(qsizetype expectedLength);
    Format formatAt(const Plc &locations, quint32 offset, bool paragraph) const;

    QByteArray m_table;
    qsizetype m_pairs = 0;
    int m_pairCount = 0;
    QList<Piece> m_pieces;
    Plc m_characterPages;
    Plc m_paragraphPages;
    mutable QHash<const char *, Properties> m_characterCache;
    mutable QHash<const char *, ParagraphRun> m_paragraphCache;
};

}
