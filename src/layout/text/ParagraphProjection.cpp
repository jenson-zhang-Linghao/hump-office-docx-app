#include "layout/DocumentLayout.h"
#include "model/inline/InlineTypography.h"
#include "model/document/Document.h"
#include "model/review/Revision.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "layout/table/TableLayout.h"
#include "model/reference/References.h"
#include "layout/text/WordFont.h"

#include <QFontDatabase>
#include <QPaintDevice>
#include <QStringList>
#include <utility>

namespace {
constexpr qreal EastAsianLeading = 83.0 / 64.0;

enum class CharacterKind { Other, EastAsian, EastAsianPunctuation, Letter, Number, Mark };

CharacterKind characterKind(char32_t code, bool eastAsianHint = false)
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
        || (code >= 0x3000 && code <= 0x303f) || (code >= 0xff01 && code <= 0xff60)
        || (eastAsianHint && code >= 0x2000 && code <= 0x206f)) {
        return QChar::isPunct(code) || QChar::isSpace(code) ? CharacterKind::EastAsianPunctuation
                                                           : CharacterKind::EastAsian;
    }
    return script == QChar::Script_Latin ? CharacterKind::Letter : CharacterKind::Other;
}

CharacterKind characterKind(QStringView text, int &offset, bool eastAsianHint = false)
{
    char32_t code = text.at(offset++).unicode();
    if (QChar::isHighSurrogate(code) && offset < text.size() && text.at(offset).isLowSurrogate())
        code = QChar::surrogateToUcs4(code, text.at(offset++).unicode());
    return characterKind(code, eastAsianHint);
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

bool isSameParagraphStyle(const QTextBlock &left, const QTextBlock &right)
{
    return left.isValid() && right.isValid() && !DocumentBlock::endsSection(left)
        && !DocumentBlock::isProtected(left) && !DocumentBlock::isProtected(right)
        && !right.blockFormat().pageBreakPolicy().testFlag(QTextFormat::PageBreak_AlwaysBefore)
        && left.blockFormat().stringProperty(DocumentBlock::ParagraphStyle)
            == right.blockFormat().stringProperty(DocumentBlock::ParagraphStyle);
}

bool needsParagraphSpacing(const QTextBlockFormat &format)
{
    return format.intProperty(DocumentBlock::BeforeSpacingLines) || format.intProperty(DocumentBlock::AfterSpacingLines)
        || (format.boolProperty(DocumentBlock::FixedAutoSpacing)
            && (format.boolProperty(DocumentBlock::BeforeAutoSpacing) || format.boolProperty(DocumentBlock::AfterAutoSpacing)));
}

bool usesAutomaticLineHeight(const QTextBlockFormat &format)
{
    return format.lineHeightType() == QTextBlockFormat::SingleHeight
        || format.lineHeightType() == QTextBlockFormat::ProportionalHeight;
}

}

qreal DocumentLayout::defaultWordLineHeight(const QTextBlock &block) const
{
    if (!m_body.rootFrame()->frameFormat().boolProperty(DocumentAdapter::DefaultWordFontMetrics)
        || block.blockFormat().boolProperty(DocumentBlock::TableSeparator))
        return 0;

    const auto points = [this](const QTextCharFormat &format) -> qreal {
        if (format.objectType() != QTextFormat::NoObject || !format.fontFamilies().toStringList().isEmpty()
            || format.hasProperty(QTextFormat::FontPixelSize) || format.intProperty(InlineTypography::Kind) != 0
            || format.verticalAlignment() != QTextCharFormat::AlignNormal)
            return 0;
        return format.fontPointSize() > 0 ? format.fontPointSize() : m_body.defaultFont().pointSizeF();
    };
    qreal size = block.length() == 1 ? points(block.charFormat()) : 0;
    for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
        const auto format = piece.fragment().charFormat();
        if (const auto picture = PictureObject::fromFormat(format); picture && (picture->anchor || picture->hidden))
            continue;
        const auto runSize = points(format);
        if (runSize <= 0 || (size > 0 && size != runSize))
            return 0;
        size = runSize;
    }
    // Chinese Word uses DengXian for both Latin and East Asian text when
    // the document has no font defaults. Reserve its advance even when
    // Qt draws with a substitute, without changing the stored line rule.
    constexpr qreal dengXianEmHeight = (1659.0 + 475.0) / 2048.0;
    return size * (96.0 / 72.0) * dengXianEmHeight * EastAsianLeading;
}

