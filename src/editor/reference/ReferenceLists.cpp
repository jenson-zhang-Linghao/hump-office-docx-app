#include "editor/PagedEditor.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "io/docx/DocxFile.h"
#include "model/style/GalleryStyles.h"

#include <QRegularExpression>
#include <QTextTable>
#include <QUuid>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

Paragraph referenceTitle(const QString &title, bool centered = false)
{
    Paragraph paragraph;
    paragraph.format.setTopMargin(10);
    paragraph.format.setBottomMargin(6);
    if (centered)
        paragraph.format.setAlignment(Qt::AlignHCenter);
    QTextCharFormat format;
    format.setFontWeight(QFont::Bold);
    format.setFontPointSize(centered ? 20 : 14);
    paragraph.runs.append({title, format});
    return paragraph;
}

Run fieldRun(const QString &code, const QString &text, const QTextCharFormat &base)
{
    auto format = base;
    format.setProperty(Reference::Instruction, code);
    format.setProperty(Reference::FieldIdentity, QUuid::createUuid().toString(QUuid::Id128));
    return {text, format};
}

}

bool PagedEditor::hasReferenceGroup(Reference::Group group) const
{
    indexReferences();
    return m_referenceGroups.value(group).last.isValid();
}

QTextCursor PagedEditor::referenceParagraphCursor(bool before) const
{
    auto cursor = m_cursor;
    if (const auto target = tableEditTarget(); target.first) {
        const auto *table = target.first;
        while (const auto *outer = qobject_cast<const QTextTable *>(table->parentFrame()))
            table = outer;
        cursor.setPosition(table->lastPosition() + 1);
        if (!cursor.currentTable() && !DocumentBlock::isProtected(cursor.block())) {
            cursor.movePosition(QTextCursor::StartOfBlock);
            return cursor;
        }
        cursor.setPosition(table->firstPosition() - 1);
    }
    if (cursor.currentTable() || DocumentBlock::isProtected(cursor.block()) || DocumentBlock::endsSection(cursor.block())) {
        const auto *root = m_document.rootFrame();
        for (auto entry = root->begin(); entry != root->end(); ++entry) {
            const auto block = entry.currentBlock();
            if (block.isValid() && !DocumentBlock::isProtected(block) && !DocumentBlock::endsSection(block)) {
                cursor = QTextCursor(block);
                break;
            }
        }
    }
    if (cursor.currentTable() || DocumentBlock::isProtected(cursor.block()) || DocumentBlock::endsSection(cursor.block()))
        return {};
    if (cursor.blockFormat().intProperty(Reference::GroupKind) != int(Reference::Group::None)) {
        auto block = cursor.block();
        while (block.next().isValid() && block.next().blockFormat().intProperty(Reference::GroupKind)
               == cursor.blockFormat().intProperty(Reference::GroupKind) && !block.blockFormat().boolProperty(Reference::GroupEnd))
            block = block.next();
        cursor = QTextCursor(block);
        before = false;
    }
    cursor.movePosition(before ? QTextCursor::StartOfBlock : QTextCursor::EndOfBlock);
    return cursor;
}

QTextCursor PagedEditor::writeReferenceGroup(Reference::Group kind, const QString &instruction,
                                             const QList<Paragraph> &paragraphs, const ReferenceGroupRange &existing)
{
    if (paragraphs.isEmpty())
        return {};
    auto edit = existing.first.isValid() && existing.last.isValid()
        ? QTextCursor(existing.first) : referenceParagraphCursor(kind == Reference::Group::Contents);
    if (edit.isNull())
        return {};
    if (existing.first.isValid() && existing.last.isValid()) {
        edit.setPosition(existing.last.position() + existing.last.length() - 1, QTextCursor::KeepAnchor);
        edit.removeSelectedText();
    } else if (edit.atBlockStart()) {
        edit.insertBlock(edit.blockFormat(), edit.block().charFormat());
        edit.movePosition(QTextCursor::PreviousBlock);
    } else {
        edit.insertBlock(QTextBlockFormat{}, QTextCharFormat{});
    }
    const int start = edit.position();
    for (qsizetype i = 0; i < paragraphs.size(); ++i) {
        const auto &paragraph = paragraphs.at(i);
        auto format = paragraph.format;
        if (kind != Reference::Group::None) {
            format.setProperty(Reference::GroupKind, int(kind));
            if (i == 0)
                format.setProperty(Reference::GroupStart, instruction);
            if (i + 1 == paragraphs.size())
                format.setProperty(Reference::GroupEnd, true);
        }
        if (!paragraph.styleId.isEmpty())
            format.setProperty(DocumentBlock::ParagraphStyle, paragraph.styleId);
        if (i == 0) {
            edit.setBlockFormat(format);
            edit.setBlockCharFormat(paragraph.textFormat);
        } else {
            edit.insertBlock(format, paragraph.textFormat);
        }
        for (const auto &run : paragraph.runs)
            edit.insertText(run.text, run.format);
    }
    if (edit.atEnd() && kind != Reference::Group::None)
        edit.insertBlock(QTextBlockFormat{}, QTextCharFormat{});
    edit.setPosition(start);
    return edit;
}

