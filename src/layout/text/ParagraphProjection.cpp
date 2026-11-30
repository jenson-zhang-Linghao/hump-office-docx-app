#include "layout/DocumentLayout.h"
#include "model/inline/InlineTypography.h"
#include "model/review/Revision.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "layout/table/TableLayout.h"

#include <QPaintDevice>
#include <QStringList>
#include <utility>

namespace {
enum class CharacterKind { Other, EastAsian, EastAsianPunctuation, Letter, Number, Mark };

CharacterKind characterKind(char32_t code)
{
    if (code < 128) {
        if (code >= '0' && code <= '9')
            return CharacterKind::Number;
        if ((code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z'))
            return CharacterKind::Letter;
        return CharacterKind::Other;
    }
    const auto category = QChar::category(code);
    if (category >= QChar::Mark_NonSpacing && category <= QChar::Mark_Enclosing)
        return CharacterKind::Mark;
    const auto script = QChar::script(code);
    if (script == QChar::Script_Han || script == QChar::Script_Hiragana
        || script == QChar::Script_Katakana || script == QChar::Script_Hangul
        || (code >= 0x3000 && code <= 0x303f) || (code >= 0xff01 && code <= 0xff60)) {
        return QChar::isPunct(code) || QChar::isSpace(code) ? CharacterKind::EastAsianPunctuation
                                                           : CharacterKind::EastAsian;
    }
    return script == QChar::Script_Latin ? CharacterKind::Letter : CharacterKind::Other;
}

CharacterKind characterKind(QStringView text, int &offset)
{
    char32_t code = text.at(offset++).unicode();
    if (QChar::isHighSurrogate(code) && offset < text.size() && text.at(offset).isLowSurrogate())
        code = QChar::surrogateToUcs4(code, text.at(offset++).unicode());
    return characterKind(code);
}

bool isEastAsian(CharacterKind kind)
{
    return kind == CharacterKind::EastAsian || kind == CharacterKind::EastAsianPunctuation;
}

struct MixedSpacing
{
    explicit MixedSpacing(const QTextBlockFormat &format)
        : letters(format.property(DocumentBlock::AutoSpaceLetters).isNull()
                  || format.boolProperty(DocumentBlock::AutoSpaceLetters)),
          numbers(format.property(DocumentBlock::AutoSpaceNumbers).isNull()
                  || format.boolProperty(DocumentBlock::AutoSpaceNumbers)) {}

    bool between(CharacterKind left, CharacterKind right) const
    {
        if (left == CharacterKind::EastAsian)
            std::swap(left, right);
        return right == CharacterKind::EastAsian
            && ((letters && left == CharacterKind::Letter) || (numbers && left == CharacterKind::Number));
    }

    bool letters;
    bool numbers;
};

QTextCharFormat eastAsianFormat(QTextCharFormat format)
{
    const auto family = format.stringProperty(DocumentBlock::EastAsianFont);
    if (!family.isEmpty()) {
        auto families = format.fontFamilies().toStringList();
        families.removeAll(family);
        families.prepend(family);
        format.setFontFamilies(families);
    }
    return format;
}

bool isSameParagraphStyle(const QTextBlock &left, const QTextBlock &right)
{
    return left.isValid() && right.isValid() && !DocumentBlock::endsSection(left)
        && !DocumentBlock::isProtected(left) && !DocumentBlock::isProtected(right)
        && !right.blockFormat().pageBreakPolicy().testFlag(QTextFormat::PageBreak_AlwaysBefore)
        && left.blockFormat().stringProperty(DocumentBlock::ParagraphStyle)
            == right.blockFormat().stringProperty(DocumentBlock::ParagraphStyle);
}

}

bool DocumentLayout::needsSectionProjection(const QTextBlock &block)
{
    const bool protectedBlock = DocumentBlock::isProtected(block);
    const auto format = block.blockFormat();
    if (!protectedBlock && (format.boolProperty(DocumentBlock::ContextualSpacing)
                           || format.intProperty(DocumentBlock::FirstLineChars) != 0))
        return true;
    const MixedSpacing spacing(format);
    auto previous = CharacterKind::Other;
    for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
        const auto fragment = piece.fragment();
        const auto font = fragment.charFormat();
        if (PictureObject::fromFormat(font) || font.isAnchor() || font.hasProperty(RevisionMark::Property)
            || font.hasProperty(DocumentBlock::CommentIds) || font.property(DocumentBlock::Highlight).value<QColor>().isValid()
            || font.intProperty(InlineTypography::Kind) != 0)
            return true;
        if (protectedBlock)
            continue;
        const auto text = fragment.text();
        const auto families = font.fontFamilies().toStringList();
        const auto eastAsianFont = font.stringProperty(DocumentBlock::EastAsianFont);
        const bool separateFonts = !eastAsianFont.isEmpty() && families.value(0) != eastAsianFont;
        for (int offset = 0; offset < text.size();) {
            const auto kind = characterKind(text, offset);
            if (kind == CharacterKind::Mark)
                continue;
            if ((separateFonts && isEastAsian(kind)) || spacing.between(previous, kind))
                return true;
            previous = kind;
        }
    }
    return false;
}

QTextBlockFormat DocumentLayout::displayBlockFormat(const QTextBlock &block) const
{
    auto format = block.blockFormat();
    if (format.boolProperty(DocumentBlock::ContextualSpacing)) {
        if (isSameParagraphStyle(block.previous(), block))
            format.setTopMargin(0);
        if (isSameParagraphStyle(block, block.next()))
            format.setBottomMargin(0);
    }
    if (const auto *level = m_numbering.level({format.intProperty(DocumentBlock::NumberingId),
                                                format.intProperty(DocumentBlock::NumberingLevel)})) {
        if (!format.hasProperty(QTextFormat::BlockLeftMargin))
            format.setLeftMargin(level->paragraphFormat.leftMargin());
        if (!format.hasProperty(QTextFormat::TextIndent))
            format.setTextIndent(level->paragraphFormat.textIndent());
    }
    const int characters = format.intProperty(DocumentBlock::FirstLineChars);
    if (characters != 0) {
        const auto font = block.charFormat().font().resolve(m_body.defaultFont());
        const qreal em = font.pixelSize() > 0 ? font.pixelSize() : font.pointSizeF() * m_device.logicalDpiY() / 72;
        format.setTextIndent(em * characters / 100);
    }
    return format;
}

void DocumentLayout::appendProjectedText(QTextCursor &cursor, const QTextBlock &block, const QTextBlockFormat &blockFormat,
                                         PositionMapping &mapping, QSizeF bodySize, qreal cellWidth) const
{
    const int startPosition = cursor.position();
    const QFont defaultFont = m_body.defaultFont();
    const bool protectedBlock = DocumentBlock::isProtected(block);
    const MixedSpacing spacing(blockFormat);
    auto previous = CharacterKind::Other;
    QTextCharFormat previousEastAsianFormat;
    mapping.canPaintLines = block.isVisible() && !protectedBlock && !block.textList()
        && blockFormat.background().style() == Qt::NoBrush;
    const auto label = m_listLabels.value(block.blockNumber());
    if (!label.isEmpty()) {
        auto labelFormat = block.charFormat();
        if (const auto *level = m_numbering.level({blockFormat.intProperty(DocumentBlock::NumberingId),
                                                   blockFormat.intProperty(DocumentBlock::NumberingLevel)}))
            labelFormat.merge(level->runFormat);
        mapping.canPaintLines = false;
        for (int i = 0; i < label.size(); ++i)
            mapping.insertions.append({0, i});
        cursor.insertText(label, labelFormat);
    } else if (block.length() == 1 && !blockFormat.boolProperty(DocumentBlock::TableSeparator)) {
        const auto preceding = block.previous();
        const auto *table = preceding.isValid() ? QTextCursor(preceding).currentTable() : nullptr;
        if (table && table->lastPosition() + 1 == block.position()) {
            // Qt places a truly empty block on the table border. Reserve a
            // line in the projection without adding text to the document.
            mapping.insertions.append({0, 0});
            cursor.insertText(QString(QChar(0x2060)), block.charFormat());
        }
    }
    mapping.words = WordStream(block.length() - 1);
    for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
        const auto fragment = piece.fragment();
        auto format = fragment.charFormat();
        displayRevision(format);
        if (format.isAnchor()) {
            if (format.foreground().style() == Qt::NoBrush)
                format.setForeground(QColor(5, 99, 193));
            if (!format.hasProperty(QTextFormat::TextUnderlineStyle))
                format.setFontUnderline(true);
        }
        const auto highlight = format.property(DocumentBlock::Highlight).value<QColor>();
        if (highlight.isValid())
            format.setBackground(highlight);
        else if (m_showComments && format.hasProperty(DocumentBlock::CommentIds) && format.background().style() == Qt::NoBrush)
            format.setBackground(QColor(255, 240, 187));
        mapping.canPaintLines &= format.objectType() == QTextFormat::NoObject && format.background().style() == Qt::NoBrush
            && format.intProperty(InlineTypography::Kind) == 0;
        mapping.words.append(fragment.text(), format, fragment.position() - block.position());
    }
    for (const auto &span : mapping.words.spans()) {
        const auto &text = span.text;
        const auto &source = span.format;
        if (const auto picture = PictureObject::fromFormat(source)) {
            mapping.hasFloatingPictures |= picture->anchor.has_value() && !picture->hidden;
            const auto indent = qMax(0.0, blockFormat.textIndent());
            const auto usable = cellWidth > 0 ? cellWidth
                : bodySize.width() - blockFormat.leftMargin() - blockFormat.rightMargin() - indent;
            const auto availableHeight = bodySize.height() - blockFormat.topMargin() - blockFormat.bottomMargin();
            const QSizeF limit(qMax(1.0, usable), qMax(1.0, availableHeight));
            for (const auto character : text) {
                if (character == QChar::ObjectReplacementCharacter)
                    PictureObject::insert(cursor, picture, source, limit);
            }
            previous = CharacterKind::Other;
            continue;
        }
        if (source.intProperty(InlineTypography::Kind) != 0 && !text.contains(QChar::LineSeparator)
            && !text.contains(u'\t')) {
            InlineTypography::insertProjected(cursor, text, source, cellWidth > 0 ? cellWidth
                : bodySize.width() - blockFormat.leftMargin() - blockFormat.rightMargin());
            previous = CharacterKind::Other;
            continue;
        }
        if (protectedBlock) {
            cursor.insertText(text, source);
            continue;
        }
        const auto format = TableLayout::fitCellGlyphs(source, text, cellWidth, defaultFont, m_device);
        auto east = eastAsianFormat(source);
        east = east == source ? format : TableLayout::fitCellGlyphs(east, text, cellWidth, defaultFont, m_device);
        const bool separateFonts = east != format;
        int start = 0;
        bool eastAsianRun = false;
        for (int node = span.firstWord; node >= 0 && node < span.afterLastWord; node = mapping.words.word(node).next) {
            const auto &word = mapping.words.word(node);
            const int index = word.offset;
            const auto kind = characterKind(word.character);
            if (kind == CharacterKind::Mark) {
                if (index == 0 && isEastAsian(previous))
                    eastAsianRun = separateFonts;
                continue;
            }
            const bool eastAsian = isEastAsian(kind);
            const bool useEastAsianFont = separateFonts && eastAsian;
            const bool gap = spacing.between(previous, kind);
            if (gap || useEastAsianFont != eastAsianRun) {
                if (index > start)
                    cursor.insertText(text.mid(start, index - start), eastAsianRun ? east : format);
                if (gap) {
                    // Keep the typographic space in the layout so edits and DOCX use the original offsets.
                    mapping.insertions.append({span.sourceOffset + index,
                                           cursor.position() - startPosition});
                    cursor.insertText(QString(QChar(0x2005)), eastAsian ? east : previousEastAsianFormat);
                }
                start = index;
                eastAsianRun = useEastAsianFont;
            }
            if (eastAsian)
                previousEastAsianFormat = east;
            previous = kind;
        }
        if (start < text.size())
            cursor.insertText(text.mid(start), eastAsianRun ? east : format);
    }
}