bool DocumentLayout::isEastAsianFont(const QString &family) const
{
    if (family.isEmpty())
        return false;
    const auto cached = m_eastAsianFonts.constFind(family);
    if (cached != m_eastAsianFonts.cend())
        return *cached;
    const auto systems = QFontDatabase::writingSystems(family);
    const bool eastAsian = systems.contains(QFontDatabase::SimplifiedChinese)
        || systems.contains(QFontDatabase::TraditionalChinese)
        || systems.contains(QFontDatabase::Japanese)
        || systems.contains(QFontDatabase::Korean);
    m_eastAsianFonts.insert(family, eastAsian);
    return eastAsian;
}

bool DocumentLayout::usesEastAsianLineHeight(const QTextBlock &block) const
{
    bool hasText = false;
    for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
        const auto fragment = piece.fragment();
        const auto format = fragment.charFormat();
        if (const auto picture = PictureObject::fromFormat(format)) {
            if (!picture->anchor && !picture->hidden)
                return false;
            continue;
        }
        if (format.objectType() != QTextFormat::NoObject || format.intProperty(InlineTypography::Kind) != 0)
            return false;
        const auto family = format.fontFamilies().toStringList().value(0, m_body.defaultFont().family());
        const auto text = fragment.text();
        bool hasEastAsianGlyph = isEastAsianFont(family);
        if (!hasEastAsianGlyph) {
            // Qt can use an East Asian fallback face when the requested
            // family lacks these glyphs or is unavailable on this system.
            for (int offset = 0; offset < text.size() && !hasEastAsianGlyph;)
                hasEastAsianGlyph = isEastAsian(characterKind(text, offset));
        }
        if (!hasEastAsianGlyph && !text.trimmed().isEmpty())
            return false;
        hasText |= hasEastAsianGlyph;
    }
    return hasText || (block.length() == 1
        && isEastAsianFont(block.charFormat().fontFamilies().toStringList().value(0, m_body.defaultFont().family())));
}

bool DocumentLayout::needsSectionProjection(const QTextBlock &block) const
{
    const bool protectedBlock = DocumentBlock::isProtected(block);
    const auto format = block.blockFormat();
    if (needsParagraphSpacing(format))
        return true;
    if (!protectedBlock && (format.boolProperty(DocumentBlock::ContextualSpacing)
                           || format.intProperty(DocumentBlock::FirstLineChars) != 0
                           || format.boolProperty(Reference::TabLeader)
                           || (usesAutomaticLineHeight(format)
                               && (defaultWordLineHeight(block) > 0 || usesEastAsianLineHeight(block)))))
        return true;
    const MixedSpacing spacing(format);
    const auto wordSpacing = WordFont::spacingControl(m_body);
    auto previous = CharacterKind::Other;
    for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
        const auto fragment = piece.fragment();
        const auto font = fragment.charFormat();
        if (font.hasProperty(QTextFormat::FontStretch) || PictureObject::fromFormat(font)
            || font.isAnchor() || font.hasProperty(RevisionMark::Property)
            || font.hasProperty(DocumentBlock::CommentIds) || font.property(DocumentBlock::Highlight).value<QColor>().isValid()
            || font.intProperty(InlineTypography::Kind) != 0)
            return true;
        if (protectedBlock)
            continue;
        const auto text = fragment.text();
        const auto families = font.fontFamilies().toStringList();
        if (WordFont::isSong(families.value(0)))
            return true;
        const auto eastAsianFont = font.stringProperty(DocumentBlock::EastAsianFont);
        const bool separateFonts = !eastAsianFont.isEmpty() && families.value(0) != eastAsianFont;
        const bool adjustFallback = !wordSpacing.legacyMetrics && WordFont::needsEastAsianFallbackMetrics(font);
        const bool eastAsianHint = font.stringProperty(DocumentBlock::FontHint) == u"eastAsia";
        for (int offset = 0; offset < text.size();) {
            const auto kind = characterKind(text, offset, eastAsianHint);
            if (kind == CharacterKind::Mark)
                continue;
            if (((separateFonts || adjustFallback) && isEastAsian(kind)) || spacing.between(previous, kind))
                return true;
            previous = kind;
        }
    }
    return false;
}

