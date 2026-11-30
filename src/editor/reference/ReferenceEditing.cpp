#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxFile.h"

#include <QTextFrame>
#include <QTextTable>
#include <QUuid>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

std::optional<CaptionKind> captionFor(const QString &instruction)
{
    if (Reference::fieldName(instruction) != u"SEQ")
        return {};
    const auto name = Reference::fieldArgument(instruction);
    if (name.compare(u"Figure", Qt::CaseInsensitive) == 0 || name == u"图")
        return CaptionKind::Figure;
    if (name.compare(u"Table", Qt::CaseInsensitive) == 0 || name == u"表")
        return CaptionKind::Table;
    return {};
}

QTextCursor selectRange(const QTextBlock &block, int start, int end)
{
    QTextCursor cursor(block);
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    return cursor;
}

}

void PagedEditor::indexReferences() const
{
    if (m_referenceRevision == m_document.revision())
        return;
    m_referenceRevision = m_document.revision();
    m_referenceGroups.clear();
    m_referenceTargets.clear();
    m_referenceNotes.clear();
    m_citedSources.clear();
    if (!m_file)
        return;
    const auto footnotes = m_file->notes(NoteKind::Footnote);
    const auto endnotes = m_file->notes(NoteKind::Endnote);
    const auto *root = m_document.rootFrame();
    QSet<int> topLevel;
    for (auto it = root->begin(); it != root->end(); ++it) {
        const auto block = it.currentBlock();
        if (block.isValid())
            topLevel.insert(block.position());
    }
    for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
        if (DocumentBlock::isProtected(block))
            continue;
        const auto properties = block.blockFormat();
        const auto group = Reference::Group(properties.intProperty(Reference::GroupKind));
        if (group != Reference::Group::None) {
            if (properties.hasProperty(Reference::GroupStart) && !m_referenceGroups.contains(group))
                m_referenceGroups.insert(group, {block, {}});
            const auto it = m_referenceGroups.find(group);
            if (it != m_referenceGroups.end() && !it->last.isValid() && properties.boolProperty(Reference::GroupEnd))
                it->last = block;
            continue;
        }
        QString text;
        std::optional<CaptionKind> caption;
        const bool isTopLevel = topLevel.contains(block.position());
        const int level = isTopLevel ? Reference::outlineLevel(properties) : 0;
        const auto bookmark = properties.stringProperty(Reference::Bookmark);
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto part = it.fragment();
            const auto appearance = part.charFormat();
            if (RevisionMark::from(appearance).isDeletion())
                continue;
            if (appearance.hasProperty(Reference::NoteId)) {
                const auto kind = NoteKind(appearance.intProperty(Reference::NoteType));
                const int id = appearance.intProperty(Reference::NoteId);
                const auto &notes = kind == NoteKind::Footnote ? footnotes : endnotes;
                if (notes.contains(id))
                    m_referenceNotes.append({kind, id, part.position(), part.position() + part.length(), part.text(), notes.value(id)});
                continue;
            }
            const auto instruction = appearance.stringProperty(Reference::Instruction);
            if (!instruction.isEmpty()) {
                if (const auto kind = captionFor(instruction))
                    caption = kind;
                else if (Reference::fieldName(instruction) == u"CITATION")
                    m_citedSources.insert(Reference::fieldArgument(instruction));
            }
            if (isTopLevel)
                text += part.text();
        }
        if (!isTopLevel || (!caption && level == 0 && (bookmark.isEmpty() || bookmark.startsWith(u'_'))))
            continue;
        text.remove(QChar::ObjectReplacementCharacter);
        text = text.simplified();
        if (!text.isEmpty())
            m_referenceTargets.append({block, text, bookmark, level, caption});
    }
}

