#include "layout/DocumentLayout.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "layout/drawing/PictureGeometry.h"

#include <QAbstractTextDocumentLayout>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <iterator>
#include <limits>

qsizetype DocumentLayout::LayoutGroup::paragraphAt(int position) const
{
    const auto after = std::upper_bound(paragraphIndex.begin(), paragraphIndex.end(), position,
                                        [](int value, const auto &entry) { return value < entry->source; });
    return after - paragraphIndex.begin() - 1;
}

const DocumentLayout::PositionMapping *DocumentLayout::LayoutGroup::mappingAt(int position) const
{
    const auto index = paragraphAt(position);
    return index < 0 ? nullptr : &*paragraphIndex.at(index);
}

void DocumentLayout::LayoutGroup::appendParagraph(PositionMapping mapping)
{
    paragraphIndex.append(paragraphs.insert(paragraphs.end(), std::move(mapping)));
}

int DocumentLayout::PositionMapping::projectedOffset(int offset) const
{
    const auto after = std::upper_bound(insertions.begin(), insertions.end(), offset,
                                        [](int value, const InsertedCharacter &space) { return value < space.source; });
    return offset + int(after - insertions.begin());
}

int DocumentLayout::PositionMapping::sourceOffset(int offset) const
{
    const auto after = std::lower_bound(insertions.begin(), insertions.end(), offset,
                                        [](const InsertedCharacter &space, int value) { return space.projected < value; });
    return qMin(offset - int(after - insertions.begin()), length - 1);
}

int DocumentLayout::LayoutGroup::project(int position) const
{
    const auto *mapping = mappingAt(position);
    if (!mapping)
        return position - start;
    return mapping->projectedPosition() + (mapping->table || mapping->floatingTable
        ? 0 : mapping->projectedOffset(position - mapping->source));
}

int DocumentLayout::LayoutGroup::sourcePosition(int position) const
{
    const auto after = std::upper_bound(paragraphIndex.begin(), paragraphIndex.end(), position,
                                        [](int value, const auto &entry) { return value < entry->projectedPosition(); });
    if (after == paragraphIndex.begin())
        return qMax(start, position + start);
    const auto &mapping = **std::prev(after);
    return mapping.source + (mapping.table ? 0 : mapping.sourceOffset(position - mapping.projectedPosition()));
}

const DocumentLayout::LayoutGroup &DocumentLayout::groupAtPosition(int position) const
{
    const auto after = std::upper_bound(m_groups.begin(), m_groups.end(), position,
                                        [](int pos, const LayoutGroup &group) { return pos < group.start; });
    return *std::prev(after);
}

Line DocumentLayout::describeLine(const LayoutGroup &group, const QTextBlock &block, const QTextLine &line,
                                  const QPointF &blockOrigin, const PlacedTable *floating) const
{
    const auto &document = group.document(m_body);
    const int sourceOrigin = floating ? floating->position : 0;
    const auto toSource = [&](int offset) {
        return sourceOrigin + group.sourcePosition(block.position() + qBound(0, offset, block.length() - 1));
    };
    Line result;
    result.paragraphPosition = toSource(0);
    result.startPosition = toSource(line.isValid() ? line.textStart() : 0);
    result.endPosition = toSource(line.isValid() ? line.textStart() + line.textLength() : 0);
    result.indexInParagraph = line.isValid() ? line.lineNumber() : 0;
    result.lastInParagraph = result.indexInParagraph + 1 >= block.layout()->lineCount();
    result.textWidth = line.isValid() ? line.naturalTextWidth() : 0;

    const QRectF box = line.isValid() ? line.rect().translated(blockOrigin)
                                     : QRectF(blockOrigin, QSizeF(0, 16));
    if (floating) {
        result.pageIndex = floating->page;
        result.box = box.translated(floating->origin());
        result.baseline = result.box.top() + (line.isValid() ? line.ascent() : 0);
        return result;
    }
    const qreal height = document.pageSize().height();
    const int localPage = qBound(0, qFloor((box.top() + 0.01) / height), group.pageCount - 1);
    result.pageIndex = group.firstPage + localPage;
    result.box = box.translated(m_pages.at(result.pageIndex).horizontalShift, -localPage * height);
    result.baseline = result.box.top() + (line.isValid() ? line.ascent() : 0);
    return result;
}

