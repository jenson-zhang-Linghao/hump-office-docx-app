#include "editor/PagedEditor.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxFile.h"
#include "model/style/GalleryStyles.h"

#include <QTextFragment>
#include <algorithm>

namespace {

QList<QTextCursor> textFragments(const QTextCursor &range)
{
    QList<QTextCursor> results;
    const auto block = range.block();
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        if (fragment.charFormat().objectType() != QTextFormat::NoObject)
            continue;
        const int start = qMax(range.selectionStart(), fragment.position());
        const int end = qMin(range.selectionEnd(), fragment.position() + fragment.length());
        if (start < end) {
            QTextCursor edit(block);
            edit.setPosition(start);
            edit.setPosition(end, QTextCursor::KeepAnchor);
            results.append(edit);
        }
    }
    return results;
}

QTextBlockFormat paragraphAppearance(QTextBlockFormat format)
{
    for (int key : {DocumentAdapter::SourceBlock, DocumentBlock::SectionEnd, DocumentBlock::Protected,
                   DocumentBlock::TableIndex, DocumentBlock::TableSeparator, int(QTextFormat::PageBreakPolicy),
                   int(QTextFormat::ObjectIndex)})
        format.clearProperty(key);
    return format;
}

void replaceParagraphAppearance(QTextCursor &cursor, QTextBlockFormat format)
{
    const auto old = cursor.blockFormat();
    for (int key : {DocumentAdapter::SourceBlock, DocumentBlock::SectionEnd, DocumentBlock::Protected,
                   DocumentBlock::TableIndex, DocumentBlock::TableSeparator, int(QTextFormat::PageBreakPolicy),
                   int(QTextFormat::ObjectIndex)}) {
        if (old.hasProperty(key))
            format.setProperty(key, old.property(key));
    }
    cursor.setBlockFormat(format);
}

bool cased(QChar ch)
{
    return ch.toLower() != ch.toUpper();
}

bool wordCharacter(QChar ch)
{
    return ch.isLetterOrNumber() || ch.isMark();
}

QString convertCase(const QString &text, TextCase mode)
{
    QString result = text;
    bool newSentence = true;
    const auto neighbor = [&](qsizetype index) { return index >= 0 && index < text.size() ? text.at(index) : QChar{}; };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        switch (mode) {
        case TextCase::Upper: result[i] = ch.toUpper(); break;
        case TextCase::Lower: result[i] = ch.toLower(); break;
        case TextCase::Toggle: result[i] = ch.isUpper() ? ch.toLower() : ch.toUpper(); break;
        case TextCase::HalfWidth:
            if (ch == QChar(0x3000))
                result[i] = u' ';
            else if (ch >= QChar(0xff01) && ch <= QChar(0xff5e))
                result[i] = QChar(ch.unicode() - 0xfee0);
            break;
        case TextCase::FullWidth:
            if (ch == u' ')
                result[i] = QChar(0x3000);
            else if (ch >= u'!' && ch <= u'~')
                result[i] = QChar(ch.unicode() + 0xfee0);
            break;
        case TextCase::Title: {
            const auto prev = neighbor(i - 1);
            const bool continues = wordCharacter(prev)
                || ((prev == u'\'' || prev == QChar(0x2019)) && wordCharacter(neighbor(i - 2)));
            result[i] = continues ? ch.toLower() : ch.toUpper();
            break;
        }
        case TextCase::Sentence:
            if (cased(ch)) {
                result[i] = newSentence ? ch.toUpper() : ch.toLower();
                newSentence = false;
            } else if (QStringView(u"!？?！。").contains(ch) || ch == QChar::LineSeparator
                || (ch == u'.' && !(neighbor(i - 1).isDigit() && neighbor(i + 1).isDigit()))) {
                newSentence = true;
            }
            break;
        }
    }
    return result;
}

}

QList<QTextCursor> PagedEditor::formattingTargets() const
{
    if (m_shapeTextEdit)
        return m_shapeTextEdit->paragraphRanges();
    if (hasSelection())
        return m_selection.textRanges();
    return canEdit() ? QList<QTextCursor>{m_cursor} : QList<QTextCursor>{};
}

