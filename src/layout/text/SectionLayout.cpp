#include "layout/DocumentLayout.h"
#include "model/reference/References.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/DocumentBlock.h"
#include "layout/table/TableLayout.h"
#include "layout/table/TableWidths.h"
#include "model/table/CellBorders.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QTextFrame>
#include <QTextLayout>
#include <QtMath>
#include <utility>

namespace {

struct CellParagraph
{
    QTextBlockFormat format;
    qreal width;
};

CellParagraph fitCellParagraph(QTextBlockFormat format, qreal textWidth, qreal em)
{
    const qreal indent = qMax(0.0, format.leftMargin()) + qMax(0.0, format.rightMargin())
        + qAbs(format.textIndent());
    const qreal availableIndent = qMax(0.0, textWidth - em);
    if (indent > availableIndent) {
        const qreal ratio = availableIndent / indent;
        format.setLeftMargin(format.leftMargin() * ratio);
        format.setRightMargin(format.rightMargin() * ratio);
        format.setTextIndent(format.textIndent() * ratio);
    }
    return {format, textWidth - qMin(indent, availableIndent)};
}

}

QTextTable *DocumentLayout::appendLayoutTable(QTextCursor &cursor, const QTextTable &source,
                                             LayoutGroup &group, qreal width, qreal em, int sourceOrigin,
                                             qreal sideMargin) const
{
    QList<QTextTableCell> diagonalCells;
    bool hasVerticalMerge = false;
    const auto format = source.format();
    const auto sourceTable = format.property(DocumentAdapter::SourceTable);
    const bool preserveFixedWidth = sourceTable.isValid() && sourceTable.toInt() >= 0
        && !format.hasProperty(TableFloatingPlacement) && TableWidths::isCenteredFixed(format)
        && source.parentFrame() == source.document()->rootFrame();
    TableLayout tableLayout(m_geometry);
    auto *projected = tableLayout.appendEditable(cursor, source, width, em,
        [&](QTextCursor &text, const QTextTableCell &from, const QTextTableCell &to, qreal textWidth) {
            hasVerticalMerge |= from.rowSpan() > 1;
            const auto cellFormat = from.format().toTableCellFormat();
            if (CellBorders::pen(cellFormat, 4).style() != Qt::NoPen || CellBorders::pen(cellFormat, 5).style() != Qt::NoPen)
                diagonalCells.append(to);
            bool reuseBlock = true;
            for (auto it = from.begin(); !it.atEnd(); ++it) {
                if (const auto *nested = qobject_cast<QTextTable *>(it.currentFrame())) {
                    appendLayoutTable(text, *nested, group, textWidth, em, sourceOrigin);
                    reuseBlock = true;
                    continue;
                }
                const auto cellBlock = it.currentBlock();
                if (!cellBlock.isValid())
                    continue;
                const auto [format, cellWidth] = fitCellParagraph(displayBlockFormat(cellBlock), textWidth, em);
                if (reuseBlock) {
                    text.setBlockFormat(m_geometry.paragraph(format));
                    text.setCharFormat(cellBlock.charFormat());
                } else {
                    text.insertBlock(m_geometry.paragraph(format), cellBlock.charFormat());
                }
                reuseBlock = false;
                auto mapping = appendProjectedParagraph(text, cellBlock, format, group.availableSize, cellWidth);
                mapping.source -= sourceOrigin;
                group.hasFloatingPictures |= mapping.hasFloatingPictures;
                group.appendParagraph(std::move(mapping));
            }
        }, preserveFixedWidth ? sideMargin : 0);
    group.editableTables.append({source.firstPosition() - sourceOrigin, projected, width,
                                 hasVerticalMerge, preserveFixedWidth});
    for (const auto &cell : diagonalCells)
        group.diagonalCells.append({projected, cell});
    return projected;
}

