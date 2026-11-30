#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <memory>

class QFile;
class QTemporaryDir;

struct ZipPart
{
    ZipPart() = default;
    ZipPart(QByteArray bytes);
    ZipPart(std::shared_ptr<const QTemporaryDir> directory, qint64 offset, qint64 length);

    qint64 size() const;
    QByteArray readAll() const;
    bool openBackingFile(QFile &file) const;

    QByteArray bytes;
    std::shared_ptr<const QTemporaryDir> directory;
    qint64 offset = 0;
    qint64 length = 0;
};

using ZipPackage = QMap<QString, QByteArray>;
using DocxPackage = QMap<QString, ZipPart>;

bool readZip(const QString &path, ZipPackage &parts, QString &error);
bool readZip(const QString &path, DocxPackage &parts, QString &error);
bool writeZip(const QString &path, const ZipPackage &parts, QString &error);
bool writeZip(const QString &path, const DocxPackage &parts, QString &error);