QTextBlockFormat DocumentLayout::displayBlockFormat(const QTextBlock &block, qreal bodyWidth) const
{
    auto format = block.blockFormat();
    if (block.length() == 2 && format.lineHeightType() == QTextBlockFormat::ProportionalHeight) {
        const auto run = block.begin().fragment().charFormat();
        if (run.boolProperty(DocumentBlock::EmbeddedObjectPreview)) {
            if (const auto picture = PictureObject::fromFormat(run); picture && !picture->anchor) {
                // Text leading should not multiply the height of a standalone embedded preview.
                format.setLineHeight(100, QTextBlockFormat::ProportionalHeight);
            }
        }
    }
    if (!DocumentBlock::isProtected(block) && usesAutomaticLineHeight(format)) {
        auto height = defaultWordLineHeight(block);
        if (height <= 0) {
            for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
                const auto fragment = piece.fragment();
                const auto run = fragment.charFormat();
                const auto text = fragment.text();
                if (QStringView(text).trimmed().isEmpty())
                    continue;
                const auto songHeight = WordFont::songLineHeight(run, text, m_body.defaultFont(), m_device.logicalDpiY());
                if (run.objectType() != QTextFormat::NoObject || run.intProperty(InlineTypography::Kind) != 0
                    || songHeight <= 0 || (height > 0 && height != songHeight)) {
                    height = 0;
                    break;
                }
                height = songHeight;
            }
        }
        if (height > 0) {
            format.setLineHeight(format.lineHeight(height), QTextBlockFormat::FixedHeight);
        } else if (usesEastAsianLineHeight(block)) {
            // Keep Word's extra East Asian leading in the layout.
            const auto height = format.lineHeight(100);
            format.setLineHeight(height * EastAsianLeading, QTextBlockFormat::ProportionalHeight);
        }
    }
    if (needsParagraphSpacing(format)) {
        const auto first = std::upper_bound(m_sectionStarts.cbegin(), m_sectionStarts.cend(), block.position(),
            [](int position, const QTextBlock &start) { return position < start.position(); });
        const auto index = qMax(qsizetype(0), first - m_sectionStarts.cbegin() - 1);
        WordFont::applyParagraphSpacing(format, block.charFormat(), m_body.defaultFont(), &m_device,
                                       index < m_sections.size() ? m_sections.at(index).lineGridPitch : 0);
    }
    if (block.length() == 1) {
        const QTextCursor cursor(block);
        if (const auto *table = cursor.currentTable()) {
            const auto cell = table->cellAt(cursor);
            if (cell.format().boolProperty(TableHideEndMark) && cell.lastCursorPosition().block() == block) {
                format.setLineHeight(0, QTextBlockFormat::FixedHeight);
                format.setTopMargin(0);
                format.setBottomMargin(0);
            }
        }
    }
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
        const qreal em = WordFont::emSize(block.charFormat(), m_body.defaultFont(), m_device.logicalDpiY());
        format.setTextIndent(em * characters / 100);
    }
    if (bodyWidth > 0 && format.boolProperty(Reference::ContentsEntry)) {
        const qreal right = bodyWidth - qMax(0.0, format.rightMargin()) - 1;
        const qreal origin = format.leftMargin() + format.textIndent();
        auto tabs = format.tabPositions();
        for (auto &tab : tabs) {
            // DOCX measures from the text area, Qt from the start of the line.
            tab.position = qMax(1.0, qMin(tab.position, right) - origin);
        }
        format.setTabPositions(tabs);
        if (format.alignment() == Qt::AlignJustify)
            format.setAlignment(Qt::AlignLeft);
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
    const auto compression = WordFont::spacingControl(m_body);
    auto previous = CharacterKind::Other;
    QTextCharFormat previousEastAsianFormat;
    mapping.canPaintLines = block.isVisible() && !protectedBlock && !block.textList()
        && blockFormat.background().style() == Qt::NoBrush;
    const auto label = blockFormat.intProperty(DocumentBlock::NumberingId)
        ? m_listLabels.value(block.blockNumber()) : QString();
    if (!label.isEmpty()) {
        mapping.canPaintLines = false;
        for (int i = 0; i < label.size(); ++i)
            mapping.insertions.append({0, i});
        cursor.insertText(label, listLabelFormat(block));
    } else if (block.length() == 1 && !blockFormat.boolProperty(DocumentBlock::TableSeparator)) {
        const auto preceding = block.previous();
        const auto *table = preceding.isValid() ? QTextCursor(preceding).currentTable() : nullptr;
        const auto following = block.next();
        const auto tableIndex = following.isValid() ? following.blockFormat().property(DocumentBlock::TableIndex) : QVariant();
        const auto *nextTable = following.isValid() ? QTextCursor(following).currentTable() : nullptr;
        const bool beforeInlineTable = nextTable && nextTable != table
            && nextTable->firstPosition() == following.position() && !nextTable->format().hasProperty(TableFloatingPlacement);
        const bool beforeInlinePreview = tableIndex.isValid() && tableIndex.toInt() >= 0
            && tableIndex.toInt() < m_tables.size() && !m_tables.at(tableIndex.toInt()).placement;
        if (beforeInlineTable || beforeInlinePreview || (table && table->lastPosition() + 1 == block.position())) {
            // Qt can collapse a truly empty block next to a table into its
            // border. Keep that line in the projection.
            mapping.insertions.append({0, 0});
            cursor.insertText(QString(QChar(0x2060)), block.charFormat());
        }
    }
    mapping.words = WordStream(block.length() - 1);
    for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
        const auto fragment = piece.fragment();
        auto format = fragment.charFormat();
        displayRevision(format);
        if (format.isAnchor() && !blockFormat.boolProperty(Reference::ContentsEntry)) {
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
        const auto display = WordFont::displayFormat(source);
        const auto format = TableLayout::fitCellGlyphs(display, text, cellWidth, defaultFont, m_device);
        auto east = WordFont::displayFormat(source, true);
        east = east == display ? format : TableLayout::fitCellGlyphs(east, text, cellWidth, defaultFont, m_device);
        const bool separateFonts = east != format;
        const bool eastAsianHint = source.stringProperty(DocumentBlock::FontHint) == u"eastAsia";
        int start = 0;
        bool eastAsianRun = false;
        for (int node = span.firstWord; node >= 0 && node < span.afterLastWord; node = mapping.words.word(node).next) {
            const auto &word = mapping.words.word(node);
            const int index = word.offset;
            const auto kind = characterKind(word.character, eastAsianHint);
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
                    WordFont::insertText(cursor, text.mid(start, index - start), eastAsianRun ? east : format,
                                         compression, &m_device);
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
            WordFont::insertText(cursor, text.mid(start), eastAsianRun ? east : format, compression, &m_device);
    }
    if (cellWidth > 1 && mapping.canPaintLines && cursor.block().position() == startPosition
        && blockFormat.alignment().testFlag(Qt::AlignJustify) && !blockFormat.textIndent()
        && !compression.legacyMetrics && compression.mode != CharacterSpacingControl::None) {
        // Leave room for Qt rounding the fractional table columns.
        WordFont::fitJustifiedPunctuation(cursor, cellWidth - 0.5, m_device);
    }
}
