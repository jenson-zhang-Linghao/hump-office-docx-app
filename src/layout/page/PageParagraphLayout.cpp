#include "layout/DocumentLayout.h"
#include "editor/qt/PictureObject.h"

#include <QAbstractTextDocumentLayout>
#include <QtMath>

namespace {

bool supportsIndependentLayout(const QTextBlock &block)
{
    if (!block.isVisible() || block.textList() || block.blockFormat().background().style() != Qt::NoBrush)
        return false;
    for (auto item = block.begin(); !item.atEnd(); ++item) {
        const auto format = item.fragment().charFormat();
        if (format.objectType() != QTextFormat::NoObject || format.background().style() != Qt::NoBrush
            || PictureObject::fromFormat(format))
            return false;
    }
    return true;
}

bool isInRepeatingHeader(const QTextBlock &block)
{
    for (auto *frame = QTextCursor(block).currentFrame(); frame; frame = frame->parentFrame()) {
        const auto *table = qobject_cast<QTextTable *>(frame);
        const int headers = table ? table->format().headerRowCount() : 0;
        if (headers > 0) {
            const auto cell = table->cellAt(block.position());
            if (!cell.isValid() || cell.row() < headers)
                return true;
        }
    }
    return false;
}

QList<QTextLayout::FormatRange> paragraphFormats(const QTextBlock &block)
{
    QList<QTextLayout::FormatRange> formats;
    for (auto item = block.begin(); !item.atEnd(); ++item) {
        const auto fragment = item.fragment();
        formats.append({fragment.position() - block.position(), fragment.length(), fragment.charFormat()});
    }
    return formats;
}

QList<QTextLayout::FormatRange> combinedFormats(const QList<QTextLayout::FormatRange> &paragraph,
    int offset, const DocumentLayout::Preedit &preedit)
{
    QList<QTextLayout::FormatRange> formats;
    const int length = int(preedit.text.size());
    for (const auto &range : paragraph) {
        const int end = range.start + range.length;
        if (end <= offset) {
            formats.append(range);
        } else {
            if (range.start < offset)
                formats.append({range.start, offset - range.start, range.format});
            const int after = qMax(range.start, offset);
            formats.append({after + length, end - after, range.format});
        }
    }
    for (auto range : preedit.formats) {
        range.start += offset;
        formats.append(range);
    }
    return formats;
}

bool fitLineSlots(QTextLayout &layout, const QTextLayout &previous)
{
    // Keep the committed line positions only when the replacement fits
    // every slot with the same vertical font metrics.
    layout.setTextOption(previous.textOption());
    layout.setCacheEnabled(true);
    layout.beginLayout();
    bool fits = previous.lineCount() > 0;
    for (int i = 0; fits && i < previous.lineCount(); ++i) {
        const auto oldLine = previous.lineAt(i);
        auto line = layout.createLine();
        if (!line.isValid()) {
            fits = false;
            break;
        }
        line.setLeadingIncluded(oldLine.leadingIncluded());
        line.setLineWidth(oldLine.width());
        line.setPosition(oldLine.position());
        fits = line.naturalTextWidth() <= line.width() + 0.05 && line.ascent() == oldLine.ascent()
            && line.descent() == oldLine.descent() && line.leading() == oldLine.leading();
    }
    fits = fits && !layout.createLine().isValid();
    layout.endLayout();
    return fits;
}

}

const DocumentLayout::PageParagraph *DocumentLayout::pageParagraphAt(int position) const
{
    if (!m_pageParagraph)
        return nullptr;
    const auto &mapping = m_pageParagraph->mapping;
    return position >= mapping.source && position < mapping.source + mapping.length ? &*m_pageParagraph : nullptr;
}

int DocumentLayout::pageForEditedParagraph(int position) const
{
    ensurePages();
    if (const auto *cell = pageCellAt(position))
        return cell->page;
    const auto *paragraph = pageParagraphAt(position);
    return paragraph ? paragraph->page : -1;
}

int DocumentLayout::PageParagraph::sourceOffset(int offset) const
{
    const int preedit = layout->preeditAreaPosition();
    if (preedit >= 0)
        offset -= qBound(0, offset - preedit, int(layout->preeditAreaText().size()));
    return mapping.sourceOffset(offset);
}