QList<Line> DocumentLayout::linesForParagraph(int position) const
{
    ensurePreedit();
    if (m_groups.empty() || position < 0 || position >= m_body.characterCount())
        return {};
    const auto *cell = pageCellAt(position);
    const auto *floating = floatingTableAt(position);
    if (floating && !floating->preview->editable())
        return {};
    const auto &group = floating ? floating->preview->content : cell ? cell->content : groupAtPosition(position);
    const int source = floating ? position - floating->position : position;
    const auto *mapping = group.mappingAt(source);
    if (mapping && (mapping->table || mapping->floatingTable))
        return {};
    const auto *paragraph = m_preeditParagraph && m_preeditParagraph->mapping.source == m_body.findBlock(position).position()
        ? &*m_preeditParagraph : pageParagraphAt(position);
    if (paragraph) {
        QList<Line> lines;
        const auto &layout = *paragraph->layout;
        lines.reserve(layout.lineCount());
        for (int index = 0; index < layout.lineCount(); ++index) {
            const auto line = layout.lineAt(index);
            const int start = paragraph->mapping.source;
            const auto box = line.rect().translated(paragraph->origin);
            Line result;
            result.paragraphPosition = start;
            result.startPosition = start + paragraph->sourceOffset(line.textStart());
            result.endPosition = start + paragraph->sourceOffset(line.textStart() + line.textLength());
            result.indexInParagraph = index;
            result.lastInParagraph = index + 1 == layout.lineCount();
            result.pageIndex = paragraph->page;
            result.box = box;
            result.baseline = box.top() + line.ascent();
            result.textWidth = line.naturalTextWidth();
            lines.append(result);
        }
        return lines;
    }
    const auto &document = group.document(m_body);
    const auto block = document.findBlock(group.project(source));
    if (!block.isValid())
        return {};
    const QPointF origin = document.documentLayout()->blockBoundingRect(block).topLeft();
    const auto *layout = block.layout();
    QList<Line> lines;
    lines.reserve(layout->lineCount());
    for (int index = 0; index < layout->lineCount(); ++index) {
        const auto line = layout->lineAt(index);
        if (!cell) {
            lines.append(describeLine(group, block, line, origin, floating));
            continue;
        }
        Line result;
        result.paragraphPosition = mapping->source;
        result.startPosition = group.sourcePosition(block.position() + line.textStart());
        result.endPosition = group.sourcePosition(block.position() + qMin(line.textStart() + line.textLength(), block.length() - 1));
        result.indexInParagraph = index;
        result.lastInParagraph = index + 1 == layout->lineCount();
        result.pageIndex = cell->page;
        result.box = line.rect().translated(cell->bounds.topLeft() + origin);
        result.baseline = result.box.top() + line.ascent();
        result.textWidth = line.naturalTextWidth();
        lines.append(result);
    }
    return lines;
}

DocumentLayout::CursorLocation DocumentLayout::locateCursor(int position, int preeditOffset) const
{
    ensurePreedit();
    if (m_preedit && position == m_preedit->block.position() + m_preedit->offset && m_preeditPreview) {
        const auto &preview = *m_preeditPreview;
        const int offset = qBound(0, preeditOffset, int(m_preedit->text.size()));
        const auto line = preview.layout->lineForTextPosition(offset);
        if (line.isValid()) {
            const auto origin = preview.rect.topLeft() + QPointF(PreeditPreview::Padding, PreeditPreview::Padding);
            return {preview.page, QRectF(origin.x() + line.cursorToX(offset),
                origin.y() + line.y(), 1.5, line.rect().height())};
        }
    }
    if (m_preeditParagraph) {
        const auto &mapping = m_preeditParagraph->mapping;
        if (position >= mapping.source && position < mapping.source + mapping.length) {
            const auto caret = m_preeditParagraph->caret(position, preeditOffset);
            if (!caret.rect.isEmpty())
                return caret;
        }
    }
    return locateCommittedCursor(position);
}

