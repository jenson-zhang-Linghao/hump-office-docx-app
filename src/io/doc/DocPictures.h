#pragma once

#include "io/doc/DocBytes.h"

namespace LegacyDoc {

struct InlinePicture {
    QString extension;
    QByteArray bytes;
    qint64 widthEmu = 0;
    qint64 heightEmu = 0;
};

InlinePicture readInlinePicture(Bytes data, Bytes word, qsizetype offset);

}
