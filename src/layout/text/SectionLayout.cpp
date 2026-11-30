#include "layout/DocumentLayout.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "layout/table/TableLayout.h"
#include "model/table/CellBorders.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QTextFrame>
#include <QTextLayout>
#include <QtMath>
#include <utility>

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
    document->rootFrame()->setFrameFormat(frame);

    QTextCursor cursor(document.get());
    cursor.beginEditBlock();
    bool newBlock = true;
    const qreal width = section.paper.width() - section.margins.left() - section.margins.right();
    const qreal height = section.paper.height() - section.margins.top() - section.margins.bottom();
    TableLayout tableLayout(m_geometry);
    const QFont defaultFont = m_body.defaultFont();
    const qreal em = QFontMetricsF(defaultFont, &m_device).height();
    group.availableSize = QSizeF(width, height - em);
    group.canPaintLines = !m_showEditingMarks;
    const auto appendText = [&](QTextCursor &cursor, const QTextBlock &block, const QTextBlockFormat &blockFormat,
                                qreal cellWidth = 0) {
        group.appendParagraph(appendProjectedParagraph(cursor, block, blockFormat, group.availableSize, cellWidth));
        const auto &mapping = group.paragraphs.back();
        group.hasFloatingPictures |= mapping.hasFloatingPictures;
        group.canPaintLines &= mapping.canPaintLines;
    };
    const auto appendTable = [&](const auto &appendTable, QTextCursor &cursor, const QTextTable &source, qreal width) -> void {
        QList<QTextTableCell> diagonalCells;
        auto *projected = tableLayout.appendEditable(cursor, source, width, em,
                [&](QTextCursor &text, const QTextTableCell &from, const QTextTableCell &to, qreal textWidth) {
                    const auto cellFormat = from.format().toTableCellFormat();
                    if (CellBorders::pen(cellFormat, 4).style() != Qt::NoPen || CellBorders::pen(cellFormat, 5).style() != Qt::NoPen)
                        diagonalCells.append(to);
                    bool reuseBlock = true;
                    for (auto it = from.begin(); !it.atEnd(); ++it) {
                        if (const auto *nested = qobject_cast<QTextTable *>(it.currentFrame())) {
                            appendTable(appendTable, text, *nested, textWidth);
                            reuseBlock = true;
                            continue;
                        }
                        const auto cellBlock = it.currentBlock();
                        if (!cellBlock.isValid())
                            continue;
                        auto format = displayBlockFormat(cellBlock);
                        const qreal indent = qMax(0.0, format.leftMargin()) + qMax(0.0, format.rightMargin())
                            + qAbs(format.textIndent());
                        const qreal availableIndent = qMax(0.0, textWidth - em);
                        if (indent > availableIndent) {
                            const qreal ratio = availableIndent / indent;
                            format.setLeftMargin(format.leftMargin() * ratio);
                            format.setRightMargin(format.rightMargin() * ratio);
                            format.setTextIndent(format.textIndent() * ratio);
                        }
                        if (reuseBlock) {
                            text.setBlockFormat(m_geometry.paragraph(format));
                            text.setCharFormat(cellBlock.charFormat());
                        } else {
                            text.insertBlock(m_geometry.paragraph(format), cellBlock.charFormat());
                        }
                        reuseBlock = false;
                        appendText(text, cellBlock, format, textWidth - qMin(indent, availableIndent));
                    }
                });
        group.editableTables.append({source.firstPosition(), projected, width});
        for (const auto &cell : diagonalCells)
            group.diagonalCells.append({projected, cell});
    };
    for (auto block = m_body.findBlock(group.start); block.isValid() && block.position() < group.end;) {
        if (const auto *source = QTextCursor(block).currentTable()) {
            group.canPaintLines = false;
            appendTable(appendTable, cursor, *source, width);
            block = m_body.findBlock(source->lastPosition() + 1);
            newBlock = true;
            continue;
        }
        const auto index = block.blockFormat().property(DocumentBlock::TableIndex);
        if (index.isValid() && index.toInt() >= 0 && index.toInt() < m_tables.size()) {
            group.canPaintLines = false;
            auto *table = tableLayout.appendPreview(cursor, m_tables.at(index.toInt()), width, height);
            group.appendParagraph({block.position(), block.length(), {}, table});
            cursor.setPosition(table->lastPosition() + 1);
            block = block.next();
            newBlock = true;
            continue;
        }
        const auto blockFormat = displayBlockFormat(block);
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
    if (!previous || previous->table || change.position + change.removed >= previous->source + previous->length + priorShift)
        return {};
    const int sourceShift = change.added - change.removed;
    const auto source = m_body.findBlock(previous->source);
    if (!source.isValid() || source.position() != previous->source || source.length() != previous->length + priorShift + sourceShift
        || source.blockFormatIndex() != previous->blockFormatIndex || source.charFormatIndex() != previous->charFormatIndex
        || DocumentBlock::isProtected(source))
        return {};
    return ParagraphEdit{previous, source, sourceShift};
}