DocumentLayout::CursorLocation DocumentLayout::locateCommittedCursor(int position) const
{
    if (m_groups.empty() || position < 0 || position >= m_body.characterCount())
        return {};
    if (const auto *cell = pageCellAt(position))
        return cell->caret(position);
    if (const auto *paragraph = pageParagraphAt(position)) {
        const auto caret = paragraph->caret(position);
        if (!caret.rect.isEmpty())
            return caret;
    }
    const auto *floating = floatingTableAt(position);
    if (floating && !floating->preview->editable())
        return {floating->page, QRectF(floating->rect.topLeft(), QSizeF(1.5, floating->rect.height()))};
    const auto &group = floating ? floating->preview->content : groupAtPosition(position);
    const auto &document = group.document(m_body);
    const int localPosition = group.project(floating ? position - floating->position : position);
    const auto block = document.findBlock(localPosition);
    if (!block.isValid())
        return {group.firstPage, {}};
    const auto origin = document.documentLayout()->blockBoundingRect(block).topLeft();
    const int offset = localPosition - block.position();
    const auto textLine = block.layout()->lineForTextPosition(offset);
    const auto line = describeLine(group, block, textLine, origin, floating);
    const qreal x = textLine.isValid() ? line.box.left() + textLine.cursorToX(offset) - textLine.x()
                                       : line.box.left();
    return {line.pageIndex, QRectF(x, line.box.top(), 1.5, line.box.height())};
}

DocumentLayout::CursorLocation DocumentLayout::locateInlinePicture(int position) const
{
    ensurePages();
    if (m_groups.empty() || position < 0 || m_body.characterAt(position) != QChar::ObjectReplacementCharacter)
        return {};
    const auto *floating = floatingTableAt(position);
    if (floating && !floating->preview->editable())
        return {};
    const auto &group = floating ? floating->preview->content : groupAtPosition(position);
    auto &document = group.document(m_body);
    const int projected = group.project(floating ? position - floating->position : position);
    if (document.characterAt(projected) != QChar::ObjectReplacementCharacter)
        return {};
    QTextCursor cursor(&document);
    cursor.setPosition(projected + 1);
    const auto format = cursor.charFormat();
    const auto picture = PictureObject::fromFormat(format);
    if (!picture || picture->anchor || picture->hidden)
        return {};
    const auto block = cursor.block();
    const auto origin = document.documentLayout()->blockBoundingRect(block).topLeft();
    const int offset = projected - block.position();
    const auto line = block.layout()->lineForTextPosition(offset);
    if (!line.isValid())
        return {};
    const auto info = describeLine(group, block, line, origin, floating);
    QRectF rect(QPointF(), PictureObject::displaySize(format));
    const auto extent = PictureGeometry::bounds(rect, picture->rotation).size();
    const qreal x = qMin(line.cursorToX(offset), line.cursorToX(offset, QTextLine::Trailing));
    rect.moveCenter({info.box.left() + x - line.x() + extent.width() / 2, info.baseline - extent.height() / 2});
    return {info.pageIndex, rect};
}

int DocumentLayout::positionAt(int index, QPointF point, int fallback) const
{
    ensurePreedit();
    if (index < 0 || index >= m_pages.size())
        return fallback;
    while (index < m_pages.size() && !m_pages.at(index).hasBody()) {
        ++index;
        point.setY(0);
    }
    if (index >= m_pages.size())
        return fallback;
    const auto &page = m_pages.at(index);
    const auto &group = m_groups.at(page.group);
    for (auto it = page.floatingTables.crbegin(); it != page.floatingTables.crend(); ++it) {
        if (!it->rect.contains(point))
            continue;
        if (!it->preview->editable())
            return it->position;
        const auto &content = it->preview->content;
        const int hit = content.layout->documentLayout()->hitTest(point - it->origin(), Qt::FuzzyHit);
        return it->position + qBound(0, content.sourcePosition(hit), content.end - 1);
    }
    const QPointF local = point;
    point.setX(qBound(0.0, point.x() - page.horizontalShift, page.paper.width()));
    point.setY(page.localPage * page.paper.height() + qBound(0.0, point.y(), page.paper.height() - 0.01));
    int hit = -1;
    if (local.x() < page.body.left() || local.x() > page.body.right())
        hit = positionInWideTable(page, group, point);
    if (hit < 0)
        hit = group.document(m_body).documentLayout()->hitTest(point, Qt::FuzzyHit);
    if (m_pageCell && m_pageCell->page == index
        && ((hit >= m_pageCell->projected.firstPosition() && hit <= m_pageCell->projected.lastPosition())
            || m_pageCell->bounds.contains(local))) {
        const int source = m_pageCell->sourcePosition(local);
        const auto *preedit = m_preeditParagraph ? &*m_preeditParagraph : nullptr;
        if (preedit && preedit->page == index && source >= preedit->mapping.source
            && source < preedit->mapping.source + preedit->mapping.length)
            return preedit->sourcePosition(local.x(), local.y());
        return source;
    }
    for (const auto *paragraph : {m_preeditParagraph ? &*m_preeditParagraph : nullptr,
                                 m_pageParagraph ? &*m_pageParagraph : nullptr}) {
        if (paragraph && paragraph->page == index && hit >= paragraph->oldProjectedStart
            && hit <= paragraph->oldProjectedStart + paragraph->oldProjectedLength)
            return paragraph->sourcePosition(local.x(), local.y());
    }
    return qBound(group.start, hit < 0 ? fallback : group.sourcePosition(hit), group.end - 1);
}

