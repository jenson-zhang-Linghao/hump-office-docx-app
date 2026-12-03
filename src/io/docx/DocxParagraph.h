#pragma once

#include "io/docx/drawing/DocxPicture.h"
#include "model/block/Paragraph.h"
#include "model/review/DocumentStatistics.h"
#include "model/reference/References.h"
#include "model/style/StyleSheet.h"

#include <QDomDocument>
#include <QMap>
#include <QSet>

namespace Docx {

struct RunSource
{
    QDomElement element;
    QString text;
    QTextCharFormat format;
    PictureRef picture;
    QDomElement hyperlink;
    bool omitLeadingPageBreak = false;
};

struct BlockSource
{
    QDomElement element;
    Paragraph snapshot;
    bool protectedContent = false;
    DocumentStatistics protectedStatistics;
    bool leadingPageBreak = false;
};

struct ParagraphPageBreak
{
    bool present = false;
    QDomElement leading;
};

struct ThemeFonts
{
    ThemeFonts(const QDomDocument &theme = {}, const QDomElement &settings = {});
    QString resolve(const QString &name, const QString &language) const;

    struct Collection {
        QString latin;
        QString eastAsian;
        QString complex;
        QMap<QString, QString> scripts;
    };
    Collection major;
    Collection minor;
    QString eastAsianLanguage;
    QString complexLanguage;
};

struct Styles
{
    explicit Styles(const QDomDocument &xml, const ThemeFonts &theme = {}, QChar decimal = u'.',
                    bool fixedAutoSpacing = false);
    void apply(const QString &id, Paragraph *paragraph, QTextCharFormat &text) const;

    QMap<QString, QDomElement> byId;
    StyleSheet model;
    ThemeFonts theme;
    QChar decimal;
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

bool simpleParagraph(const QDomElement &paragraph, const Styles &styles,
                     const QDomElement &leadingPageBreak = {}, const QSet<QString> &crossParagraphBookmarks = {});
void previewText(const QDomElement &element, QString &text);
ParagraphPageBreak readParagraphPageBreak(const QDomElement &paragraph);
void readParagraphStyle(const Styles &styles, const QDomElement &properties, Paragraph &paragraph);
Numbering readNumbering(const QDomDocument &xml, const Styles &styles);
QList<Run> readDisplayRuns(const QDomElement &paragraph, const Styles &styles,
                          const QTextCharFormat &textFormat, const QDomElement &leadingPageBreak = {});
QList<Run> readEditableRuns(const QDomElement &paragraph, const Styles &styles,
                            const QTextCharFormat &format, QList<RunSource> &sources,
                            const QDomElement &leadingPageBreak = {}, bool contentsResult = false);
QDomElement writeParagraph(QDomDocument &xml, const Paragraph &paragraph, const BlockSource *source,
                           bool keepAttributes, const QList<RunSource> &runs, PictureWriter &pictures,
                           const QTextBlockFormat &paragraphDefaults = {});

}