bool PagedEditor::insertContents()
{
    return buildReferenceList(Reference::Group::Contents);
}

bool PagedEditor::insertFigureList()
{
    return buildReferenceList(Reference::Group::Figures);
}

bool PagedEditor::buildReferenceList(Reference::Group kind)
{
    finishComposition();
    if (!m_file)
        return false;
    const bool toc = kind == Reference::Group::Contents;
    indexReferences();
    const auto existing = m_referenceGroups.value(kind);
    if (existing.first.isValid() && !existing.last.isValid())
        return false;
    const auto anchor = existing.first.isValid() ? QTextCursor(existing.first) : referenceParagraphCursor(toc);
    if (anchor.isNull())
        return false;
    const auto page = m_layout.locateCursor(anchor.position()).page;
    const qreal width = m_layout.pages().at(page).body.width();
    QString instruction = toc ? u" TOC \\o \"1-3\" \\h \\z \\u "_s : u" TOC \\h \\z \\t \"Caption,1\" "_s;
    if (existing.first.isValid() && toc)
        instruction = existing.first.blockFormat().stringProperty(Reference::GroupStart);
    static const QRegularExpression levels(uR"re(\\o\s+"([1-9])-([1-9])")re"_s, QRegularExpression::CaseInsensitiveOption);
    const auto bounds = levels.match(instruction);
    const int firstLevel = bounds.hasMatch() ? bounds.captured(1).toInt() : 1;
    const int lastLevel = bounds.hasMatch() ? bounds.captured(2).toInt() : 3;
    if (!toc && !hasCaptions())
        return false;
    auto edit = m_cursor;
    edit.beginEditBlock();
    refreshReferenceValues(false);
    m_referenceRevision = -1;
    const auto targets = referenceTargets();
    QList<Paragraph> rows;
    if (!toc || !existing.first.isValid() || !existing.first.blockFormat().boolProperty(Reference::ContentsEntry))
        rows.append(referenceTitle(toc ? u"目录"_s : u"图表目录"_s, toc));
    for (const auto &target : targets) {
        if (toc ? target.level < firstLevel || target.level > lastLevel : !target.caption)
            continue;
        const auto bookmark = ensureReferenceBookmark(target.block);
        const auto label = m_layout.pageLabel(m_layout.locateCursor(target.block.position()).page);
        Paragraph row;
        row.format.setLeftMargin(toc ? (target.level - firstLevel) * 16 : 0);
        row.format.setBottomMargin(2);
        row.format.setTabPositions({QTextOption::Tab(qMax(24.0, width - 4), QTextOption::RightTab)});
        row.format.setProperty(Reference::TabLeader, true);
        if (toc) {
            row.styleId = u"TOC%1"_s.arg(target.level);
            row.format.setProperty(Reference::ContentsEntry, true);
        }
        QTextCharFormat link;
        link.setAnchor(true);
        link.setAnchorHref(u'#' + bookmark);
        row.runs.append(fieldRun(u"REF %1 \\h"_s.arg(bookmark), target.text, link));
        row.runs.append({u"\t"_s, link});
        row.runs.append(fieldRun(u"PAGEREF %1 \\h"_s.arg(bookmark), label, link));
        rows.append(std::move(row));
    }
    const auto cursor = writeReferenceGroup(kind, instruction, rows, existing);
    if (!cursor.isNull()) {
        refreshReferenceValues(true);
        m_selection.clearFlow();
        m_cursor = cursor;
    }
    edit.endEditBlock();
    cursorChanged();
    return !cursor.isNull();
}

bool PagedEditor::insertBibliography()
{
    finishComposition();
    if (!hasCitedSources())
        return false;
    const auto existing = m_referenceGroups.value(Reference::Group::Bibliography);
    if (existing.first.isValid() && !existing.last.isValid())
        return false;
    const auto &sources = m_file->citationSources();
    QList<CitationSource> cited;
    for (const auto &source : sources)
        if (m_citedSources.contains(source.tag))
            cited.append(source);
    std::ranges::sort(cited, [](const CitationSource &a, const CitationSource &b) {
        if (const auto order = QString::localeAwareCompare(a.author, b.author); order != 0)
            return order < 0;
        if (a.year != b.year)
            return a.year < b.year;
        return QString::localeAwareCompare(a.title, b.title) < 0;
    });
    QList<Paragraph> rows{referenceTitle(u"参考文献"_s)};
    for (const auto &source : cited) {
        Paragraph paragraph;
        paragraph.format.setLeftMargin(22);
        paragraph.format.setTextIndent(-22);
        paragraph.format.setBottomMargin(5);
        paragraph.runs.append({Reference::bibliographyText(source, citationStyle(), sources), {}});
        rows.append(std::move(paragraph));
    }
    auto edit = m_cursor;
    edit.beginEditBlock();
    const auto cursor = writeReferenceGroup(Reference::Group::Bibliography, u" BIBLIOGRAPHY "_s, rows, existing);
    edit.endEditBlock();
    if (cursor.isNull())
        return false;
    m_selection.clearFlow();
    m_cursor = cursor;
    cursorChanged();
    return true;
}

