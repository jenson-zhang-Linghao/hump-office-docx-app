#pragma once

#include "io/zip/ZipPackage.h"
#include "model/inline/Picture.h"

#include <QDomDocument>
#include <functional>

namespace Docx {

using ImageLoader = std::function<QImage(const QString &)>;
PictureRef readPicture(const QDomElement &drawing, const ImageLoader &loadImage);
QDomElement rewritePicture(QDomDocument &xml, const QDomElement &sourceRun, const Picture &before, const Picture &picture);

class PictureWriter
{
public:
    PictureWriter(ZipPackage &parts, const QString &mainPart, const QDomDocument &source);
    QDomElement drawing(QDomDocument &xml, const Picture &picture);
    QDomElement hyperlink(QDomDocument &xml, const QString &target);
    void finish();
    QString error() const { return m_error; }

private:
    bool openRelationships();
    QString storeImage(const QImage &image);
    ZipPackage &m_parts;
    QString m_base;
    QString m_relationshipPart;
    QDomDocument m_relationships;
    QDomDocument m_contentTypes;
    bool m_strict;
    int m_nextMedia = 1;
    quint64 m_nextDrawing = 1;
    bool m_changed = false;
    bool m_contentTypesChanged = false;
    QString m_error;
};

}