void PagedEditor::changeCase(TextCase mode)
{
    finishComposition();
    auto ranges = formattingTargets();
    if (ranges.isEmpty())
        return;
    if (!hasTextSelection())
        ranges.first().select(QTextCursor::WordUnderCursor);
    textEditor().cursor().beginEditBlock();
    for (const auto &range : ranges) {
        const auto block = range.block();
        const auto converted = convertCase(block.text(), mode);
        auto fragments = textFragments(range);
        for (auto &edit : fragments) {
            const QString text = converted.mid(edit.selectionStart() - block.position(),
                                               edit.selectionEnd() - edit.selectionStart());
            if (text == edit.selectedText())
                continue;
            QTextCursor style(edit);
            style.setPosition(edit.selectionStart() + 1);
            edit.insertText(text, style.charFormat());
        }
    }
    textEditor().cursor().endEditBlock();
    textFormattingChanged();
}

void PagedEditor::applyFormatting(const FormatSample &sample, bool wordAtCaret, bool entireParagraph)
{
    auto ranges = formattingTargets();
    if (ranges.isEmpty())
        return;
    textEditor().cursor().beginEditBlock();
    for (auto &range : ranges) {
        if (sample.paragraph) {
            QTextCursor paragraph(range.block());
            replaceParagraphAppearance(paragraph, *sample.paragraph);
            // The end-of-paragraph format determines empty lines and newly inserted text.
            if (!range.hasSelection() && paragraph.block().text().isEmpty())
                paragraph.setBlockCharFormat(sample.text);
        }
        if (entireParagraph) {
            range = QTextCursor(range.block());
            range.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        } else if (wordAtCaret && !hasTextSelection())
            range.select(QTextCursor::WordUnderCursor);
        for (auto &edit : textFragments(range)) {
            auto format = Reference::textFormat(sample.text);
            auto previous = edit;
            previous.setPosition(edit.selectionStart() + 1);
            const auto original = previous.charFormat();
            for (const int property : {RevisionMark::Property, DocumentBlock::CommentIds, DocumentBlock::BookmarkBoundary,
                                       Reference::Instruction,
                                       Reference::FieldIdentity, Reference::NoteId, Reference::NoteType}) {
                format.clearProperty(property);
                if (original.hasProperty(property))
                    format.setProperty(property, original.property(property));
            }
            if (original.hasProperty(Reference::Instruction) && original.isAnchor()) {
                format.setAnchor(true);
                format.setAnchorHref(original.anchorHref());
            }
            if (original.hasProperty(Reference::NoteId))
                format.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
            edit.setCharFormat(format);
        }
    }
    if (!hasTextSelection())
        textEditor().cursor().setCharFormat(sample.text);
    textEditor().cursor().endEditBlock();
    textFormattingChanged();
}

void PagedEditor::clearFormatting()
{
    finishComposition();
    auto sample = FormatSample{QTextCharFormat{}, QTextBlockFormat{}};
    if (m_file) {
        const auto &styles = m_file->model().styles;
        sample.text = styles.runDefaults;
        sample.paragraph = styles.paragraphDefaults;
        if (!styles.defaultParagraph.isEmpty())
            sample.paragraph->setProperty(DocumentBlock::ParagraphStyle, styles.defaultParagraph);
    }
    sample.paragraph->setProperty(DocumentBlock::NumberingId, 0);
    applyFormatting(sample, false);
}

void PagedEditor::applyGalleryStyle(const GalleryStyle &preset)
{
    finishComposition();
    if (!m_file || !canFormat())
        return;
    const auto style = m_file->galleryStyle(preset);
    if (preset.character) {
        formatText(style.textFormat);
        return;
    }
    applyFormatting({style.textFormat, style.format}, false, true);
}

