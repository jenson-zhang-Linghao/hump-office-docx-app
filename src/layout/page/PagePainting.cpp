#include "layout/DocumentLayout.h"
#include "editor/qt/PictureObject.h"
#include "layout/drawing/PictureGeometry.h"
#include "model/reference/References.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <algorithm>
#include <initializer_list>

namespace {

void paintTabLeader(QPainter &painter, const QTextLine &line, QPointF origin, const QString &text)
{
    const qsizetype tab = text.lastIndexOf(u'\t');
    if (tab < line.textStart() || tab + 1 >= line.textStart() + line.textLength())
        return;
    const qreal left = line.cursorToX(int(tab));
    const qreal right = line.cursorToX(int(tab) + 1);
    const qreal baseline = origin.y() + line.y() + line.ascent() - 1;
    for (qreal x = qMin(left, right) + 2; x <= qMax(left, right) - 2; x += 3.5)
        painter.drawPoint(QPointF(origin.x() + x, baseline));
}

void highlightPicture(QPainter &painter, const QRectF &rect, qreal angle, const QRectF &clip,
                      const QColor &color, bool mixed)
{
    painter.save();
    if (!clip.isNull())
        painter.setClipRect(clip, Qt::IntersectClip);
    QPen pen(color, 1);
    pen.setCosmetic(true);
    painter.setPen(pen);
    if (mixed) {
        auto tint = color;
        tint.setAlpha(48);
        painter.setBrush(tint);
    } else {
        painter.setBrush(Qt::NoBrush);
    }
    const auto rotation = PictureGeometry::rotationAround(rect.center(), angle);
    painter.drawPolygon(rotation.map(QPolygonF(rect)));
    painter.restore();
}

}

void DocumentLayout::LayoutGroup::invalidateLinesFrom(int page)
{
    for (auto entry = linesByPage.begin(); entry != linesByPage.end();) {
        if (entry.key() >= page)
            entry = linesByPage.erase(entry);
        else
            ++entry;
    }
}

const QList<DocumentLayout::PageLine> &DocumentLayout::linesOnPage(const Page &page, const LayoutGroup &group) const
{
    if (const auto cached = group.linesByPage.constFind(page.localPage); cached != group.linesByPage.cend())
        return cached.value();

    const auto *layout = group.layout->documentLayout();
    const qreal top = page.localPage * page.paper.height();
    const qreal bottom = top + page.paper.height();
    const auto &paragraphs = group.paragraphIndex;
    auto first = std::lower_bound(paragraphs.cbegin(), paragraphs.cend(), top, [layout](const auto &entry, qreal y) {
        return layout->blockBoundingRect(entry->projectedBlock).bottom() <= y;
    });
    QList<PageLine> lines;
    if (first != paragraphs.cend()) {
        // The index finds the first paragraph. Follow the paragraph chain to
        // gather just the lines that intersect this physical page.
        for (auto paragraph = *first; paragraph != group.paragraphs.cend(); ++paragraph) {
            const auto &block = paragraph->projectedBlock;
            const auto bounds = layout->blockBoundingRect(block);
            if (bounds.top() >= bottom)
                break;
            const auto *text = block.layout();
            for (int i = 0; i < text->lineCount(); ++i) {
                const auto line = text->lineAt(i).rect().translated(bounds.topLeft());
                if (line.top() < bottom && line.bottom() > top)
                    lines.append({&*paragraph, i, bounds.topLeft()});
            }
        }
    }
    return group.linesByPage.insert(page.localPage, std::move(lines)).value();
}

std::unique_ptr<DocumentLayout> DocumentLayout::printProjection() const
{
    if (!m_showEditingMarks && !m_showComments)
        return {};

    auto layout = std::make_unique<DocumentLayout>(m_body, m_device);
    layout->setSections(m_sections);
    layout->setTables(m_tables);
    layout->setNumbering(m_numbering);
    return layout;
}

void DocumentLayout::drawPrintedPage(QPainter &painter, int index) const
{
    showCellSelection({}, {});
    QPalette palette;
    palette.setColor(QPalette::Text, Qt::black);
    paintPage(painter, index, palette, {}, {}, false);
}

void DocumentLayout::drawPage(QPainter &painter, int index, const QPalette &palette,
                              const QList<QTextCursor> &selections, const QBrush &selectionBackground) const
{
    paintPage(painter, index, palette, selections, selectionBackground, true);
}

