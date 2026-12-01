#include "layout/DocumentLayout.h"
#include "editor/qt/DocumentBlock.h"
#include "layout/table/TableLayout.h"
#include "model/inline/InlineTypography.h"

#include <QAbstractTextDocumentLayout>
#include <QTextDocumentFragment>
#include <QtMath>

namespace {

bool simpleCell(const QTextTableCell &cell)
{
    if (!cell.isValid() || cell.rowSpan() != 1 || cell.columnSpan() != 1)
        return false;
    for (auto it = cell.begin(); !it.atEnd(); ++it) {
        const auto block = it.currentBlock();
        if (!block.isValid() || !block.isVisible() || block.textList() || DocumentBlock::isProtected(block)
            || DocumentBlock::endsSection(block))
            return false;
        const auto format = block.blockFormat();
        if (format.intProperty(DocumentBlock::NumberingId) || format.boolProperty(DocumentBlock::ContextualSpacing)
            || format.pageBreakPolicy() != QTextFormat::PageBreak_Auto || format.background().style() != Qt::NoBrush)
            return false;
        for (auto piece = block.begin(); !piece.atEnd(); ++piece) {
            const auto style = piece.fragment().charFormat();
            if (style.objectType() != QTextFormat::NoObject || style.background().style() != Qt::NoBrush
                || style.hasProperty(DocumentBlock::Highlight) || style.hasProperty(DocumentBlock::CommentIds)
                || style.intProperty(InlineTypography::Kind))
                return false;
        }
    }
    return true;
}

bool near(qreal a, qreal b)
{
    return qAbs(a - b) <= 1.0 / 64;
}

bool matchesCellLines(const QTextTableCell &cell, const QTextDocument &content, QPointF origin)
{
    const auto *outer = cell.firstCursorPosition().document()->documentLayout();
    const auto *inner = content.documentLayout();
    auto detached = content.begin();
    for (auto block = cell.firstCursorPosition().block(); block.isValid() && block.position() <= cell.lastPosition();
         block = block.next(), detached = detached.next()) {
        if (!detached.isValid() || detached.text() != block.text())
            return false;
        const QPointF a = outer->blockBoundingRect(block).topLeft();
        const QPointF b = inner->blockBoundingRect(detached).topLeft() + origin;
        if (!near(a.x(), b.x()) || !near(a.y(), b.y()) || block.layout()->lineCount() != detached.layout()->lineCount())
            return false;
        for (int i = 0; i < block.layout()->lineCount(); ++i) {
            const auto line = block.layout()->lineAt(i);
            const auto local = detached.layout()->lineAt(i);
            if (line.textStart() != local.textStart() || line.textLength() != local.textLength()
                || !near(line.x(), local.x()) || !near(line.y(), local.y()) || !near(line.height(), local.height()))
                return false;
        }
    }
    return !detached.isValid();
}

void replaceCellText(const QTextTableCell &cell, QTextCursor text, int end)
{
    const auto format = text.blockFormat();
    text.setPosition(end, QTextCursor::KeepAnchor);
    auto cursor = cell.firstCursorPosition();
    cursor.setPosition(cell.lastPosition(), QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.insertFragment(QTextDocumentFragment(text));
    cursor.setPosition(cell.firstPosition());
    cursor.setBlockFormat(format);
}

std::optional<qreal> cellOriginShift(const QtTextGeometry &geometry, const QTextTableCell &projected,
    const QTextTableCell &source, const QTextDocument &content, qreal width)
{
    const auto *table = projected.firstCursorPosition().currentTable();
    const auto &parent = *table->document();
    const int first = qMax(0, projected.row() - 1);
    const int end = qMin(table->rows(), projected.row() + 2);
    const int row = projected.row() - first;
    auto probe = TableLayout::createCellDocument(parent, parent.pageSize().width());
    auto format = table->format();
    format.setHeaderRowCount(0);
    QTextCursor cursor(probe.get());
    auto *copy = cursor.insertTable(end - first, table->columns(), format);
    // The adjacent rows supply the borders that compete with the edited row.
    for (int r = first; r < end; ++r) {
        for (int col = 0; col < table->columns(); ++col) {
            const auto original = table->cellAt(r, col);
            if (original.rowSpan() != 1 || original.columnSpan() != 1)
                return {};
            auto target = copy->cellAt(r - first, col);
            target.setFormat(original.format());
            if (r == projected.row())
                replaceCellText(target, original.firstCursorPosition(), original.lastPosition());
        }
    }
    probe->setLayoutEnabled(true);
    const auto *layout = probe->documentLayout();
    const auto *outer = parent.documentLayout();
    const auto cell = copy->cellAt(row, projected.column());
    const auto before = layout->blockBoundingRect(cell.firstCursorPosition().block());
    const auto offset = outer->blockBoundingRect(projected.firstCursorPosition().block()).topLeft() - before.topLeft();
    for (int col = 0; col < table->columns(); ++col) {
        const auto original = table->cellAt(projected.row(), col);
        const auto target = copy->cellAt(row, col);
        const auto a = outer->blockBoundingRect(original.firstCursorPosition().block());
        const auto b = layout->blockBoundingRect(target.firstCursorPosition().block()).translated(offset);
        if (!near(a.left(), b.left()) || !near(a.top(), b.top()) || !near(a.width(), b.width())
            || !near(outer->blockBoundingRect(original.lastCursorPosition().block()).bottom(),
                     layout->blockBoundingRect(target.lastCursorPosition().block()).bottom() + offset.y()))
            return {};
    }
    const auto size = layout->frameBoundingRect(copy).size();
    cursor.beginEditBlock();
    replaceCellText(cell, QTextCursor(content.begin()), content.characterCount() - 1);
    const auto padding = source.firstCursorPosition().currentTable()->format().cellPadding();
    TableLayout(geometry).updateEditableCellHeight(cell, source, width, padding);
    cursor.endEditBlock();
    if (layout->frameBoundingRect(copy).size() != size)
        return {};
    const auto after = layout->blockBoundingRect(cell.firstCursorPosition().block()).topLeft();
    const auto inner = content.documentLayout()->blockBoundingRect(content.begin()).topLeft();
    if (!matchesCellLines(cell, content, after - inner))
        return {};
    return after.y() - before.top();
}

}

auto DocumentLayout::pageCellAt(int position) const -> const PageCell *
{
    return m_pageCell && position >= m_pageCell->content.start && position < m_pageCell->content.end
        ? &*m_pageCell : nullptr;
}

DocumentLayout::CursorLocation DocumentLayout::PageCell::caret(int position) const
{
    const int projected = content.project(position);
    const auto &document = *content.layout;
    const auto block = document.findBlock(projected);
    if (!block.isValid())
        return {page, {}};
    const auto line = block.layout()->lineForTextPosition(projected - block.position());
    if (!line.isValid())
        return {page, {}};
    const auto origin = document.documentLayout()->blockBoundingRect(block).topLeft() + bounds.topLeft();
    return {page, QRectF(origin.x() + line.cursorToX(projected - block.position()),
                         origin.y() + line.y(), 1.5, line.rect().height())};
}

int DocumentLayout::PageCell::sourcePosition(QPointF point) const
{
    const int hit = content.layout->documentLayout()->hitTest(point - bounds.topLeft(), Qt::FuzzyHit);
    return hit < 0 ? content.end - 1 : qBound(content.start, content.sourcePosition(hit), content.end - 1);
}

std::optional<DocumentLayout::PageCell> DocumentLayout::beginPageCell(qsizetype groupIndex,
    const QTextTableCell &source, const QTextTableCell &projected, int oldEnd) const
{
    const auto &group = m_groups.at(groupIndex);
    const auto *table = projected.firstCursorPosition().currentTable();
    if (projected.row() < table->format().headerRowCount() || table->parentFrame() != group.layout->rootFrame())
        return {};
    const auto projectedFormat = projected.format().toTableCellFormat();
    const auto alignment = projectedFormat.verticalAlignment();
    if (alignment != QTextCharFormat::AlignNormal && alignment != QTextCharFormat::AlignTop
        && alignment != QTextCharFormat::AlignMiddle && alignment != QTextCharFormat::AlignBottom)
        return {};
    const qreal width = TableLayout(m_geometry).cellContentWidth(*table, projected);
    if (width <= 0)
        return {};

    const auto first = group.paragraphAt(source.firstPosition());
    const auto last = group.paragraphAt(oldEnd - 1);
    if (first < 0 || last < first || group.paragraphIndex.at(first)->source != source.firstPosition())
        return {};
    for (auto i = first; i <= last; ++i) {
        const auto &mapping = *group.paragraphIndex.at(i);
        if (mapping.projectedBlockOffset || mapping.affectedByPictureWrap)
            return {};
    }
    if (group.paragraphIndex.at(first)->projectedBlock != projected.firstCursorPosition().block()
        || group.paragraphIndex.at(last)->projectedBlock != projected.lastCursorPosition().block())
        return {};

    auto old = TableLayout::copyEditableCell(projected, *group.layout, width);
    auto *outer = group.layout->documentLayout();
    auto *inner = old->documentLayout();
    const auto firstBlock = projected.firstCursorPosition().block();
    const auto oldOrigin = outer->blockBoundingRect(firstBlock).topLeft();
    const auto origin = oldOrigin - inner->blockBoundingRect(old->begin()).topLeft();
    const qreal paperHeight = group.layout->pageSize().height();
    const int localPage = qFloor((oldOrigin.y() + .01) / paperHeight);
    if (localPage < 0 || localPage >= group.pageCount)
        return {};
    const int pageIndex = group.firstPage + localPage;
    const auto &page = m_pages.at(pageIndex);
    const auto body = page.body.translated(-page.horizontalShift, localPage * paperHeight);
    const qreal originalHeight = old->size().height();
    qreal roomOnPreviousPage = 0;
    if (localPage > 0 && projected.row() > 0) {
        // A row at a page boundary can send its first line back to the
        // previous page even when the height of the whole row stays fixed.
        const int previousRow = projected.row() - 1;
        const auto previous = table->cellAt(previousRow, projected.column());
        if (outer->blockBoundingRect(previous.firstCursorPosition().block()).top() < body.top() - .01) {
            const auto previousPage = m_pages.at(pageIndex - 1).body.translated(0, (localPage - 1) * paperHeight);
            qreal occupied = previousPage.top();
            for (int col = 0; col < table->columns();) {
                const auto cell = table->cellAt(previousRow, col);
                if (cell.rowSpan() != 1)
                    return {};
                col += cell.columnSpan();
                const auto last = outer->blockBoundingRect(cell.lastCursorPosition().block());
                if (last.top() < previousPage.top() || last.bottom() > previousPage.bottom())
                    return {};
                const auto format = cell.format().toTableCellFormat();
                const qreal padding = format.hasProperty(QTextFormat::TableCellBottomPadding)
                    ? format.bottomPadding() : table->format().cellPadding();
                occupied = qMax(occupied, last.bottom() + m_geometry.documentLength(padding));
            }
            if (occupied > previousPage.bottom() + 1.0)
                return {};
            roomOnPreviousPage = previousPage.bottom() - occupied + 1.0;
        }
    }
    if (origin.y() < body.top() - .01 || origin.y() + originalHeight > body.bottom() + .01)
        return {};

    // Validate the independent layout against Qt's actual cell before using
    // its coordinates. This also rejects cells whose lines span a page break.
    if (!matchesCellLines(projected, *old, origin))
        return {};
    for (int col = 0; col < table->columns(); ++col) {
        const auto cell = table->cellAt(projected.row(), col);
        if (cell.rowSpan() != 1
            || outer->blockBoundingRect(cell.firstCursorPosition().block()).top() < body.top() - .01
            || outer->blockBoundingRect(cell.lastCursorPosition().block()).bottom() > body.bottom() + .01)
            return {};
    }
    const auto originOnPage = origin + QPointF(page.horizontalShift, -localPage * paperHeight);
    return PageCell{{}, projected, groupIndex, first, last, m_sourceBlockCount, pageIndex, originOnPage,
                    QRectF(originOnPage, QSizeF(width, originalHeight)), originalHeight, roomOnPreviousPage};
}

DocumentLayout::CellUpdate DocumentLayout::updatePageCell(qsizetype groupIndex) const
{
    const auto &group = m_groups.at(groupIndex);
    if (!group.layout || (m_pageCell && m_pageCell->group != groupIndex))
        return CellUpdate::None;
    const auto change = *m_textChange;
    const int delta = change.added - change.removed;
    QTextCursor sourceCursor(&m_body);
    sourceCursor.setPosition(change.position);
    const auto *table = sourceCursor.currentTable();
    if (!table)
        return CellUpdate::None;
    const auto source = table->cellAt(sourceCursor);
    if (!simpleCell(source))
        return CellUpdate::None;
    const int oldEnd = source.lastPosition() + 1 - delta;
    if (change.position < source.firstPosition() || change.position + change.removed >= oldEnd)
        return CellUpdate::None;

    std::optional<PageCell> candidate;
    if (m_pageCell) {
        if (source.firstPosition() != m_pageCell->content.start || oldEnd != m_pageCell->content.end)
            return CellUpdate::None;
    } else {
        const auto *mapping = group.mappingAt(source.firstPosition());
        if (!mapping || mapping->source != source.firstPosition() || !mapping->projectedBlock.isValid())
            return CellUpdate::None;
        QTextCursor projectedCursor(mapping->projectedBlock);
        const auto *parent = projectedCursor.currentTable();
        if (!parent)
            return CellUpdate::None;
        const auto projected = parent->cellAt(projectedCursor);
        if (!simpleCell(projected))
            return CellUpdate::None;
        if (m_pageParagraph && (m_pageParagraph->group != groupIndex
            || m_pageParagraph->mapping.source < source.firstPosition() || m_pageParagraph->mapping.source >= oldEnd))
            return CellUpdate::None;
        candidate = beginPageCell(groupIndex, source, projected, oldEnd);
        if (!candidate)
            return CellUpdate::None;
    }

    auto &active = candidate ? *candidate : *m_pageCell;
    auto content = layoutPageCell(source, *group.layout, group.availableSize, active.bounds.width());
    const qreal naturalHeight = content.layout->size().height();
    const auto firstLine = content.layout->begin().layout()->lineAt(0);
    std::optional<qreal> shift = 0;
    if (naturalHeight != active.originalHeight)
        shift = cellOriginShift(m_geometry, active.projected, source, *content.layout, active.bounds.width());
    const qreal top = active.originalOrigin.y() + shift.value_or(0);
    const auto &body = m_pages.at(active.page).body;
    const bool reflow = !firstLine.isValid() || firstLine.height() <= active.roomOnPreviousPage || !shift
        || top < body.top() - .01 || top + naturalHeight > body.bottom() + .01;
    if (reflow && !m_pageCell)
        return CellUpdate::None;
    const int last = group.paragraphIndex.at(active.lastMapping)->source;
    shiftSourcePositions(groupIndex, last, delta);
    const int oldCount = m_pageCell ? active.sourceBlockCount : m_sourceBlockCount;
    shiftListLabelBlockNumbers(m_body.findBlock(content.start).blockNumber(), m_body.blockCount() - oldCount);
    active.bounds.moveTop(top);
    active.bounds.setHeight(naturalHeight);
    active.content = std::move(content);
    active.sourceBlockCount = m_body.blockCount();
    if (candidate)
        m_pageCell = std::move(candidate);
    m_pageParagraph.reset();
    return reflow ? CellUpdate::Reflow : CellUpdate::SameGeometry;
}

void DocumentLayout::commitPageCell(bool reflow) const
{
    auto active = std::move(*m_pageCell);
    m_pageCell.reset();
    auto &group = m_groups.at(active.group);
    auto first = group.paragraphIndex.at(active.firstMapping);
    const auto after = std::next(group.paragraphIndex.at(active.lastMapping));
    QTextCursor cursor = active.projected.firstCursorPosition();
    cursor.beginEditBlock();
    cursor.setPosition(active.projected.lastPosition(), QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    group.paragraphs.erase(first, after);
    const auto count = active.lastMapping - active.firstMapping + 1;
    group.paragraphIndex.remove(active.firstMapping, count);

    bool reuse = true;
    auto index = active.firstMapping;
    for (auto &mapping : active.content.paragraphs) {
        const auto block = mapping.projectedBlock;
        if (reuse) {
            cursor.setBlockFormat(block.blockFormat());
            cursor.setCharFormat(block.charFormat());
            reuse = false;
        } else {
            cursor.insertBlock(block.blockFormat(), block.charFormat());
        }
        mapping.projectedBlock = cursor.block();
        for (auto item = block.begin(); !item.atEnd(); ++item)
            cursor.insertText(item.fragment().text(), item.fragment().charFormat());
        group.paragraphIndex.insert(index++, group.paragraphs.insert(after, std::move(mapping)));
    }

    // Minimum row heights are reproduced by padding in the projection.
    if (reflow || active.content.layout->size().height() != active.originalHeight)
        updateProjectedCellHeight(m_body.findBlock(active.content.start), cursor);
    cursor.endEditBlock();
    m_sourceBlockCount = active.sourceBlockCount;
}