void PagedEditor::setTextBackground(QColor color, bool highlight)
{
    QTextCharFormat format;
    if (highlight)
        format.setProperty(DocumentBlock::Highlight, color);
    else
        format.setBackground(color.isValid() ? QBrush(color) : QBrush{});
    formatText(format);
}

void PagedEditor::setParagraphBackground(QColor color)
{
    QTextBlockFormat format;
    format.setBackground(color.isValid() ? QBrush(color) : QBrush{});
    formatParagraph(format);
}

void PagedEditor::copyFormatting()
{
    finishComposition();
    const auto ranges = formattingTargets();
    if (ranges.isEmpty())
        return;
    auto probe = ranges.first();
    if (probe.hasSelection()) {
        const auto fragments = textFragments(probe);
        if (fragments.isEmpty())
            return;
        probe = fragments.first();
        probe.setPosition(probe.selectionStart() + 1);
    }
    auto format = PictureObject::textFormat(probe.charFormat());
    format.clearProperty(DocumentAdapter::SourceRun);
    format.clearProperty(RevisionMark::Property);
    format.clearProperty(DocumentBlock::CommentIds);
    format.clearProperty(DocumentBlock::BookmarkBoundary);
    format.clearProperty(QTextFormat::ObjectIndex);
    const auto &first = ranges.first();
    const bool wholeParagraph = !hasTextSelection() || ranges.size() > 1
        || (first.selectionStart() == first.block().position()
            && first.selectionEnd() >= first.block().position() + first.block().length() - 1);
    m_formatSample = FormatSample{format, wholeParagraph
        ? std::optional{paragraphAppearance(probe.blockFormat())} : std::nullopt};
    emit editorStateChanged();
}

void PagedEditor::pasteFormatting()
{
    finishComposition();
    if (m_formatSample)
        applyFormatting(*m_formatSample, true);
}

void PagedEditor::toggleFormatPainter(bool continuous)
{
    if (isEditingTextBox())
        return;
    if (m_formatPainterActive && !continuous) {
        stopFormatPainter();
        return;
    }
    if (!m_formatPainterActive) {
        m_formatSample.reset();
        copyFormatting();
    }
    if (!m_formatSample)
        return;
    m_formatPainterActive = true;
    m_continuousPainter = continuous;
    viewport()->setCursor(Qt::CrossCursor);
    emit editorStateChanged();
}

void PagedEditor::stopFormatPainter()
{
    m_formatPainterActive = false;
    m_continuousPainter = false;
    viewport()->setCursor(Qt::IBeamCursor);
    emit editorStateChanged();
}

void PagedEditor::setShowEditingMarks(bool show)
{
    m_layout.setShowEditingMarks(show);
    updateScrollBars();
}

void PagedEditor::applyList(QString format, QString label, bool multilevel, int start)
{
    using namespace Qt::StringLiterals;
    QHash<int, NumberingLevel> levels;
    if (!format.isEmpty()) {
        constexpr QStringView bullets[] = {u"●", u"○", u"■"};
        for (int i = 0; i < 9; ++i) {
            NumberingLevel level;
            level.format = format;
            level.start = start;
            if (format == u"bullet") {
                level.label = i == 0 ? label : bullets[i % 3].toString();
            } else if (multilevel) {
                for (int j = 0; j <= i; ++j)
                    level.label += u"%"_s + QString::number(j + 1) + u'.';
            } else {
                level.label = label.isEmpty() ? u"%1."_s : label;
                level.label.replace(u"%1"_s, u"%"_s + QString::number(i + 1));
            }
            levels.insert(i, level);
        }
    }
    applyListLevels(std::move(levels));
}

void PagedEditor::applyListLevels(QHash<int, NumberingLevel> levels, const QString &name)
{
    finishComposition();
    if (!m_file || !canFormat() || isEditingTextBox())
        return;
    int id = 0;
    if (!levels.isEmpty()) {
        for (auto it = levels.begin(); it != levels.end(); ++it) {
            if (!it->paragraphFormat.hasProperty(QTextFormat::BlockLeftMargin))
                it->paragraphFormat.setLeftMargin(24 * (it.key() + 1));
            if (!it->paragraphFormat.hasProperty(QTextFormat::TextIndent))
                it->paragraphFormat.setTextIndent(-18);
        }
        id = m_file->defineNumbering(std::move(levels), name);
        m_layout.setNumbering(m_file->model().numbering);
    }
    assignList(id);
}

