#include "editor/qt/DocumentAdapter.h"
#include "model/review/Revision.h"
#include "editor/qt/PictureObject.h"
#include "model/document/Document.h"
#include "editor/qt/DocumentBlock.h"
#include "model/table/Table.h"

#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextTable>

namespace DocumentAdapter {
namespace {


QTextBlockFormat tableSeparator()
{
    QTextBlockFormat format;
    format.setProperty(DocumentBlock::TableSeparator, true);
    return format;
}

QTextTableFormat editableTableFormat(const Table &table)
{
    auto format = table.format;
    format.setProperty(SourceTable, table.sourceIndex);
    if (table.placement)
        format.setProperty(TableFloatingPlacement, QVariant::fromValue(*table.placement));
    if (table.indent.type() == QTextLength::FixedLength && format.alignment() == Qt::AlignLeft)
        format.setLeftMargin(table.indent.rawValue());
    QList<qreal> grid;
    qreal total = 0;
    int known = 0;
    for (const auto &column : table.columns) {
        const qreal width = column.preferredWidth.type() == QTextLength::FixedLength && column.preferredWidth.rawValue() > 0
            ? column.preferredWidth.rawValue() : column.gridWidth;
        grid.append(width);
        if (width > 0) {
            total += width;
            ++known;
        }
    }
    const qreal fallback = known > 0 ? total / known : 1;
    const qreal tableWidth = fallback * grid.size();
    if (format.width().type() == QTextLength::VariableLength) {
        format.setWidth(known > 0 ? QTextLength(QTextLength::FixedLength, tableWidth)
                                  : QTextLength(QTextLength::PercentageLength, 100));
    }
    QList<QTextLength> widths;
    for (const auto width : grid)
        widths.append(QTextLength(QTextLength::PercentageLength, 100 * (width > 0 ? width : fallback) / tableWidth));
    format.setColumnWidthConstraints(widths);
    return format;
}

void appendStory(QTextCursor &cursor, const Story &story, QList<Table> &previews);

void appendTable(QTextCursor &cursor, const Table &source, QList<Table> &previews)
{
    auto *table = cursor.insertTable(int(source.rows.size()), int(source.columns.size()), editableTableFormat(source));
    for (qsizetype row = 0; row < source.rows.size(); ++row) {
        for (const auto &entry : source.rows.at(row).cells) {
            if (entry.rowSpan > 1 || entry.columnSpan > 1)
                table->mergeCells(int(row), entry.column, entry.rowSpan, entry.columnSpan);
        }
    }
    for (qsizetype row = 0; row < source.rows.size(); ++row) {
        const auto &sourceRow = source.rows.at(row);
        for (const auto &entry : sourceRow.cells) {
            auto cell = table->cellAt(int(row), entry.column);
            auto format = entry.format;
            if (sourceRow.heightRule != TableRowHeightRule::Auto) {
                format.setProperty(TableCellMinimumHeight, sourceRow.height);
                format.setProperty(TableCellHeightRule, int(sourceRow.heightRule));
            }
            cell.setFormat(format);
            auto content = cell.firstCursorPosition();
            appendStory(content, entry.content, previews);
        }
    }
    cursor.setPosition(table->lastPosition() + 1);
    cursor.setBlockFormat(tableSeparator());
}

void appendStory(QTextCursor &cursor, const Story &story, QList<Table> &previews)
{
    bool reuseBlock = true;
    for (const auto &block : story.blocks) {
        if (const auto *table = std::get_if<std::shared_ptr<const Table>>(&block)) {
            if (reuseBlock)
                cursor.setBlockFormat(tableSeparator());
            appendTable(cursor, **table, previews);
            reuseBlock = true;
            continue;
        }
        const auto *protect = std::get_if<ProtectedBlock>(&block);
        const auto &paragraph = protect ? protect->placeholder : std::get<Paragraph>(block);
        auto format = paragraph.format;
        if (!paragraph.styleId.isEmpty())
            format.setProperty(DocumentBlock::ParagraphStyle, paragraph.styleId);
        if (paragraph.numbering) {
            format.setProperty(DocumentBlock::NumberingId, paragraph.numbering->id);
            format.setProperty(DocumentBlock::NumberingLevel, paragraph.numbering->level);
        }
        if (paragraph.sourceIndex >= 0)
            format.setProperty(SourceBlock, paragraph.sourceIndex);
        if (paragraph.endsSection)
            format.setProperty(DocumentBlock::SectionEnd, true);
        if (protect) {
            format.setProperty(DocumentBlock::Protected, true);
            if (protect->table) {
                format.setProperty(DocumentBlock::TableIndex, int(previews.size()));
                previews.append(*protect->table);
            }
        }
        if (reuseBlock) {
            cursor.setBlockFormat(format);
            if (cursor.position() == 0)
                cursor.setBlockCharFormat(paragraph.textFormat);
            else
                cursor.setCharFormat(paragraph.textFormat);
        } else {
            cursor.insertBlock(format, paragraph.textFormat);
        }
        reuseBlock = false;
        for (const auto &run : paragraph.runs) {
            auto textFormat = run.format;
            if (run.sourceIndex >= 0)
                textFormat.setProperty(SourceRun, run.sourceIndex);
            if (run.picture)
                PictureObject::insert(cursor, run.picture, textFormat);
            else
                cursor.insertText(run.text, textFormat);
        }
    }
    if (!story.blocks.isEmpty()) {
        const auto *last = std::get_if<ProtectedBlock>(&story.blocks.last());
        if (last && last->kind == ProtectedBlockKind::Table)
            cursor.insertBlock(tableSeparator(), {});
    }
}

}

QList<Table> populate(const Document &model, QTextDocument &document)
{
    const bool layoutEnabled = document.isLayoutEnabled();
    document.setUndoRedoEnabled(false);
    document.setLayoutEnabled(false);
    document.clear();
    document.setDocumentMargin(0);
    document.setUseDesignMetrics(true);
    document.setDefaultFont(QFont(QStringLiteral("Arial"), 11));
    auto textOption = document.defaultTextOption();
    textOption.setTabStopDistance(model.settings.defaultTabStop);
    document.setDefaultTextOption(textOption);

    const auto &section = model.sections.first();
    const auto margins = section.layoutMargins();
    document.setPageSize(section.paper);
    auto frame = document.rootFrame()->frameFormat();
    frame.setLeftMargin(margins.left());
    frame.setTopMargin(margins.top());
    frame.setRightMargin(margins.right());
    frame.setBottomMargin(margins.bottom());
    frame.setProperty(DefaultWordFontMetrics, model.settings.useDefaultWordFontMetrics);
    frame.setProperty(CharacterSpacingControl, int(model.settings.characterSpacingControl));
    frame.setProperty(LegacyPunctuationMetrics, model.settings.useLegacyPunctuationMetrics);
    frame.setProperty(Reference::BibliographyStyle, int(model.settings.citationStyle));
    document.rootFrame()->setFrameFormat(frame);

    QTextCursor cursor(&document);
    QList<Table> previews;
    appendStory(cursor, model.body, previews);
    document.setLayoutEnabled(layoutEnabled);
    document.setUndoRedoEnabled(true);
    document.setModified(false);
    return previews;
}

Paragraph captureParagraph(const QTextBlock &block)
{
    Paragraph result;
    result.format = block.blockFormat();
    result.textFormat = block.charFormat();
    result.endsSection = DocumentBlock::endsSection(block);
    for (const int property : {DocumentBlock::Protected, DocumentBlock::SectionEnd, DocumentBlock::TableIndex,
                               DocumentBlock::TableSeparator})
        result.format.clearProperty(property);
    result.styleId = result.format.stringProperty(DocumentBlock::ParagraphStyle);
    result.format.clearProperty(DocumentBlock::ParagraphStyle);
    if (result.format.hasProperty(DocumentBlock::NumberingId)) {
        result.numbering = NumberingReference{result.format.intProperty(DocumentBlock::NumberingId),
                                              result.format.intProperty(DocumentBlock::NumberingLevel)};
        result.format.clearProperty(DocumentBlock::NumberingId);
        result.format.clearProperty(DocumentBlock::NumberingLevel);
    }
    if (result.format.hasProperty(SourceBlock)) {
        result.sourceIndex = result.format.intProperty(SourceBlock);
        result.format.clearProperty(SourceBlock);
    }
    for (auto fragment = block.begin(); !fragment.atEnd(); ++fragment) {
        const auto run = fragment.fragment();
        if (!run.isValid())
            continue;
        auto format = run.charFormat();
        const int source = format.hasProperty(SourceRun) ? format.intProperty(SourceRun) : -1;
        format.clearProperty(SourceRun);
        if (const auto picture = PictureObject::fromFormat(format)) {
            const auto textFormat = PictureObject::textFormat(format);
            for (const auto character : run.text()) {
                if (character == QChar::ObjectReplacementCharacter)
                    result.runs.append({{}, textFormat, PageField::None, {}, source, picture});
            }
        } else {
            result.runs.append({run.text(), format, PageField::None, {}, source});
        }
    }
    return result;
}

namespace {

std::optional<Story> captureStory(QTextFrame::iterator it, QTextFrame::iterator end, StoryKind kind,
                                  const QList<Table> &previews, const QString &partName);

void captureFragmentBlocks(Story &story, QTextFrame::iterator it, QTextFrame::iterator end, int first, int last);

std::shared_ptr<const Table> captureTable(const QTextTable &source, const QList<Table> &previews,
                                          const QString &partName, QRect selection = {})
{
    auto table = std::make_shared<Table>();
    table->format = source.format();
    table->format.clearProperty(TableFloatingPlacement);
    if (table->format.hasProperty(SourceTable)) {
        table->sourceIndex = table->format.intProperty(SourceTable);
        table->format.clearProperty(SourceTable);
    }
    const bool fragment = !selection.isNull();
    if (!fragment)
        selection = QRect(0, 0, source.columns(), source.rows());
    else
        table->sourceIndex = -1;
    table->headerRows = qBound(0, table->format.headerRowCount() - selection.top(), selection.height());
    table->format.setHeaderRowCount(table->headerRows);
    const auto constraints = table->format.columnWidthConstraints();
    for (int column = selection.left(); column <= selection.right(); ++column) {
        const auto constraint = constraints.value(column);
        const qreal gridWidth = (constraint.type() == QTextLength::FixedLength
                                || (fragment && constraint.type() == QTextLength::PercentageLength))
            ? constraint.rawValue() : 0;
        table->columns.append(TableColumn{gridWidth, constraint});
    }
    for (int row = selection.top(); row <= selection.bottom(); ++row) {
        TableRow entry;
        entry.header = row - selection.top() < table->headerRows;
        for (int column = selection.left(); column <= selection.right(); ++column) {
            const auto cell = source.cellAt(row, column);
            if (!cell.isValid())
                return {};
            if (qMax(selection.top(), cell.row()) != row || qMax(selection.left(), cell.column()) != column)
                continue;
            Story content{StoryKind::Cell};
            if (fragment) {
                captureFragmentBlocks(content, cell.begin(), cell.end(), cell.firstPosition(), cell.lastPosition() + 1);
            } else {
                auto captured = captureStory(cell.begin(), cell.end(), StoryKind::Cell, previews, partName);
                if (!captured)
                    return {};
                content = std::move(*captured);
            }
            entry.cells.append(TableCell{column - selection.left(),
                                        qMin(cell.column() + cell.columnSpan(), selection.right() + 1) - column,
                                        qMin(cell.row() + cell.rowSpan(), selection.bottom() + 1) - row,
                                        cell.format().toTableCellFormat(), {}, std::move(content)});
        }
        table->rows.append(std::move(entry));
    }
    return table;
}

std::optional<Story> captureStory(QTextFrame::iterator it, QTextFrame::iterator end, StoryKind kind,
                                  const QList<Table> &previews, const QString &partName)
{
    Story story{kind, partName};
    for (; it != end; ++it) {
        if (const auto *frame = it.currentFrame()) {
            const auto *table = qobject_cast<const QTextTable *>(frame);
            if (!table)
                return std::nullopt;
            auto captured = captureTable(*table, previews, partName);
            if (!captured)
                return std::nullopt;
            story.blocks.append(std::move(captured));
            continue;
        }
        const auto block = it.currentBlock();
        if (!block.isValid())
            return std::nullopt;
        const auto format = block.blockFormat();
        if (block.text().isEmpty() && format.boolProperty(DocumentBlock::TableSeparator))
            continue;
        auto paragraph = captureParagraph(block);
        if (!DocumentBlock::isProtected(block)) {
            story.blocks.append(std::move(paragraph));
        } else {
            const int index = format.hasProperty(DocumentBlock::TableIndex) ? format.intProperty(DocumentBlock::TableIndex) : -1;
            const auto type = index >= 0 ? ProtectedBlockKind::Table
                : paragraph.endsSection ? ProtectedBlockKind::SectionEnd : ProtectedBlockKind::Unsupported;
            auto table = index >= 0 && index < previews.size() ? std::make_shared<const Table>(previews.at(index)) : nullptr;
            story.blocks.append(ProtectedBlock{std::move(paragraph), std::move(table), type});
        }
    }
    return story;
}

void captureFragmentBlocks(Story &story, QTextFrame::iterator it, QTextFrame::iterator end, int first, int last)
{
    for (; it != end; ++it) {
        if (const auto *table = qobject_cast<const QTextTable *>(it.currentFrame())) {
            if (first <= table->firstPosition() - 1 && last > table->lastPosition()) {
                auto captured = captureTable(*table, {}, {}, QRect(0, 0, table->columns(), table->rows()));
                if (captured)
                    story.blocks.append(std::move(captured));
            } else if (first <= table->lastPosition() && last >= table->firstPosition()) {
                for (int row = 0; row < table->rows(); ++row) {
                    for (int column = 0; column < table->columns(); ++column) {
                        const auto cell = table->cellAt(row, column);
                        if (cell.row() == row && cell.column() == column && first <= cell.lastPosition()
                            && last >= cell.firstPosition())
                            captureFragmentBlocks(story, cell.begin(), cell.end(), first, last);
                    }
                }
            }
            continue;
        }
        const auto block = it.currentBlock();
        if (!block.isValid() || block.position() >= last || block.position() + block.length() <= first
            || (block.text().isEmpty() && block.blockFormat().boolProperty(DocumentBlock::TableSeparator)))
            continue;
        auto paragraph = captureParagraph(block);
        paragraph.sourceIndex = -1;
        paragraph.styleId.clear();
        paragraph.numbering.reset();
        paragraph.endsSection = false;
        paragraph.textFormat = PictureObject::textFormat(paragraph.textFormat);
        paragraph.textFormat.clearProperty(SourceRun);
        paragraph.format.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
        paragraph.format.clearProperty(DocumentBlock::CoverPage);
        paragraph.textFormat.clearProperty(DocumentBlock::CommentIds);
        int position = block.position();
        QList<Run> runs;
        for (auto &run : paragraph.runs) {
            const int length = run.picture ? 1 : int(run.text.size());
            const int left = qMax(position, first);
            const int right = qMin(position + length, last);
            if (left < right) {
                if (!run.picture)
                    run.text = run.text.mid(left - position, right - left);
                run.sourceIndex = -1;
                run.format.clearProperty(DocumentBlock::CommentIds);
                runs.append(std::move(run));
            }
            position += length;
        }
        paragraph.runs = std::move(runs);
        story.blocks.append(std::move(paragraph));
    }
}

void clearClipboardAnnotations(Paragraph &paragraph, bool &removedDeletedText)
{
    for (const auto key : {Reference::Bookmark, Reference::GroupKind, Reference::GroupStart, Reference::GroupEnd})
        paragraph.format.clearProperty(key);
    paragraph.textFormat = Reference::textFormat(paragraph.textFormat);
    paragraph.textFormat.clearProperty(RevisionMark::Property);
    paragraph.textFormat.clearProperty(DocumentBlock::CommentIds);
    paragraph.textFormat.clearProperty(DocumentBlock::BookmarkBoundary);
    const auto removed = paragraph.runs.removeIf([](const Run &run) { return RevisionMark::from(run.format).isDeletion(); });
    removedDeletedText |= removed > 0;
    for (auto &run : paragraph.runs) {
        run.format.clearProperty(RevisionMark::Property);
        run.format.clearProperty(DocumentBlock::CommentIds);
        run.format.clearProperty(DocumentBlock::BookmarkBoundary);
        run.format = Reference::textFormat(run.format);
    }
}

void clearClipboardAnnotations(Story &story, bool &removedDeletedText)
{
    for (auto &block : story.blocks) {
        if (auto *paragraph = std::get_if<Paragraph>(&block)) {
            clearClipboardAnnotations(*paragraph, removedDeletedText);
        } else if (auto *table = std::get_if<std::shared_ptr<const Table>>(&block)) {
            auto copied = std::make_shared<Table>(**table);
            for (auto &row : copied->rows)
                for (auto &cell : row.cells)
                    clearClipboardAnnotations(cell.content, removedDeletedText);
            *table = std::move(copied);
        }
    }
}

}

std::optional<Story> captureBody(const QTextDocument &document, const QList<Table> &previews, const QString &partName)
{
    const auto *root = document.rootFrame();
    return captureStory(root->begin(), root->end(), StoryKind::Body, previews, partName);
}

Story captureSelection(const QTextDocument &document, int first, int last, const QTextTable *table, QRect cells,
                       bool &removedDeletedText)
{
    Story story;
    if (table && !cells.isEmpty()) {
        if (auto captured = captureTable(*table, {}, {}, cells))
            story.blocks.append(std::move(captured));
    } else {
        const auto *root = document.rootFrame();
        captureFragmentBlocks(story, root->begin(), root->end(), first, last);
    }
    clearClipboardAnnotations(story, removedDeletedText);
    return story;
}

void populateFragment(QTextDocument &document, const Story &story)
{
    QTextCursor cursor(&document);
    QList<Table> previews;
    appendStory(cursor, story, previews);
}

}