void DocumentLayout::createSectionLayout(const PageSection &section, LayoutGroup &group) const
{
    auto document = std::make_unique<QTextDocument>();
    document->setUndoRedoEnabled(false);
    document->setLayoutEnabled(false);
    document->setDefaultFont(m_body.defaultFont());
    auto textOption = m_body.defaultTextOption();
    if (m_showEditingMarks)
        textOption.setFlags(textOption.flags() | QTextOption::ShowTabsAndSpaces | QTextOption::ShowLineAndParagraphSeparators);
    textOption.setTabStopDistance(m_geometry.length(textOption.tabStopDistance()));
    if (!m_body.rootFrame()->childFrames().isEmpty() && textOption.wrapMode() == QTextOption::WordWrap)
        textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    document->setDefaultTextOption(textOption);
    document->setUseDesignMetrics(m_body.useDesignMetrics());
    document->setDocumentMargin(0);
    document->documentLayout()->setPaintDevice(&m_device);
    document->setPageSize(section.paper);
    auto frame = document->rootFrame()->frameFormat();
    frame.setLeftMargin(m_geometry.length(section.margins.left()));
    frame.setTopMargin(m_geometry.length(section.margins.top()));
    frame.setRightMargin(m_geometry.length(section.margins.right()));
    frame.setBottomMargin(m_geometry.length(section.margins.bottom()));
    frame.setProperty(DocumentAdapter::CharacterSpacingControl,
                      m_body.rootFrame()->frameFormat().intProperty(DocumentAdapter::CharacterSpacingControl));
    document->rootFrame()->setFrameFormat(frame);

    QTextCursor cursor(document.get());
    cursor.beginEditBlock();
    bool newBlock = true;
    const qreal width = section.paper.width() - section.margins.left() - section.margins.right();
    const qreal height = section.paper.height() - section.margins.top() - section.margins.bottom();
    const qreal sideMargin = qMin(section.margins.left(), section.margins.right());
    TableLayout tableLayout(m_geometry);
    const QFont defaultFont = m_body.defaultFont();
    const qreal em = QFontMetricsF(defaultFont, &m_device).height();
    group.availableSize = QSizeF(width, height - em);
    group.canPaintLines = !m_showEditingMarks;
    const auto appendText = [&](QTextCursor &cursor, const QTextBlock &block, const QTextBlockFormat &blockFormat,
                                qreal cellWidth = 0) {
        group.appendParagraph(appendProjectedParagraph(cursor, block, blockFormat, group.availableSize, cellWidth));
        const auto &mapping = group.paragraphs.back();
        group.hasTabLeaders |= blockFormat.boolProperty(Reference::TabLeader);
        group.hasFloatingPictures |= mapping.hasFloatingPictures;
        group.canPaintLines &= mapping.canPaintLines;
    };
    const auto appendFloating = [&](int position, int length, std::shared_ptr<const FloatingTablePreview> table) {
        QTextBlockFormat marker;
        marker.setLineHeight(0, QTextBlockFormat::FixedHeight);
        if (newBlock)
            cursor.setBlockFormat(marker);
        else
            cursor.insertBlock(marker);
        PositionMapping mapping{position, length, cursor.block()};
        mapping.floatingTable = std::move(table);
        group.appendParagraph(std::move(mapping));
        group.hasFloatingTables = true;
        newBlock = false;
    };
    for (auto block = m_body.findBlock(group.start); block.isValid() && block.position() < group.end;) {
        if (const auto *source = QTextCursor(block).currentTable()) {
            group.canPaintLines = false;
            if (auto floating = createFloatingTable(*source, *document, QSizeF(width, height), em)) {
                appendFloating(source->firstPosition(), source->lastPosition() + 1 - source->firstPosition(), std::move(floating));
            } else {
                appendLayoutTable(cursor, *source, group, width, em, 0, sideMargin);
                newBlock = true;
            }
            block = m_body.findBlock(source->lastPosition() + 1);
            continue;
        }
        const auto index = block.blockFormat().property(DocumentBlock::TableIndex);
        if (index.isValid() && index.toInt() >= 0 && index.toInt() < m_tables.size()) {
            group.canPaintLines = false;
            const auto &source = m_tables.at(index.toInt());
            if (source.placement) {
                if (auto preview = createFloatingTable(source, *document, QSizeF(width, height))) {
                    appendFloating(block.position(), block.length(), std::move(preview));
                    block = block.next();
                    continue;
                }
            }
            auto *table = tableLayout.appendPreview(cursor, source, width, height, sideMargin);
            group.appendParagraph({block.position(), block.length(), {}, table});
            cursor.setPosition(table->lastPosition() + 1);
            block = block.next();
            newBlock = true;
            continue;
        }
        const auto blockFormat = displayBlockFormat(block, width);
        if (newBlock) {
            cursor.setBlockFormat(m_geometry.paragraph(blockFormat));
            if (block.position() == group.start)
                cursor.setBlockCharFormat(block.charFormat());
            else
                cursor.setCharFormat(block.charFormat());
        } else {
            cursor.insertBlock(m_geometry.paragraph(blockFormat), block.charFormat());
        }
        newBlock = false;
        appendText(cursor, block, blockFormat);
        block = block.next();
    }
    cursor.endEditBlock();
    document->setLayoutEnabled(true);
    group.layout = std::move(document);
}