int DocumentLayout::verticalPosition(int position, int direction, qreal column, bool byPage) const
{
    ensurePages();
    if (!byPage) {
        if (!m_groups.empty()) {
            if (const auto *floating = floatingTableAt(position); floating && floating->preview->editable()) {
                const auto &content = floating->preview->content;
                QTextCursor cursor(content.layout.get());
                cursor.setPosition(content.project(position - floating->position));
                cursor.setVerticalMovementX(qRound(m_pages.at(floating->page).body.left() + column - floating->origin().x()));
                if (cursor.movePosition(direction < 0 ? QTextCursor::Up : QTextCursor::Down))
                    return floating->position + qBound(0, content.sourcePosition(cursor.position()), content.end - 1);
                return position;
            }
        }
        if (const auto *cell = pageCellAt(position)) {
            QTextCursor cursor(cell->content.layout.get());
            cursor.setPosition(cell->content.project(position));
            cursor.setVerticalMovementX(qRound(m_pages.at(cell->page).body.left() + column - cell->bounds.left()));
            if (cursor.movePosition(direction < 0 ? QTextCursor::Up : QTextCursor::Down))
                return cell->content.sourcePosition(cursor.position());
            return position;
        }
        if (const auto *paragraph = pageParagraphAt(position)) {
            const auto &layout = *paragraph->layout;
            const int offset = paragraph->mapping.projectedOffset(position - paragraph->mapping.source);
            const auto line = layout.lineForTextPosition(offset);
            const int target = line.isValid() ? line.lineNumber() + direction : -1;
            if (target >= 0 && target < layout.lineCount()) {
                const auto x = m_pages.at(paragraph->page).body.left() + column - paragraph->origin.x();
                return paragraph->mapping.source + paragraph->sourceOffset(layout.lineAt(target).xToCursor(x));
            }
        }
    }
    ensurePages(true);
    if (m_groups.empty())
        return position;
    const auto caret = locateCursor(position);
    const auto &page = m_pages.at(caret.page);
    if (byPage) {
        int index = caret.page + direction;
        while (index >= 0 && index < m_pages.size() && !m_pages.at(index).hasBody())
            index += direction;
        if (index < 0 || index >= m_pages.size())
            return position;
        const auto &targetPage = m_pages.at(index);
        const auto &body = targetPage.body;
        const auto y = qBound(body.top(), body.top() + caret.rect.center().y() - page.body.top(), body.bottom());
        const qreal x = body.left() + column;
        const int target = positionAt(index, QPointF(x, y), position);
        const auto destination = locateCursor(target);
        if (destination.page == index) {
            if (!destination.rect.isEmpty() && (y < destination.rect.top() || y > destination.rect.bottom()))
                return positionAt(index, QPointF(x, destination.rect.center().y()), target);
            return target;
        }

        // A paragraph gap at a page break can make a fuzzy hit land on
        // the previous page. Retry within the nearest line on this page.
        const auto &group = m_groups.at(targetPage.group);
        if (!group.layout)
            return target;
        const auto &lines = linesOnPage(targetPage, group);
        qreal nearest = std::numeric_limits<qreal>::max();
        qreal lineY = y;
        for (const auto &entry : lines) {
            const auto line = entry.paragraph->projectedBlock.layout()->lineAt(entry.lineInParagraph);
            const qreal center = entry.origin.y() + line.rect().center().y() - targetPage.localPage * targetPage.paper.height();
            if (qAbs(center - y) < nearest) {
                nearest = qAbs(center - y);
                lineY = center;
            }
        }
        return positionAt(index, QPointF(x, lineY), position);
    }

    const auto &group = groupAtPosition(position);
    auto &document = group.document(m_body);
    const int projected = group.project(position);
    QTextCursor cursor(&document);
    cursor.setPosition(projected);
    const auto block = cursor.block();
    const auto line = block.layout()->lineForTextPosition(projected - block.position());
    if (!line.isValid())
        return position;
    const auto toPosition = [&](const QTextBlock &target, const QTextLine &textLine) {
        const auto origin = document.documentLayout()->blockBoundingRect(target).topLeft();
        const int index = describeLine(group, target, textLine, origin).pageIndex;
        const auto &targetPage = m_pages.at(index);
        const auto x = targetPage.body.left() + column - targetPage.horizontalShift - origin.x();
        return group.sourcePosition(target.position() + textLine.xToCursor(x));
    };
    const int lineIndex = line.lineNumber() + direction;
    if (lineIndex >= 0 && lineIndex < block.layout()->lineCount())
        return toPosition(block, block.layout()->lineAt(lineIndex));

    const auto *table = cursor.currentTable();
    const auto cell = table ? table->cellAt(cursor) : QTextTableCell();
    const auto step = [direction](const QTextBlock &block) { return direction < 0 ? block.previous() : block.next(); };
    for (auto next = step(block); next.isValid(); next = step(next)) {
        if (table && (next.position() < cell.firstPosition() || next.position() > cell.lastPosition()))
            return position;
        const auto *owner = QTextCursor(next).currentTable();
        if (owner != table || next.blockFormat().boolProperty(DocumentBlock::TableSeparator))
            continue;
        const int count = next.layout()->lineCount();
        if (count > 0)
            return toPosition(next, next.layout()->lineAt(direction < 0 ? count - 1 : 0));
    }

    return table ? position : verticalPosition(position, direction, column, true);
}