void PagedEditor::assignList(int id, int depth)
{
    finishComposition();
    if (isEditingTextBox())
        return;
    const auto ranges = formattingTargets();
    const auto levels = numbering().lists.value(id);
    if (id > 0 && levels.isEmpty())
        return;
    const bool linked = std::ranges::any_of(levels, [](const NumberingLevel &level) { return level.heading != 0; });
    m_cursor.beginEditBlock();
    for (const auto &range : ranges) {
        QTextCursor paragraph(range.block());
        const int heading = paragraph.blockFormat().headingLevel();
        int level = depth;
        if (linked && heading > 0) {
            for (auto it = levels.cbegin(); it != levels.cend(); ++it) {
                if (it->heading == heading) {
                    level = it.key();
                    break;
                }
            }
        }
        QTextBlockFormat change;
        change.setProperty(DocumentBlock::NumberingId, id);
        change.setProperty(DocumentBlock::NumberingLevel, levels.contains(level) ? level : 0);
        paragraph.mergeBlockFormat(change);
    }
    m_cursor.endEditBlock();
    cursorChanged();
}

const Numbering &PagedEditor::numbering() const
{
    static const Numbering empty;
    return m_file ? m_file->model().numbering : empty;
}

QHash<int, NumberingLevel> PagedEditor::activeList() const
{
    return numbering().lists.value(m_cursor.blockFormat().intProperty(DocumentBlock::NumberingId));
}

bool PagedEditor::isList(bool bullets) const
{
    const auto ranges = formattingTargets();
    return !ranges.isEmpty() && std::ranges::all_of(ranges, [&](const QTextCursor &range) {
        const auto format = range.blockFormat();
        const auto *level = numbering().level({format.intProperty(DocumentBlock::NumberingId),
                                                format.intProperty(DocumentBlock::NumberingLevel)});
        return level && ((level->format == u"bullet") == bullets);
    });
}

void PagedEditor::setListDepth(int depth)
{
    finishComposition();
    if (isEditingTextBox())
        return;
    m_cursor.beginEditBlock();
    for (const auto &range : formattingTargets()) {
        QTextCursor paragraph(range.block());
        auto format = paragraph.blockFormat();
        if (numbering().level({format.intProperty(DocumentBlock::NumberingId), depth})) {
            format.setProperty(DocumentBlock::NumberingLevel, depth);
            paragraph.setBlockFormat(format);
        }
    }
    m_cursor.endEditBlock();
    cursorChanged();
}

bool PagedEditor::changeListDepth(int step)
{
    if (!m_file || isEditingTextBox())
        return false;
    const auto ranges = formattingTargets();
    if (ranges.isEmpty())
        return false;
    const auto &numbering = m_file->model().numbering;
    const auto reference = [](const QTextBlockFormat &format) {
        return NumberingReference{format.intProperty(DocumentBlock::NumberingId),
                                  format.intProperty(DocumentBlock::NumberingLevel)};
    };
    for (const auto &range : ranges)
        if (!numbering.level(reference(range.blockFormat())))
            return false;
    m_cursor.beginEditBlock();
    for (const auto &range : ranges) {
        QTextCursor edit(range.block());
        auto format = edit.blockFormat();
        auto level = reference(format);
        level.level += step;
        if (numbering.level(level)) {
            format.setProperty(DocumentBlock::NumberingLevel, level.level);
        } else if (step < 0 && level.level < 0) {
            format.setProperty(DocumentBlock::NumberingId, 0);
        } else {
            continue;
        }
        edit.setBlockFormat(format);
    }
    m_cursor.endEditBlock();
    cursorChanged();
    return true;
}