QTextCursor PagedEditor::referenceFieldCursor() const
{
    if (!m_file || m_shapeTextEdit || m_shapeDraw || selectedPicture() || !canEdit())
        return {};
    auto cursor = m_cursor;
    cursor.setPosition(cursor.selectionEnd());
    if (cursor.blockFormat().intProperty(Reference::GroupKind) != int(Reference::Group::None))
        return {};
    return cursor;
}

bool PagedEditor::canInsertReference() const
{
    return !referenceFieldCursor().isNull();
}

bool PagedEditor::canSetOutline() const
{
    auto cursor = referenceFieldCursor();
    return !cursor.isNull() && !cursor.currentTable();
}

int PagedEditor::outlineLevel() const
{
    return canSetOutline() ? Reference::outlineLevel(m_cursor.blockFormat()) : 0;
}

void PagedEditor::setOutlineLevel(int level)
{
    if (!canSetOutline() || level < 0 || level > 9)
        return;
    QTextBlockFormat format;
    format.setHeadingLevel(level);
    formatParagraph(format);
}

QList<PagedEditor::NoteEntry> PagedEditor::referenceNotes() const
{
    indexReferences();
    return m_referenceNotes;
}

void PagedEditor::renumberReferenceNotes()
{
    struct Edit { QTextBlock block; int start; int end; QString label; QTextCharFormat format; };
    QList<Edit> changes;
    QMap<int, int> numbers[2];
    for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto part = it.fragment();
            const auto format = part.charFormat();
            if (!format.hasProperty(Reference::NoteId) || RevisionMark::from(format).isDeletion())
                continue;
            const int id = format.intProperty(Reference::NoteId);
            auto &known = numbers[format.intProperty(Reference::NoteType) == int(NoteKind::Endnote) ? 1 : 0];
            if (!known.contains(id))
                known.insert(id, int(known.size()) + 1);
            const auto label = QString::number(known.value(id));
            if (part.text() != label)
                changes.append({block, part.position(), part.position() + part.length(), label, format});
        }
    }
    for (auto it = changes.crbegin(); it != changes.crend(); ++it)
        selectRange(it->block, it->start, it->end).insertText(it->label, it->format);
}

bool PagedEditor::deleteNoteMark(QTextCursor::MoveOperation direction)
{
    if (!m_file || m_selection.hasFlow() || m_selection.hasCellSelection()
        || (m_file->notes(NoteKind::Footnote).isEmpty() && m_file->notes(NoteKind::Endnote).isEmpty()))
        return false;
    auto span = m_cursor;
    if (!span.hasSelection()) {
        if (direction != QTextCursor::PreviousCharacter && direction != QTextCursor::NextCharacter)
            return false;
        if (!span.movePosition(direction, QTextCursor::KeepAnchor))
            return false;
    }
    const auto block = m_document.findBlock(span.selectionStart());
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto run = it.fragment();
        const int start = run.position();
        const int end = start + run.length();
        if (start > span.selectionStart())
            break;
        if (end < span.selectionEnd() || !run.charFormat().hasProperty(Reference::NoteId))
            continue;
        auto edit = selectRange(block, start, end);
        if (!ensureEditable(edit))
            return true;
        edit.beginEditBlock();
        edit.removeSelectedText();
        renumberReferenceNotes();
        edit.endEditBlock();
        m_selection.clearFlow();
        m_cursor = edit;
        cursorChanged();
        return true;
    }
    return false;
}

bool PagedEditor::insertNote(NoteKind kind, const QString &text)
{
    finishComposition();
    auto cursor = referenceFieldCursor();
    if (cursor.isNull())
        return false;
    const int id = m_file->createNote(kind, text);
    if (id < 0)
        return false;
    const auto base = Reference::textFormat(PictureObject::textFormat(cursor.charFormat()));
    auto mark = base;
    mark.clearProperty(DocumentAdapter::SourceRun);
    mark.clearProperty(RevisionMark::Property);
    mark.clearProperty(DocumentBlock::CommentIds);
    mark.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
    mark.setProperty(Reference::NoteType, int(kind));
    mark.setProperty(Reference::NoteId, id);
    cursor.beginEditBlock();
    cursor.insertText(QString::number(id), mark);
    cursor.setCharFormat(base);
    renumberReferenceNotes();
    cursor.endEditBlock();
    m_selection.clearFlow();
    m_cursor = cursor;
    cursorChanged();
    return true;
}