void DocumentLayout::moveVisualCursor(QTextCursor &cursor, QTextCursor::MoveOperation operation,
                                      QTextCursor::MoveMode mode) const
{
    if (cursor.isNull() || cursor.document() != &m_body)
        return;
    ensurePages();
    if (const auto *cell = pageCellAt(cursor.position())) {
        QTextCursor local(cell->content.layout.get());
        local.setPosition(cell->content.project(cursor.position()));
        if (local.movePosition(operation)) {
            cursor.setPosition(cell->content.sourcePosition(local.position()), mode);
            return;
        }
    }
    ensurePages(true);
    if (!m_groups.empty()) {
        if (const auto *floating = floatingTableAt(cursor.position()); floating && floating->preview->editable()) {
            const auto &content = floating->preview->content;
            QTextCursor visual(content.layout.get());
            visual.setPosition(content.project(cursor.position() - floating->position));
            if (visual.movePosition(operation))
                cursor.setPosition(floating->position + qBound(0, content.sourcePosition(visual.position()), content.end - 1), mode);
            return;
        }
    }
    const auto *group = m_groups.empty() ? nullptr : &groupAtPosition(cursor.position());
    if (!group || !group->layout) {
        cursor.movePosition(operation, mode);
        return;
    }
    QTextCursor visual(group->layout.get());
    const auto *mapping = group->mappingAt(cursor.position());
    if (mapping && mapping->table) {
        cursor.movePosition(operation == QTextCursor::Down ? QTextCursor::NextBlock
            : operation == QTextCursor::Up ? QTextCursor::PreviousBlock
            : operation == QTextCursor::StartOfLine ? QTextCursor::StartOfBlock : QTextCursor::EndOfBlock, mode);
        return;
    }
    visual.setPosition(group->project(cursor.position()));
    visual.setVerticalMovementX(cursor.verticalMovementX());
    if (visual.movePosition(operation)) {
        cursor.setPosition(group->sourcePosition(visual.position()), mode);
        cursor.setVerticalMovementX(visual.verticalMovementX());
    } else if (operation == QTextCursor::Up && group->start > 0) {
        cursor.setPosition(group->start - 1, mode);
    } else if (operation == QTextCursor::Down && group->end < m_body.characterCount()) {
        cursor.setPosition(group->end, mode);
    }
}
