#pragma once

#include "model/inline/Picture.h"

#include <QTextCursor>

namespace PictureObject {

PictureRef fromFormat(const QTextCharFormat &format);
QTextCharFormat textFormat(QTextCharFormat format);
QSizeF displaySize(const QTextCharFormat &format);
void registerRenderer(QTextDocument &document);
void insert(QTextCursor &cursor, const PictureRef &picture, QTextCharFormat format, QSizeF limit = {}, bool drawAnchored = false);

}
