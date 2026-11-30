#pragma once

#include "io/docx/drawing/DocxPicture.h"
#include "model/block/Paragraph.h"
#include "model/review/DocumentStatistics.h"
#include "model/reference/References.h"
#include "model/style/StyleSheet.h"

#include <QDomDocument>
#include <QMap>

namespace Docx {

struct RunSource
{
    QDomElement element;
    QString text;
    QTextCharFormat format;
    PictureRef picture;
    QDomElement hyperlink;
};

struct BlockSource
{
    QDomElement element;
    Paragraph snapshot;
    bool protectedContent = false;
    DocumentStatistics protectedStatistics;
};

struct Styles
{
    explicit Styles(const QDomDocument &xml);
    void apply(const QString &id, Paragraph *paragraph, QTextCharFormat &text) const;

    QMap<QString, QDomElement> byId;
    StyleSheet model;
    ImageLoader loadImage;
    std::function<QString(const QString &)> loadLink;
    std::function<int(NoteKind, int)> noteNumber;
};

// An unchanged element still identifies its source so the enclosing document can retain its original XML.
struct WrittenBlock
{
    QDomElement element;
    QDomElement unchangedSource;
};

bool simpleParagraph(const QDomElement &paragraph, const Styles &styles);
void previewText(const QDomElement &element, QString &text);
bool containsPageBreak(const QDomElement &paragraph);
void readParagraphStyle(const Styles &styles, const QDomElement &properties, Paragraph &paragraph);
Numbering readNumbering(const QDomDocument &xml);
QList<Run> readDisplayRuns(const QDomElement &paragraph, const Styles &styles,
                             const QTextCharFormat &textFormat);
QList<Run> readEditableRuns(const QDomElement &paragraph, const Styles &styles,
                            const QTextCharFormat &format, QList<RunSource> &sources);
QDomElement writeParagraph(QDomDocument &xml, const Paragraph &paragraph, const BlockSource *source,
                           bool keepAttributes, const QList<RunSource> &runs, PictureWriter &pictures);

}
