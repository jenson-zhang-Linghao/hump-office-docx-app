#pragma once

#include "model/review/Comment.h"
#include "model/review/Revision.h"
#include "model/review/DocumentStatistics.h"

#include "model/document/Document.h"
#include "model/table/Table.h"
#include <QString>
#include <QMap>
#include <memory>

class QTextDocument;
struct GalleryStyle;

class DocxFile
{
public:
    DocxFile();
    ~DocxFile();

    bool open(const QString &path, QString &error);
    bool isLegacyImport() const;
    void populate(QTextDocument &document);
    bool save(const QString &path, const QTextDocument &document, QString &error) const;
    int bookmarkSource(const QString &name) const;
    QMap<int, QString> notes(NoteKind kind) const;
    int createNote(NoteKind kind, const QString &text);
    const QList<CitationSource> &citationSources() const;
    QString addCitationSource(CitationSource source);
    int createComment(const QString &text);
    QMap<int, QString> comments() const;
    QMap<int, DocumentComment> commentRecords() const;
    bool isOriginallyUnlocatedComment(int id) const;
    bool trackingRevisions() const;
    bool setTrackingRevisions(bool enabled);
    bool hasRevisionMarks() const;
    RevisionMark createRevision(RevisionKind kind);
    int reviewRevision() const;
    bool hasReviewChanges() const;
    void markReviewSaved();
    DocumentStatistics bodyStatistics(const QTextDocument &document) const;
    QString ensurePageBand(int section, HeaderFooterType type, bool header);
    bool insertPageNumber(int section, HeaderFooterType type, bool header);
    bool populateEditableBand(const QString &part, QTextDocument &document) const;
    bool updateBand(const QString &part, const QTextDocument &document);
    bool hasBandChanges() const;
    int bandRevision() const;
    void markBandsSaved();
    qsizetype bodyCharacterCount(const QTextDocument &document) const;
    QString previewNotice() const;
    const Document &model() const;
    Paragraph galleryStyle(const GalleryStyle &preset);
    int defineNumbering(QHash<int, NumberingLevel> levels, const QString &name);
    const QList<PageSection> &sections() const;
    const QList<Table> &tables() const;

private:
    struct Data;
    std::unique_ptr<Data> m_data;
};
