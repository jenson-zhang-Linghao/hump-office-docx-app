#pragma once

#include "model/document/Document.h"
#include "model/table/Table.h"
#include <QString>
#include <memory>

class QTextDocument;
struct GalleryStyle;

class DocxFile
{
public:
    DocxFile();
    ~DocxFile();

    bool open(const QString &path, QString &error);
    void populate(QTextDocument &document);
    bool save(const QString &path, const QTextDocument &document, QString &error) const;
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