bool PagedEditor::insertCaption(CaptionKind kind, const QString &text)
{
    finishComposition();
    if (!m_file || text.trimmed().isEmpty())
        return false;
    const GalleryStyle style{u"Caption", u"Caption", u"题注", false, 10, 0xff394a60};
    auto paragraph = m_file->galleryStyle(style);
    paragraph.format.setTopMargin(4);
    paragraph.format.setBottomMargin(6);
    paragraph.runs.append({Reference::captionLabel(kind) + u' ', paragraph.textFormat});
    paragraph.runs.append(fieldRun(u"SEQ %1 \\* ARABIC"_s.arg(Reference::sequenceName(kind)), u"1"_s, paragraph.textFormat));
    paragraph.runs.append({u' ' + text.trimmed(), paragraph.textFormat});
    auto edit = m_cursor;
    edit.beginEditBlock();
    const auto cursor = writeReferenceGroup(Reference::Group::None, {}, {paragraph}, {});
    if (!cursor.isNull()) {
        refreshReferenceValues(true);
        m_selection.clearFlow();
        m_cursor = cursor;
    }
    edit.endEditBlock();
    cursorChanged();
    return !cursor.isNull();
}

void PagedEditor::refreshReferenceValues(bool repaginate, bool contentsOnly)
{
    struct FieldEdit
    {
        int first;
        int last;
        QString result;
        QTextCharFormat format;
    };
    for (int pass = 0; pass < (repaginate ? 3 : 1); ++pass) {
        QHash<QString, ReferenceTarget> targets;
        QHash<int, int> bookmarkSources;
        if (repaginate) {
            m_layout.invalidateProjection();
            m_referenceRevision = -1;
            if (!contentsOnly) {
                for (const auto &target : referenceTargets())
                    if (!target.bookmark.isEmpty())
                        targets.insert(target.bookmark, target);
            }
            for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
                const auto format = block.blockFormat();
                if (format.hasProperty(DocumentAdapter::SourceBlock)) {
                    const int source = format.intProperty(DocumentAdapter::SourceBlock);
                    if (!bookmarkSources.contains(source))
                        bookmarkSources.insert(source, block.position());
                }
            }
        }
        const auto &sources = m_file->citationSources();
        QMap<QString, int> sequence;
        QList<FieldEdit> changes;
        for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
            if (DocumentBlock::isProtected(block) || (contentsOnly && !block.blockFormat().boolProperty(Reference::ContentsEntry)))
                continue;
            for (auto it = block.begin(); !it.atEnd();) {
                const auto part = it.fragment();
                ++it;
                const auto format = part.charFormat();
                const auto instruction = format.stringProperty(Reference::Instruction);
                if (instruction.isEmpty() || RevisionMark::from(format).isDeletion())
                    continue;
                const auto identity = format.property(Reference::FieldIdentity);
                auto cached = part.text();
                int end = part.position() + part.length();
                while (!it.atEnd() && it.fragment().charFormat().property(Reference::FieldIdentity) == identity
                       && it.fragment().charFormat().stringProperty(Reference::Instruction) == instruction
                       && !RevisionMark::from(it.fragment().charFormat()).isDeletion()) {
                    cached += it.fragment().text();
                    end += it.fragment().length();
                    ++it;
                }
                const auto name = Reference::fieldName(instruction);
                if (contentsOnly && name != u"PAGEREF")
                    continue;
                const auto argument = Reference::fieldArgument(instruction);
                QString value;
                if (name == u"CITATION") {
                    const auto source = std::ranges::find(sources, argument, &CitationSource::tag);
                    if (source != sources.end())
                        value = Reference::citationText(*source, citationStyle(), sources);
                } else if (name == u"SEQ") {
                    const auto key = argument.toCaseFolded();
                    if (key == u"figure" || key == u"table" || key == u"图" || key == u"表") {
                        auto &index = sequence[key == u"figure" || key == u"图" ? u"figure"_s : u"table"_s];
                        if (instruction.contains(u"\\r", Qt::CaseInsensitive))
                            index = qMax(index, cached.toInt());
                        else
                            value = QString::number(++index);
                    }
                } else if (repaginate && (name == u"REF" || name == u"PAGEREF")) {
                    const auto target = targets.constFind(argument);
                    if (name == u"PAGEREF") {
                        const int position = target != targets.cend() ? target->block.position()
                            : bookmarkSources.value(m_file->bookmarkSource(argument), -1);
                        if (position >= 0)
                            value = m_layout.pageLabel(m_layout.locateCursor(position).page);
                    } else if (target != targets.cend()) {
                        value = target->text;
                    }
                }
                if (!value.isEmpty() && value != cached)
                    changes.append({part.position(), end, value, format});
            }
        }
        if (changes.isEmpty()) {
            if (contentsOnly)
                return;
            break;
        }
        QTextCursor cursor(&m_document);
        for (auto it = changes.crbegin(); it != changes.crend(); ++it) {
            cursor.setPosition(it->first);
            cursor.setPosition(it->last, QTextCursor::KeepAnchor);
            cursor.insertText(it->result, it->format);
        }
    }
    m_layout.invalidateProjection();
}
