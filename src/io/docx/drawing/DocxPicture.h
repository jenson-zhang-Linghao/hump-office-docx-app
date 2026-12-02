#pragma once

#include "io/zip/ZipPackage.h"
#include "model/inline/Picture.h"

#include <QDomDocument>
#include <QSet>
#include <functional>

namespace Docx {

struct Styles;

using ImageLoader = std::function<DrawingImage(const QString &)>;
PictureRef readPicture(const QDomElement &drawing, const Styles &styles);
PictureRef readLegacyPicturePreview(const QDomElement &container, const Styles &styles);
PictureRef readPictureRun(const QDomElement &run, const Styles &styles, bool *legacyPreview = nullptr);

class PictureWriter
{
public:
    PictureWriter(DocxPackage &parts, const QString &mainPart, const QDomDocument &source);
    QDomElement drawing(QDomDocument &xml, const Picture &picture);
    QDomElement hyperlink(QDomDocument &xml, const QString &target);
    QDomElement rewrite(QDomDocument &xml, const QDomElement &sourceRun, const Picture &before, const Picture &picture);
    QString bookmarkId(const QString &name);
    void deferRevisionId(QDomElement wrapper, const QString &id);
    void finish(const QDomDocument &result);
    QString error() const { return m_error; }

private:
    bool openRelationships();
    void assignRevisionIds(const QDomElement &root);
    void removeUnusedImages(const QDomDocument &result);
    QString storeImage(const DrawingImage &image);
    DocxPackage &m_parts;
    QString m_base;
    QString m_relationshipPart;
    QDomDocument m_relationships;
    QDomDocument m_contentTypes;
    bool m_strict;
    int m_nextMedia = 1;
    quint64 m_nextDrawing = 1;
    QDomElement m_sourceRoot;
    qint64 m_nextBookmark = -1;
    QSet<QString> m_bookmarks;
    QSet<QString> m_replacedImages;
    QList<QPair<QDomElement, QString>> m_pendingRevisionIds;
    bool m_changed = false;
    bool m_contentTypesChanged = false;
    QString m_error;
};

}