void PagedEditor::revealNote(const NoteEntry &note)
{
    jumpToText(note.position, note.end);
    emit referenceNotice(u"%1 %2  %3"_s.arg(note.kind == NoteKind::Footnote ? u"脚注"_s : u"尾注"_s, note.label, note.text));
}

void PagedEditor::nextFootnote()
{
    const auto notes = referenceNotes();
    const auto first = std::ranges::find(notes, NoteKind::Footnote, &NoteEntry::kind);
    if (first == notes.end())
        return;
    const auto current = std::find_if(first, notes.end(), [this](const auto &note) {
        return note.kind == NoteKind::Footnote && note.id == m_lastFootnote;
    });
    const auto next = current == notes.end() ? first : std::find_if(std::next(current), notes.end(), [](const auto &note) {
        return note.kind == NoteKind::Footnote;
    });
    const auto &note = next == notes.end() ? *first : *next;
    m_lastFootnote = note.id;
    revealNote(note);
}

CitationStyle PagedEditor::citationStyle() const
{
    return CitationStyle(m_document.rootFrame()->frameFormat().intProperty(Reference::BibliographyStyle));
}

QList<CitationSource> PagedEditor::citationSources() const
{
    return m_file ? m_file->citationSources() : QList<CitationSource>{};
}

bool PagedEditor::hasCitedSources() const
{
    indexReferences();
    return m_file && std::ranges::any_of(m_file->citationSources(), [this](const auto &source) {
        return m_citedSources.contains(source.tag);
    });
}

void PagedEditor::insertReferenceField(QTextCursor &cursor, const QString &instruction, const QString &text,
                                      const QString &bookmark)
{
    const auto base = Reference::textFormat(PictureObject::textFormat(cursor.charFormat()));
    auto format = base;
    format.clearProperty(DocumentAdapter::SourceRun);
    format.clearProperty(RevisionMark::Property);
    format.clearProperty(DocumentBlock::CommentIds);
    format.setProperty(Reference::Instruction, instruction);
    format.setProperty(Reference::FieldIdentity, QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!bookmark.isEmpty()) {
        format.setAnchor(true);
        format.setAnchorHref(u'#' + bookmark);
    }
    cursor.insertText(text, format);
    cursor.setCharFormat(base);
}

bool PagedEditor::insertCitation(const CitationSource &source)
{
    finishComposition();
    auto cursor = referenceFieldCursor();
    if (cursor.isNull())
        return false;
    const auto tag = source.tag.isEmpty() ? m_file->addCitationSource(source) : source.tag;
    const auto &sources = m_file->citationSources();
    const auto known = std::ranges::find(sources, tag, &CitationSource::tag);
    if (known == sources.cend())
        return false;
    cursor.beginEditBlock();
    insertReferenceField(cursor, u"CITATION \"%1\" \\l 2052"_s.arg(tag),
                         Reference::citationText(*known, citationStyle(), sources));
    refreshReferenceValues(false);
    cursor.endEditBlock();
    m_selection.clearFlow();
    m_cursor = cursor;
    cursorChanged();
    return true;
}

void PagedEditor::setCitationStyle(CitationStyle style)
{
    finishComposition();
    if (!m_file || style == citationStyle())
        return;
    auto edit = m_cursor;
    auto *root = m_document.rootFrame();
    auto format = root->frameFormat();
    format.setProperty(Reference::BibliographyStyle, int(style));
    edit.beginEditBlock();
    root->setFrameFormat(format);
    refreshReferenceValues(false);
    m_referenceRevision = -1;
    if (hasReferenceGroup(Reference::Group::Bibliography) && hasCitedSources())
        insertBibliography();
    edit.endEditBlock();
    cursorChanged(false);
}