DocumentLayout::PositionMapping DocumentLayout::appendProjectedParagraph(QTextCursor &cursor, const QTextBlock &block,
    const QTextBlockFormat &format, QSizeF bodySize, qreal cellWidth) const
{
    PositionMapping mapping{block.position(), block.length(), cursor.block()};
    mapping.projectedBlockOffset = cursor.positionInBlock();
    mapping.blockFormatIndex = block.blockFormatIndex();
    mapping.charFormatIndex = block.charFormatIndex();
    mapping.cellWidth = cellWidth;
    appendProjectedText(cursor, block, format, mapping, bodySize, cellWidth);
    return mapping;
}

std::optional<DocumentLayout::ParagraphEdit> DocumentLayout::paragraphEdit(const LayoutGroup &group, int priorShift) const
{
    if (!group.layout || !m_textChange || m_sourceBlockCount != m_body.blockCount())
        return {};
    const auto change = *m_textChange;
    const auto *previous = group.mappingAt(change.position);
    if (!previous || previous->table || previous->floatingTable
        || change.position + change.removed >= previous->source + previous->length + priorShift)
        return {};
    const int sourceShift = change.added - change.removed;
    const auto source = m_body.findBlock(previous->source);
    if (!source.isValid() || source.position() != previous->source || source.length() != previous->length + priorShift + sourceShift
        || source.blockFormatIndex() != previous->blockFormatIndex || source.charFormatIndex() != previous->charFormatIndex
        || DocumentBlock::isProtected(source))
        return {};
    return ParagraphEdit{previous, source, sourceShift};
}

DocumentLayout::LayoutGroup DocumentLayout::layoutPageCell(const QTextTableCell &source,
    const QTextDocument &parent, QSizeF availableSize, qreal width) const
{
    LayoutGroup cell;
    cell.start = source.firstPosition();
    cell.end = source.lastPosition() + 1;
    cell.layout = TableLayout::createCellDocument(parent, width);
    QTextCursor cursor(cell.layout.get());
    const qreal em = QFontMetricsF(m_body.defaultFont(), &m_device).height();
    for (auto block = m_body.findBlock(cell.start); block.isValid() && block.position() < cell.end; block = block.next()) {
        const auto [format, usable] = fitCellParagraph(displayBlockFormat(block), width, em);
        if (block.position() == cell.start) {
            cursor.setBlockFormat(m_geometry.paragraph(format));
            cursor.setBlockCharFormat(block.charFormat());
        } else {
            cursor.insertBlock(m_geometry.paragraph(format), block.charFormat());
        }
        cell.appendParagraph(appendProjectedParagraph(cursor, block, format, availableSize, usable));
    }
    cell.layout->setLayoutEnabled(true);
    return cell;
}

void DocumentLayout::updateProjectedCellHeight(const QTextBlock &source, const QTextCursor &projected) const
{
    const auto *table = projected.currentTable();
    if (!table)
        return;
    const auto cell = table->cellAt(projected);
    if (cell.format().doubleProperty(TableCellMinimumHeight) <= 0)
        return;

    const auto *sourceTable = QTextCursor(source).currentTable();
    if (!sourceTable)
        return;
    const auto original = sourceTable->cellAt(source.position());
    TableLayout tableLayout(m_geometry);
    const qreal textWidth = qMax(1.0, tableLayout.cellContentWidth(*table, cell));
    tableLayout.updateEditableCellHeight(cell, original, textWidth, sourceTable->format().cellPadding());
}