QTextCursor PagedEditor::inlineLayoutTarget() const
{
    if (isEditingTextBox())
        return {};
    const auto ranges = formattingTargets();
    if (ranges.size() != 1)
        return {};
    auto target = ranges.first();
    if (target.hasSelection())
        return target;
    for (auto it = target.block().begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        if (target.position() < fragment.position() || target.position() > fragment.position() + fragment.length()
            || !fragment.charFormat().intProperty(InlineTypography::Kind))
            continue;
        target.setPosition(fragment.position());
        target.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
        break;
    }
    return target;
}

QString PagedEditor::inlineLayoutText() const
{
    const auto target = inlineLayoutTarget();
    const auto text = target.selectedText();
    return text.contains(QChar::ObjectReplacementCharacter) || text.contains(QChar::LineSeparator) || text.contains(u'\t')
        ? QString{} : text;
}

QTextCharFormat PagedEditor::inlineLayoutFormat() const
{
    auto target = inlineLayoutTarget();
    if (target.hasSelection())
        target.setPosition(target.selectionStart() + 1);
    return target.charFormat();
}

void PagedEditor::setInlineLayout(InlineLayout kind, QString option, bool enlarged, const QString &text)
{
    finishComposition();
    if (isEditingTextBox())
        return;
    auto ranges = formattingTargets();
    if (ranges.isEmpty())
        return;
    if (kind == InlineLayout::None) {
        QTextCharFormat format;
        format.setProperty(InlineTypography::Kind, 0);
        format.setProperty(InlineTypography::Option, QString{});
        format.setProperty(InlineTypography::Enlarged, false);
        if (hasSelection()) {
            formatText(format);
        } else {
            for (auto it = m_cursor.block().begin(); !it.atEnd(); ++it) {
                const auto fragment = it.fragment();
                if (m_cursor.position() < fragment.position() || m_cursor.position() > fragment.position() + fragment.length()
                    || !fragment.charFormat().intProperty(InlineTypography::Kind))
                    continue;
                QTextCursor edit(&m_document);
                edit.setPosition(fragment.position());
                edit.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
                edit.mergeCharFormat(format);
                break;
            }
            m_cursor.mergeCharFormat(format);
            cursorChanged();
        }
        return;
    }
    auto range = inlineLayoutTarget();
    if (range.isNull())
        return;
    const QString original = range.selectedText();
    if (original.contains(QChar::ObjectReplacementCharacter) || original.contains(QChar::LineSeparator)
        || original.contains(u'\t') || text.isEmpty() || text.contains(u'\n') || text.contains(u'\t'))
        return;
    auto probe = range;
    if (probe.hasSelection())
        probe.setPosition(probe.selectionStart() + 1);
    auto format = PictureObject::textFormat(probe.charFormat());
    format.clearProperty(DocumentAdapter::SourceRun);
    format.setProperty(InlineTypography::Kind, int(kind));
    format.setProperty(InlineTypography::Option, option);
    format.setProperty(InlineTypography::Enlarged, enlarged);
    m_cursor.beginEditBlock();
    range.insertText(text, format);
    m_selection.clearFlow();
    m_cursor = range;
    m_cursor.setCharFormat(PictureObject::textFormat(probe.charFormat()));
    QTextCharFormat after = m_cursor.charFormat();
    after.clearProperty(InlineTypography::Kind);
    after.clearProperty(InlineTypography::Option);
    after.clearProperty(InlineTypography::Enlarged);
    m_cursor.setCharFormat(after);
    m_cursor.endEditBlock();
    cursorChanged();
}

void PagedEditor::changeParagraphIndent(int direction)
{
    if (direction == 0 || changeListDepth(direction))
        return;
    constexpr qreal step = 24;
    constexpr qreal maxIndent = 960;
    const auto current = paragraphFormat().leftMargin();
    const auto margin = qBound(0.0, current + direction * step, maxIndent);
    if (margin != current) {
        QTextBlockFormat format;
        format.setLeftMargin(margin);
        formatParagraph(format);
    }
}
