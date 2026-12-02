#pragma once

#include <QTextFormat>

namespace WordFont {

bool isSong(const QString &family);
bool hasEastAsianGlyph(QStringView text);
QTextCharFormat displayFormat(QTextCharFormat format, bool eastAsian = false);
qreal songLineHeight(const QTextCharFormat &format, QStringView text, const QFont &defaultFont, qreal dpi);

}
