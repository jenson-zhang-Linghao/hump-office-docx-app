#pragma once

#include <QTextFormat>

class QPaintDevice;
class QTextCursor;
class QTextDocument;
enum class CharacterSpacingControl;

namespace WordFont {

bool isSong(const QString &family);
bool hasEastAsianGlyph(QStringView text);
bool needsEastAsianFallbackMetrics(const QTextCharFormat &format);
QTextCharFormat displayFormat(QTextCharFormat format, bool eastAsian = false);
void applyParagraphSpacing(QTextBlockFormat &format, const QTextCharFormat &text,
                          const QFont &defaultFont, const QPaintDevice *device, qreal pitch = 0);
qreal emSize(const QTextCharFormat &format, const QFont &defaultFont, qreal dpi);
void fitJustifiedPunctuation(const QTextCursor &end, qreal width, const QPaintDevice &device);
qreal songLineHeight(const QTextCharFormat &format, QStringView text, const QFont &defaultFont, qreal dpi);
struct Spacing
{
    CharacterSpacingControl mode;
    bool legacyMetrics;
};

Spacing spacingControl(const QTextDocument &document);
void insertText(QTextCursor &cursor, const QString &text, const QTextCharFormat &format,
                Spacing spacing, const QPaintDevice *device);

}
