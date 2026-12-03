#pragma once

#include "model/document/Story.h"

#include <QRect>
#include <optional>

class QTextBlock;
class QTextDocument;
class QTextTable;
struct Document;
struct Table;

namespace DocumentAdapter {

inline constexpr int SourceBlock = QTextFormat::UserProperty + 1;
inline constexpr int SourceRun = QTextFormat::UserProperty + 3;
inline constexpr int SourceTable = QTextFormat::UserProperty + 15;
inline constexpr int DefaultWordFontMetrics = QTextFormat::UserProperty + 54;
inline constexpr int CharacterSpacingControl = QTextFormat::UserProperty + 60;
inline constexpr int LegacyPunctuationMetrics = QTextFormat::UserProperty + 62;

QList<Table> populate(const Document &model, QTextDocument &document);
Paragraph captureParagraph(const QTextBlock &block);
std::optional<Story> captureBody(const QTextDocument &document, const QList<Table> &previews, const QString &partName);
Story captureSelection(const QTextDocument &document, int first, int last,
                       const QTextTable *table, QRect cells, bool &removedDeletedText);
void populateFragment(QTextDocument &document, const Story &story);

}
