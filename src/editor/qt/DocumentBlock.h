#pragma once

#include <QTextBlock>
#include <QTextFormat>

namespace DocumentBlock {

constexpr int Protected = QTextFormat::UserProperty + 2;
constexpr int SectionEnd = QTextFormat::UserProperty + 4;
constexpr int TableIndex = QTextFormat::UserProperty + 5;
constexpr int ParagraphStyle = QTextFormat::UserProperty + 7;
constexpr int ContextualSpacing = QTextFormat::UserProperty + 8;
constexpr int AutoSpaceLetters = QTextFormat::UserProperty + 9;
constexpr int AutoSpaceNumbers = QTextFormat::UserProperty + 10;
constexpr int FirstLineChars = QTextFormat::UserProperty + 11;
constexpr int EastAsianFont = QTextFormat::UserProperty + 12;
constexpr int LatinFont = QTextFormat::UserProperty + 13;
constexpr int TableSeparator = QTextFormat::UserProperty + 14;
constexpr int NumberingId = QTextFormat::UserProperty + 16;
constexpr int NumberingLevel = QTextFormat::UserProperty + 17;
constexpr int KeepLines = QTextFormat::UserProperty + 33;
constexpr int CoverPage = QTextFormat::UserProperty + 41;
constexpr int CommentIds = QTextFormat::UserProperty + 42;
constexpr int BookmarkBoundary = QTextFormat::UserProperty + 55;
constexpr int EmbeddedObjectPreview = QTextFormat::UserProperty + 58;
constexpr int FontHint = QTextFormat::UserProperty + 61;
constexpr int BeforeSpacingLines = QTextFormat::UserProperty + 64;
constexpr int AfterSpacingLines = QTextFormat::UserProperty + 65;
constexpr int BeforeAutoSpacing = QTextFormat::UserProperty + 66;
constexpr int AfterAutoSpacing = QTextFormat::UserProperty + 67;
constexpr int FixedAutoSpacing = QTextFormat::UserProperty + 68;
constexpr int CharacterStyle = QTextFormat::UserProperty + 24;
constexpr int Highlight = QTextFormat::UserProperty + 23;

inline bool isProtected(const QTextBlock &block)
{
    return block.blockFormat().boolProperty(Protected);
}

inline bool endsSection(const QTextBlock &block)
{
    return block.blockFormat().boolProperty(SectionEnd);
}

}