int DocumentLayout::PageParagraph::sourcePosition(qreal x, qreal y) const
{
    const QPointF point(x - origin.x(), y - origin.y());
    auto line = layout->lineAt(0);
    for (int i = 1; i < layout->lineCount() && point.y() >= line.rect().bottom(); ++i)
        line = layout->lineAt(i);
    return mapping.source + sourceOffset(line.xToCursor(point.x()));
}

DocumentLayout::CursorLocation DocumentLayout::PageParagraph::caret(int position, int preeditOffset) const
{
    int offset = mapping.projectedOffset(position - mapping.source);
    const int start = layout->preeditAreaPosition();
    if (start >= 0 && offset >= start) {
        const int length = int(layout->preeditAreaText().size());
        offset += offset == start ? qBound(0, preeditOffset, length) : length;
    }
    const auto line = layout->lineForTextPosition(offset);
    return {page, line.isValid() ? QRectF(origin.x() + line.cursorToX(offset),
        origin.y() + line.y(), 1.5, line.rect().height()) : QRectF{}};
}

bool DocumentLayout::updatePageParagraph(qsizetype index) const
{
    const auto &group = m_groups.at(index);
    const auto *active = m_pageParagraph ? &*m_pageParagraph : nullptr;
    if (active && active->group != index)
        return false;
    const auto *original = active ? group.mappingAt(active->mapping.source) : nullptr;
    const auto edit = paragraphEdit(group, original ? active->mapping.length - original->length : 0);
    if (!edit || (active && edit->previous != original) || edit->previous->affectedByPictureWrap
        || !supportsIndependentLayout(edit->source))
        return false;

    const auto &document = *group.layout;
    const auto block = edit->previous->projectedBlock;
    if (!block.isValid() || edit->previous->projectedBlockOffset
        || block.textDirection() != edit->source.textDirection() || !supportsIndependentLayout(block)
        || isInRepeatingHeader(block))
        return false;
    const auto format = displayBlockFormat(edit->source, group.availableSize.width());
    const auto projectedFormat = m_geometry.paragraph(format);
    if (projectedFormat.lineHeightType() != block.blockFormat().lineHeightType()
        || projectedFormat.lineHeight() != block.blockFormat().lineHeight()
        || projectedFormat.topMargin() != block.blockFormat().topMargin()
        || projectedFormat.bottomMargin() != block.blockFormat().bottomMargin())
        return false;
    const QPointF origin = document.documentLayout()->blockBoundingRect(block).topLeft();
    const auto *previous = block.layout();
    if (previous->lineCount() == 0)
        return false;
    const int pageIndex = describeLine(group, block, previous->lineAt(0), origin).pageIndex;
    if (describeLine(group, block, previous->lineAt(previous->lineCount() - 1), origin).pageIndex != pageIndex)
        return false;

    auto mapping = *edit->previous;
    mapping.length = edit->source.length();
    mapping.insertions.clear();
    QTextDocument paragraph;
    paragraph.setLayoutEnabled(false);
    paragraph.setDefaultFont(document.defaultFont());
    paragraph.setUndoRedoEnabled(false);
    QTextCursor cursor(&paragraph);
    cursor.setBlockCharFormat(block.charFormat());
    appendProjectedText(cursor, edit->source, format, mapping, group.availableSize, mapping.cellWidth);
    const auto text = paragraph.begin().text();
    const auto font = text.isEmpty() ? block.charFormat().font().resolve(document.defaultFont()) : document.defaultFont();
    auto layout = std::make_unique<QTextLayout>(text, font, &m_device);
    layout->setFormats(paragraphFormats(paragraph.begin()));
    if (!fitLineSlots(*layout, *previous))
        return false;

    const auto &page = m_pages.at(pageIndex);
    const auto pageOrigin = origin + QPointF(page.horizontalShift, -page.localPage * page.paper.height());
    shiftSourcePositions(index, mapping.source, edit->shift);
    m_pageParagraph = PageParagraph{std::move(layout), std::move(mapping), int(index), pageIndex,
                                    block.position(), block.length() - 1, pageOrigin};
    return true;
}