void DocumentLayout::paintPage(QPainter &painter, int index, const QPalette &palette,
                               const QList<QTextCursor> &selections, const QBrush &selectionBackground,
                               bool showTableGuides) const
{
    ensurePages(!selections.isEmpty());
    ensurePreedit();
    if (index < 0 || index >= m_pages.size() || !m_pages.at(index).hasBody())
        return;
    const auto &page = m_pages.at(index);
    const auto &group = m_groups.at(page.group);
    const auto *cell = m_pageCell && m_pageCell->page == index ? &*m_pageCell : nullptr;
    auto &document = group.document(m_body);
    const QRectF slice(0, page.localPage * page.paper.height(), page.paper.width(), page.paper.height());
    const auto header = pageBand(page, true);
    const auto footer = pageBand(page, false);
    auto pictures = page.pictures;
    if (header)
        pictures.append(bandPictures(page, *header));
    if (footer)
        pictures.append(bandPictures(page, *footer));
    if (header || footer) {
        std::ranges::stable_sort(pictures, [](const PlacedPicture &a, const PlacedPicture &b) {
            return a.picture->anchor->zOrder < b.picture->anchor->zOrder;
        });
    }
    painter.save();
    painter.setClipRect(QRectF(QPointF(), page.paper), Qt::IntersectClip);
    for (const auto &picture : pictures) {
        if (picture.picture->anchor->behind)
            AnchorLayout::paint(painter, picture);
    }
    painter.save();
    painter.translate(page.horizontalShift, -slice.y());
    const QRectF bodySlice(-page.horizontalShift, slice.y() + page.body.top(),
                           slice.width(), page.body.height());
    const auto tableEdges = tablePageDecoration(page, group);
    if (page.splitTableBottom > 0)
        painter.setClipRect(QRectF(bodySlice.left(), slice.top(), slice.width(),
                                  page.splitTableBottom - slice.top()), Qt::IntersectClip);
    if (tableEdges.continuation) {
        const auto top = slice.y() + qCeil(page.body.top());
        painter.setClipRect(QRectF(bodySlice.left(), top, slice.width(), slice.bottom() - top), Qt::IntersectClip);
    }
    const auto *preedit = m_preeditParagraph && m_preeditParagraph->page == index ? &*m_preeditParagraph : nullptr;
    const auto *paragraph = m_pageParagraph && m_pageParagraph->page == index ? &*m_pageParagraph : nullptr;
    if (preedit && paragraph && preedit->oldProjectedStart == paragraph->oldProjectedStart)
        paragraph = nullptr;
    const auto *cellPreedit = cell && preedit && pageCellAt(preedit->mapping.source) == cell ? preedit : nullptr;
    const std::initializer_list<const PageParagraph *> overlays{paragraph, preedit};
    if (group.canPaintLines && selections.isEmpty()) {
        painter.setPen(palette.color(QPalette::Text));
        for (const auto &line : linesOnPage(page, group)) {
            const auto &block = line.paragraph->projectedBlock;
            if (std::ranges::none_of(overlays, [&](const auto *overlay) {
                return overlay && overlay->mapping.projectedBlock == block;
            }))
                block.layout()->lineAt(line.lineInParagraph).draw(&painter, line.origin);
        }
    } else {
        QAbstractTextDocumentLayout::PaintContext context;
        context.palette = palette;
        context.clip = slice;
        const auto hideText = [&](int first, int last) {
            if (last <= first)
                return;
            QAbstractTextDocumentLayout::Selection original;
            original.cursor = QTextCursor(&document);
            original.cursor.setPosition(first);
            original.cursor.setPosition(last, QTextCursor::KeepAnchor);
            original.format.setForeground(Qt::transparent);
            context.selections.append(original);
        };
        if (cell)
            hideText(cell->projected.firstPosition(), cell->projected.lastPosition());
        for (const auto *overlay : overlays) {
            if (overlay && overlay != cellPreedit)
                hideText(overlay->oldProjectedStart, overlay->oldProjectedStart + overlay->oldProjectedLength);
        }
        const auto hiddenSelections = context.selections.size();
        for (const auto &selection : selections) {
            if (selection.document() != &m_body || !selection.hasSelection())
                continue;
            const int start = qMax(selection.selectionStart(), group.start);
            const int end = qMin(selection.selectionEnd(), group.end - 1);
            if (start < end) {
                QAbstractTextDocumentLayout::Selection projected;
                projected.cursor = QTextCursor(&document);
                projected.cursor.setPosition(group.project(start));
                projected.cursor.setPosition(group.project(end), QTextCursor::KeepAnchor);
                projected.format.setBackground(selectionBackground.style() == Qt::NoBrush ? palette.highlight() : selectionBackground);
                context.selections.append(projected);
            }
        }
        struct MarginText
        {
            const QTextLayout *layout;
            QPointF origin;
            QList<QTextLayout::FormatRange> formats;
        };
        QList<MarginText> marginText;
        const auto body = page.body.translated(-page.horizontalShift, slice.y());
        if (context.selections.size() > hiddenSelections && !group.editableTables.isEmpty()) {
            const PositionMapping *previous = nullptr;
            for (const auto &line : linesOnPage(page, group)) {
                if (line.paragraph == previous)
                    continue;
                previous = line.paragraph;
                const auto &block = previous->projectedBlock;
                const auto *text = block.layout();
                const auto bounds = text->boundingRect().translated(line.origin);
                if ((bounds.left() >= body.left() && bounds.right() <= body.right())
                    || !QTextCursor(block).currentTable())
                    continue;
                QList<QTextLayout::FormatRange> formats;
                for (qsizetype i = hiddenSelections; i < context.selections.size(); ++i) {
                    const auto &selection = context.selections[i];
                    const int start = qMax(block.position(), selection.cursor.selectionStart());
                    const int end = qMin(block.position() + block.length(), selection.cursor.selectionEnd());
                    if (start < end)
                        formats.append({start - block.position(), end - start, selection.format});
                }
                if (formats.isEmpty())
                    continue;
                // The document layout clips selected text to the root frame's
                // margins. Redraw selected glyphs there over the normal document.
                QTextCharFormat transparent;
                transparent.setForeground(Qt::transparent);
                transparent.setBackground(Qt::transparent);
                formats.prepend({0, block.length(), transparent});
                marginText.append({text, line.origin - text->position(), std::move(formats)});
            }
        }
        auto *documentLayout = document.documentLayout();
        if (marginText.isEmpty()) {
            documentLayout->draw(&painter, context);
        } else {
            const QRectF bodyColumn(body.left(), slice.top(), body.width(), slice.height());
            QPainterPath margins;
            margins.addRect(slice.translated(-page.horizontalShift, 0));
            margins.addRect(bodyColumn);
            painter.save();
            painter.setClipRect(bodyColumn, Qt::IntersectClip);
            documentLayout->draw(&painter, context);
            painter.restore();
            painter.save();
            painter.setClipPath(margins, Qt::IntersectClip);
            context.selections.resize(hiddenSelections);
            documentLayout->draw(&painter, context);
            painter.setPen(palette.color(QPalette::Text));
            const auto paperSlice = slice.translated(-page.horizontalShift, 0);
            for (const auto &entry : marginText)
                entry.layout->draw(&painter, entry.origin, entry.formats, paperSlice);
            painter.restore();
        }
    }
    if (group.hasTabLeaders) {
        painter.save();
        painter.setClipRect(bodySlice, Qt::IntersectClip);
        painter.setPen(palette.color(QPalette::Text));
        for (const auto &line : linesOnPage(page, group)) {
            const auto &block = line.paragraph->projectedBlock;
            if (block.blockFormat().boolProperty(Reference::TabLeader)
                && std::ranges::none_of(overlays, [&](const auto *overlay) {
                    return overlay && overlay->mapping.projectedBlock == block;
                })) {
                paintTabLeader(painter, block.layout()->lineAt(line.lineInParagraph), line.origin, block.text());
            }
        }
        painter.restore();
    }
    const bool drawGuides = showTableGuides && !page.tableGuides.isEmpty();
    if (!page.tableDiagonals.isEmpty() || drawGuides) {
        painter.save();
        painter.setClipRect(page.body.translated(-page.horizontalShift, slice.y()), Qt::IntersectClip);
        if (drawGuides) {
            QPen pen(QColor(142, 154, 169), 0, Qt::DotLine);
            painter.setPen(pen);
            painter.drawLines(page.tableGuides);
        }
        for (const auto &diagonal : page.tableDiagonals) {
            painter.setPen(diagonal.pen);
            painter.drawLine(diagonal.line);
        }
        painter.restore();
    }
    if (!tableEdges.borders.isEmpty()) {
        painter.save();
        painter.setClipRect(bodySlice, Qt::IntersectClip);
        painter.setRenderHint(QPainter::Antialiasing);
        for (const auto &border : tableEdges.borders) {
            painter.setPen(border.pen);
            painter.drawLine(border.line);
        }
        painter.restore();
    }
    painter.restore();
    if (cell) {
        painter.save();
        const auto format = cell->projected.format().toTableCellFormat();
        const qreal left = m_geometry.documentLength(format.leftPadding());
        const qreal right = m_geometry.documentLength(format.rightPadding());
        painter.setClipRect(cell->bounds.adjusted(-left, 0, right, 0), Qt::IntersectClip);
        painter.translate(cell->bounds.topLeft());
        QAbstractTextDocumentLayout::PaintContext context;
        context.palette = palette;
        if (cellPreedit) {
            QAbstractTextDocumentLayout::Selection original;
            original.cursor = QTextCursor(cell->content.layout.get());
            original.cursor.setPosition(cellPreedit->oldProjectedStart);
            original.cursor.setPosition(cellPreedit->oldProjectedStart + cellPreedit->oldProjectedLength, QTextCursor::KeepAnchor);
            original.format.setForeground(Qt::transparent);
            context.selections.append(original);
        }
        cell->content.layout->documentLayout()->draw(&painter, context);
        painter.restore();
    }
    for (const auto *overlay : overlays) {
        if (overlay) {
            painter.save();
            painter.setPen(palette.color(QPalette::Text));
            overlay->layout->draw(&painter, overlay->origin);
            if (overlay->mapping.projectedBlock.blockFormat().boolProperty(Reference::TabLeader)) {
                for (int i = 0; i < overlay->layout->lineCount(); ++i)
                    paintTabLeader(painter, overlay->layout->lineAt(i), overlay->origin, overlay->layout->text());
            }
            painter.restore();
        }
    }
    for (const auto &table : page.floatingTables) {
        painter.save();
        // Qt can paint a collapsed border outside the layout frame rectangle.
        // The page already clips the table at the paper edges.
        painter.translate(table.origin());
        const auto &content = table.preview->content;
        QAbstractTextDocumentLayout::PaintContext context;
        context.palette = palette;
        if (table.preview->editable()) {
            for (const auto &selection : selections) {
                if (selection.document() != &m_body || !selection.hasSelection())
                    continue;
                const int begin = qMax(0, selection.selectionStart() - table.position);
                const int end = qMin(content.end - 1, selection.selectionEnd() - table.position);
                if (begin >= end)
                    continue;
                auto &range = context.selections.emplaceBack();
                range.cursor = QTextCursor(content.layout.get());
                range.cursor.setPosition(content.project(begin));
                range.cursor.setPosition(content.project(end), QTextCursor::KeepAnchor);
                range.format.setBackground(selectionBackground.style() == Qt::NoBrush ? palette.highlight() : selectionBackground);
            }
        }
        content.layout->documentLayout()->draw(&painter, context);
        painter.restore();
    }
    if (header)
        drawPageBand(painter, page, *header, palette);
    if (footer)
        drawPageBand(painter, page, *footer, palette);
    for (const auto &picture : pictures) {
        if (!picture.picture->anchor->behind)
            AnchorLayout::paint(painter, picture);
    }

    const bool mixed = selections.size() > 1 || (!selections.isEmpty()
        && selections.first().selectionEnd() - selections.first().selectionStart() > 1);
    const auto color = palette.highlight().color();
    for (const auto &picture : pictures) {
        if (std::ranges::any_of(selections, [&](const QTextCursor &selection) {
            return selection.document() == &m_body && selection.selectionStart() <= picture.position
                && selection.selectionEnd() > picture.position;
        })) {
            highlightPicture(painter, picture.rect, picture.picture->rotation, picture.clip, color, mixed);
        }
    }
    if (mixed) {
        for (const auto &selection : selections) {
            if (selection.document() != &m_body)
                continue;
            const int begin = qMax(selection.selectionStart(), group.start);
            const int end = qMin(selection.selectionEnd(), group.end - 1);
            if (begin >= end)
                continue;
            for (auto block = m_body.findBlock(begin); block.isValid() && block.position() < end; block = block.next()) {
                for (auto it = block.begin(); !it.atEnd(); ++it) {
                    const auto fragment = it.fragment();
                    const auto picture = PictureObject::fromFormat(fragment.charFormat());
                    if (!picture || picture->anchor || picture->hidden)
                        continue;
                    const int first = qMax(begin, fragment.position());
                    const int last = qMin(end, fragment.position() + fragment.length());
                    for (int position = first; position < last; ++position) {
                        const auto placement = locateInlinePicture(position);
                        if (placement.page == index && !placement.rect.isEmpty())
                            highlightPicture(painter, placement.rect, picture->rotation, {}, color, true);
                    }
                }
            }
        }
    }
    if (m_preeditPreview && m_preeditPreview->page == index) {
        const auto &preview = *m_preeditPreview;
        painter.setPen(palette.color(QPalette::Mid));
        painter.setBrush(palette.base());
        painter.drawRect(preview.rect);
        painter.setPen(palette.color(QPalette::Text));
        preview.layout->draw(&painter, preview.rect.topLeft() + QPointF(PreeditPreview::Padding, PreeditPreview::Padding));
    }
    painter.restore();
}