QList<PagedEditor::ReferenceTarget> PagedEditor::referenceTargets() const
{
    indexReferences();
    return m_referenceTargets;
}

bool PagedEditor::hasCaptions() const
{
    indexReferences();
    return std::ranges::any_of(m_referenceTargets, [](const auto &target) { return target.caption.has_value(); });
}

CaptionKind PagedEditor::captionContext() const
{
    return hasTableTarget() ? CaptionKind::Table : CaptionKind::Figure;
}

QString PagedEditor::ensureReferenceBookmark(const QTextBlock &block)
{
    auto properties = block.blockFormat();
    const auto existing = properties.stringProperty(Reference::Bookmark);
    if (!existing.isEmpty() && !existing.contains(u' ') && !existing.contains(u'"'))
        return existing;
    const auto generated = u"_HumpRef"_s + QUuid::createUuid().toString(QUuid::Id128).left(24);
    QTextCursor cursor(block);
    properties.setProperty(Reference::Bookmark, generated);
    cursor.setBlockFormat(properties);
    return generated;
}

bool PagedEditor::followReferenceBookmark(QStringView name)
{
    if (!m_file || name.isEmpty())
        return false;
    const int source = m_file->bookmarkSource(name.toString());
    for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
        const auto format = block.blockFormat();
        if (format.stringProperty(Reference::Bookmark) == name
            || (source >= 0 && format.hasProperty(DocumentAdapter::SourceBlock)
                && format.intProperty(DocumentAdapter::SourceBlock) == source)) {
            jumpToText(block.position());
            return true;
        }
    }
    return false;
}

bool PagedEditor::activateReferenceAt(QPointF point, Qt::KeyboardModifiers modifiers)
{
    if (modifiers.testFlag(Qt::ShiftModifier) || m_shapeTextEdit || m_formatPainterActive)
        return false;
    if (!viewPage(pageAtViewportY(point.y()) + 1).body.contains(point))
        return false;
    const int position = positionAt(point);
    const auto block = m_document.findBlock(position);
    const bool contents = block.blockFormat().intProperty(Reference::GroupKind) == int(Reference::Group::Contents)
        || block.blockFormat().intProperty(Reference::GroupKind) == int(Reference::Group::Figures);
    const bool follow = bool(modifiers & (Qt::ControlModifier | Qt::MetaModifier));
    if (!contents && !follow)
        return false;
    const auto line = toViewport(m_layout.locateCursor(position));
    if (point.y() < line.top() || point.y() > line.bottom())
        return false;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto piece = it.fragment();
        if (piece.position() <= position && position <= piece.position() + piece.length()) {
            const auto href = piece.charFormat().anchorHref();
            if (href.startsWith(u'#'))
                return followReferenceBookmark(QStringView(href).sliced(1));
        }
    }
    return false;
}

bool PagedEditor::insertCrossReference(const QTextBlock &target, bool pageNumber)
{
    finishComposition();
    auto cursor = referenceFieldCursor();
    if (cursor.isNull() || !target.isValid() || target.document() != &m_document || target == cursor.block())
        return false;
    indexReferences();
    const auto found = std::ranges::find(m_referenceTargets, target, &ReferenceTarget::block);
    if (found == m_referenceTargets.cend())
        return false;
    const auto text = pageNumber ? m_layout.pageLabel(pageForPosition(target.position()) - 1) : found->text;
    cursor.beginEditBlock();
    const auto bookmark = ensureReferenceBookmark(target);
    const auto instruction = (pageNumber ? u"PAGEREF "_s : u"REF "_s) + bookmark + u" \\h";
    insertReferenceField(cursor, instruction, text, bookmark);
    cursor.endEditBlock();
    m_selection.clearFlow();
    m_cursor = cursor;
    cursorChanged();
    return true;
}
