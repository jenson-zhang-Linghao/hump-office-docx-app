#pragma once

#include "io/zip/ZipPackage.h"
#include <QStringList>

namespace LegacyDoc {

bool isCompoundFile(QByteArrayView data);
bool importFile(const QString &path, DocxPackage &parts, QStringList &warnings, QString &error);

}