std::optional<DocumentLayout::ProjectionUpdate> DocumentLayout::updateProjectedParagraph(LayoutGroup &group) const
{
    const auto input = paragraphEdit(group);
    if (!input)
        return {};
    const auto &[previous, source, sourceShift] = *input;
    auto next = *previous;
    next.length = source.length();
    auto &document = *group.layout;
    const auto target = next.projectedBlock;
    if (!target.isValid() || next.projectedBlockOffset)
        return {};
    const auto index = group.paragraphAt(previous->source);
    QTextCursor edit(target);
    auto *layout = document.documentLayout();
    const auto *table = edit.currentTable();
    const bool needsCellHeight = table && table->cellAt(edit).format().doubleProperty(TableCellMinimumHeight) > 0;
    if (previous->affectedByPictureWrap || (needsCellHeight && group.hasWrappingPictures))
        group.restorePictureFlow();
    const int oldLength = target.length();
    const bool canReusePages = !table && !previous->hasFloatingPictures && !previous->affectedByPictureWrap;
    const auto following = target.next();
    const auto oldBounds = canReusePages ? layout->blockBoundingRect(target) : QRectF();
    const auto oldFollowing = canReusePages && following.isValid() ? layout->blockBoundingRect(following) : QRectF();
    const auto format = displayBlockFormat(source, group.availableSize.width());
    const auto lineFormat = m_geometry.paragraph(format);
    next.insertions.clear();
    next.hasFloatingPictures = false;
    edit.beginEditBlock();
    edit.setPosition(target.position() + oldLength - 1, QTextCursor::KeepAnchor);
    edit.removeSelectedText();
    auto targetFormat = target.blockFormat();
    if (lineFormat.lineHeightType() != targetFormat.lineHeightType() || lineFormat.lineHeight() != targetFormat.lineHeight()
        || lineFormat.topMargin() != targetFormat.topMargin() || lineFormat.bottomMargin() != targetFormat.bottomMargin()) {
        targetFormat.setLineHeight(lineFormat.lineHeight(), lineFormat.lineHeightType());
        targetFormat.setTopMargin(lineFormat.topMargin());
        targetFormat.setBottomMargin(lineFormat.bottomMargin());
        edit.setBlockFormat(targetFormat);
    }
    appendProjectedText(edit, source, format, next, group.availableSize, next.cellWidth);
    if (needsCellHeight)
        updateProjectedCellHeight(source, edit);
    edit.endEditBlock();
    group.hasFloatingPictures |= next.hasFloatingPictures;
    // An unchanged line footprint keeps the downstream pagination and table
    // geometry valid. Avoid forcing Qt to count and lay out every page again.
    const auto bounds = canReusePages ? layout->blockBoundingRect(target) : QRectF();
    const bool samePageGeometry = canReusePages && !next.hasFloatingPictures
        && oldBounds.top() == bounds.top() && oldBounds.bottom() == bounds.bottom()
        && (!following.isValid() || oldFollowing.top() == layout->blockBoundingRect(following).top());

    *group.paragraphIndex.at(index) = std::move(next);
    group.canPaintLines &= group.paragraphIndex.at(index)->canPaintLines;
    if (!group.linesByPage.isEmpty())
        group.invalidateLinesFrom(qFloor(oldBounds.top() / document.pageSize().height()));
    return ProjectionUpdate{source.position(), sourceShift, samePageGeometry};
}