std::optional<DocumentLayout::ProjectionUpdate> DocumentLayout::updateProjectedParagraph(LayoutGroup &group) const
{
    if (group.hasWrappingPictures)
        return {};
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
    // A floating object can change the available width in other paragraphs.
    for (auto item = source.begin(); !item.atEnd(); ++item) {
        const auto drawing = PictureObject::fromFormat(item.fragment().charFormat());
        if (drawing && drawing->anchor && !drawing->hidden)
            return {};
    }

    const auto index = group.paragraphAt(previous->source);
    const int oldLength = target.length();
    QTextCursor edit(target);
    auto *layout = document.documentLayout();
    const auto *table = edit.currentTable();
    if (table && table->cellAt(edit).format().doubleProperty(TableCellMinimumHeight) > 0)
        return {};
    const bool canReusePages = !table;
    const auto following = target.next();
    const auto oldBounds = canReusePages ? layout->blockBoundingRect(target) : QRectF();
    const auto oldFollowing = canReusePages && following.isValid() ? layout->blockBoundingRect(following) : QRectF();
    const auto format = displayBlockFormat(source);
    next.insertions.clear();
    edit.beginEditBlock();
    edit.setPosition(target.position() + oldLength - 1, QTextCursor::KeepAnchor);
    edit.removeSelectedText();
    appendProjectedText(edit, source, format, next, group.availableSize, next.cellWidth);
    edit.endEditBlock();
    // An unchanged line footprint keeps the downstream pagination and table
    // geometry valid. Avoid forcing Qt to count and lay out every page again.
    const auto bounds = canReusePages ? layout->blockBoundingRect(target) : QRectF();
    const bool samePageGeometry = canReusePages && oldBounds.top() == bounds.top() && oldBounds.bottom() == bounds.bottom()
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
    if (!group.layout || group.hasWrappingPictures || !m_textChange)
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
    if (first->table || last->table)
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
    const bool inTable = QTextCursor(source).currentTable();
    const qreal cellWidth = first->cellWidth;
    const auto format = displayBlockFormat(source);
    const auto tailFormat = split ? displayBlockFormat(sourceTail) : format;
    const auto indented = [](const QTextBlockFormat &paragraph) {
        return paragraph.leftMargin() > 0 || paragraph.rightMargin() > 0 || paragraph.textIndent() != 0;
    };
    if (inTable != (QTextCursor(target).currentTable() != nullptr) || !sameCell(source, sourceTail) || !sameCell(target, tail)
        || (inTable && (cellWidth <= 0 || cellWidth != last->cellWidth || indented(format) || indented(tailFormat))))
        return false;
    if (const auto *table = QTextCursor(target).currentTable();
        table && table->cellAt(target.position()).format().doubleProperty(TableCellMinimumHeight) > 0)
        return false;

    const int oldProjectedEnd = tail.position() + tail.length() - 1;
    if (!group.linesByPage.isEmpty()) {
        auto &document = *group.layout;
        const auto top = document.documentLayout()->blockBoundingRect(target).top();
        group.invalidateLinesFrom(qFloor(top / document.pageSize().height()));
    }
    shiftSourcePositions(groupIndex, last->source, shift);
    m_pageParagraph.reset();

    // Reuse every paragraph outside the split or join, including the Qt
    // blocks and their character formats. The document repaginates from here.
    QTextCursor cursor(target);
    cursor.beginEditBlock();
    cursor.setPosition(oldProjectedEnd, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.setBlockFormat(m_geometry.paragraph(format));
    cursor.setBlockCharFormat(source.charFormat());
    *first = appendProjectedParagraph(cursor, source, format, group.availableSize, cellWidth);
    group.canPaintLines &= first->canPaintLines;
    if (split) {
        cursor.insertBlock(m_geometry.paragraph(tailFormat), sourceTail.charFormat());
        const auto inserted = group.paragraphs.insert(std::next(first),
            appendProjectedParagraph(cursor, sourceTail, tailFormat, group.availableSize, cellWidth));
        group.paragraphIndex.insert(index + 1, inserted);
        group.canPaintLines &= inserted->canPaintLines;
    } else {
        group.paragraphs.erase(last);
        group.paragraphIndex.removeAt(tailIndex);
    }
    cursor.endEditBlock();

    return true;
}