void DocumentLayout::ensurePreedit() const
{
    ensurePages();
    if (!m_preeditDirty)
        return;
    m_preeditDirty = false;
    const auto &preedit = *m_preedit;
    if (!preedit.block.isValid() || m_groups.empty() || preedit.text.isEmpty())
        return;
    const int position = preedit.block.position() + preedit.offset;
    const auto caret = locateCommittedCursor(position);
    if (caret.rect.isEmpty())
        return;

    const auto *cell = pageCellAt(position);
    const auto &group = cell ? cell->content : groupAtPosition(position);
    const auto *committed = pageParagraphAt(position);
    const auto *mapping = committed ? &committed->mapping : group.mappingAt(position);
    const auto &page = m_pages.at(caret.page);
    const auto font = group.document(m_body).defaultFont();
    if (mapping && !mapping->floatingTable && mapping->projectedBlock.isValid()
        && mapping->source == preedit.block.position() && !mapping->projectedBlockOffset
        && supportsIndependentLayout(mapping->projectedBlock) && !isInRepeatingHeader(mapping->projectedBlock)) {
        const auto &block = mapping->projectedBlock;
        const auto &previous = committed ? *committed->layout : *block.layout();
        const auto offset = mapping->projectedOffset(preedit.offset);
        const auto offsetInPage = cell ? cell->bounds.topLeft()
            : QPointF(page.horizontalShift, -page.localPage * page.paper.height());
        const auto origin = committed ? committed->origin
            : group.layout->documentLayout()->blockBoundingRect(block).topLeft() + offsetInPage;
        const auto text = committed ? previous.text() : block.text();
        const auto shapeFont = committed ? previous.font()
            : (text.isEmpty() ? block.charFormat().font().resolve(font) : font);
        auto layout = std::make_unique<QTextLayout>(text, shapeFont, &m_device);
        layout->setPreeditArea(offset, preedit.text);
        layout->setFormats(combinedFormats(committed ? previous.formats() : paragraphFormats(block), offset, preedit));
        if (previous.lineCount() && origin.y() + previous.lineAt(0).y() >= 0
            && origin.y() + previous.lineAt(previous.lineCount() - 1).rect().bottom() <= page.paper.height()
            && fitLineSlots(*layout, previous)) {
            const auto index = cell ? cell->group : &group - m_groups.data();
            m_preeditParagraph = PageParagraph{std::move(layout), *mapping, int(index), caret.page,
                                               block.position(), block.length() - 1, origin};
            return;
        }
    }

    // An unconfirmed composition must not move document lines or table rows.
    // Show it by the caret when it cannot fit in the committed line slots.
    constexpr qreal padding = PreeditPreview::Padding;
    auto layout = std::make_unique<QTextLayout>(preedit.text, font, &m_device);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout->setTextOption(option);
    layout->setCacheEnabled(true);
    layout->setFormats(preedit.formats);
    layout->beginLayout();
    qreal width = 0;
    qreal height = 0;
    for (auto line = layout->createLine(); line.isValid(); line = layout->createLine()) {
        line.setLineWidth(qMax(1.0, page.body.width() - 2 * padding));
        line.setPosition(QPointF(0, height));
        width = qMax(width, line.naturalTextWidth());
        height += line.height();
    }
    layout->endLayout();
    const QSizeF size(width + 2 * padding, height + 2 * padding);
    const qreal x = qBound(page.body.left(), caret.rect.left(), qMax(page.body.left(), page.body.right() - size.width()));
    const qreal y = caret.rect.bottom() + size.height() <= page.paper.height()
        ? caret.rect.bottom() : qMax(0.0, caret.rect.top() - size.height());
    m_preeditPreview = PreeditPreview{std::move(layout), caret.page, QRectF(QPointF(x, y), size)};
}

void DocumentLayout::commitPageParagraph() const
{
    auto active = std::move(*m_pageParagraph);
    m_pageParagraph.reset();
    if (m_rebuildProjection || m_sourceBlockCount != m_body.blockCount()) {
        m_rebuildProjection = true;
        return;
    }
    const auto &group = m_groups.at(active.group);
    const auto *original = group.mappingAt(active.mapping.source);
    const auto current = m_body.findBlock(active.mapping.source);
    const int nextShift = m_textChange ? m_textChange->added - m_textChange->removed : 0;
    if (!original || !current.isValid() || current.position() != active.mapping.source
        || current.length() != active.mapping.length + nextShift
        || (m_textChange && (m_textChange->position < active.mapping.source
            || m_textChange->position + m_textChange->removed >= active.mapping.source + active.mapping.length))) {
        m_rebuildProjection = true;
        return;
    }
    const int originalLength = original->length;
    shiftSourcePositions(active.group, active.mapping.source, originalLength - active.mapping.length);
    m_textChange = TextChange{active.mapping.source, originalLength - 1, current.length() - 1};
}