bool DocumentLayout::updateProjectedParagraphBreak(qsizetype groupIndex) const
{
    auto &group = m_groups.at(groupIndex);
    if (!group.layout || !m_textChange)
        return false;
    const auto change = *m_textChange;
    const int blockDelta = m_body.blockCount() - m_sourceBlockCount;
    const bool split = blockDelta == 1 && change.removed == 0 && change.added == 1;
    const bool join = blockDelta == -1 && change.removed == 1 && change.added == 0;
    if (!split && !join)
        return false;

    const auto index = group.paragraphAt(change.position);
    const auto tailIndex = group.paragraphAt(change.position + change.removed);
    if (index < 0 || tailIndex - index != (join ? 1 : 0))
        return false;
    const auto first = group.paragraphIndex.at(index);
    const auto last = group.paragraphIndex.at(tailIndex);
    if (first->table || last->table || first->floatingTable || last->floatingTable)
        return false;
    int lastLength = last->length;
    if (m_pageParagraph) {
        const auto &active = m_pageParagraph->mapping;
        if (m_pageParagraph->group != groupIndex || (active.source != first->source && active.source != last->source))
            return false;
        if (active.source == last->source)
            lastLength = active.length;
    }
    const int oldEnd = last->source + lastLength;
    if (change.position + change.removed >= oldEnd)
        return false;

    const auto target = first->projectedBlock;
    const auto tail = last->projectedBlock;
    if (!target.isValid() || !tail.isValid() || first->projectedBlockOffset || last->projectedBlockOffset
        || (join && target.next() != tail))
        return false;

    const auto source = m_body.findBlock(first->source);
    const auto sourceTail = split ? source.next() : source;
    const auto contextual = [](const QTextBlock &block) {
        return block.isValid() && block.blockFormat().boolProperty(DocumentBlock::ContextualSpacing);
    };
    const auto ordinary = [](const QTextBlock &block) {
        return block.isValid() && !DocumentBlock::isProtected(block) && !DocumentBlock::endsSection(block)
            && !block.textList();
    };
    const int shift = change.added - change.removed;
    if (!ordinary(source) || !ordinary(sourceTail) || !ordinary(target) || !ordinary(tail)
        || first->source != source.position() || sourceTail.position() + sourceTail.length() != oldEnd + shift
        || contextual(source.previous()) || contextual(sourceTail.next()))
        return false;

    const auto sameCell = [](const QTextBlock &firstBlock, const QTextBlock &lastBlock) {
        auto *table = QTextCursor(firstBlock).currentTable();
        if (table != QTextCursor(lastBlock).currentTable())
            return false;
        return !table || table->cellAt(firstBlock.position()) == table->cellAt(lastBlock.position());
    };
    const auto *table = QTextCursor(target).currentTable();
    if (bool(QTextCursor(source).currentTable()) != bool(table) || !sameCell(source, sourceTail) || !sameCell(target, tail))
        return false;

    const auto paragraph = [&](const QTextBlock &block) {
        const auto format = displayBlockFormat(block, table ? 0 : group.availableSize.width());
        if (!table)
            return CellParagraph{format, 0};
        const TableLayout tableLayout(m_geometry);
        const auto cell = table->cellAt(target.position());
        const qreal width = qMax(1.0, tableLayout.cellContentWidth(*table, cell));
        const qreal em = QFontMetricsF(m_body.defaultFont(), &m_device).height();
        return fitCellParagraph(format, width, em);
    };
    const auto [format, cellWidth] = paragraph(source);
    const auto [tailFormat, tailWidth] = split ? paragraph(sourceTail) : CellParagraph{format, cellWidth};

    if (!group.linesByPage.isEmpty()) {
        auto &document = *group.layout;
        const auto top = document.documentLayout()->blockBoundingRect(target).top();
        group.invalidateLinesFrom(qFloor(top / document.pageSize().height()));
    }
    shiftSourcePositions(groupIndex, last->source, shift);
    m_pageParagraph.reset();

    // Keep distant wrap repairs out of the split's edit block. Qt treats
    // everything between the first and last change in a transaction as dirty.
    group.restorePictureFlow();
    const auto numbered = [this](const QTextBlock &block) {
        const auto format = block.blockFormat();
        return m_numbering.level({format.intProperty(DocumentBlock::NumberingId),
                                  format.intProperty(DocumentBlock::NumberingLevel)}) != nullptr;
    };
    const bool renumber = numbered(source) || numbered(sourceTail) || numbered(target) || numbered(tail);
    if (!updateListLabelsAfterBreak(source.blockNumber(), split, renumber))
        return false;

    // Reuse the other Qt blocks and their character formats.
    QTextCursor cursor(target);
    cursor.beginEditBlock();
    cursor.setPosition(tail.position() + tail.length() - 1, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.setBlockFormat(m_geometry.paragraph(format));
    cursor.setBlockCharFormat(source.charFormat());
    *first = appendProjectedParagraph(cursor, source, format, group.availableSize, cellWidth);
    group.canPaintLines &= first->canPaintLines;
    if (split) {
        cursor.insertBlock(m_geometry.paragraph(tailFormat), sourceTail.charFormat());
        const auto inserted = group.paragraphs.insert(std::next(first),
            appendProjectedParagraph(cursor, sourceTail, tailFormat, group.availableSize, tailWidth));
        group.paragraphIndex.insert(index + 1, inserted);
        group.canPaintLines &= inserted->canPaintLines;
    } else {
        group.paragraphs.erase(last);
        group.paragraphIndex.removeAt(tailIndex);
    }
    if (table)
        updateProjectedCellHeight(source, cursor);
    cursor.endEditBlock();

    return true;
}
