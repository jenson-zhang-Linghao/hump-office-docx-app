#include "layout/DocumentLayout.h"
#include "editor/qt/PictureObject.h"
#include "layout/anchor/AnchorFlow.h"
#include "layout/drawing/PictureGeometry.h"
#include "layout/table/TableLayout.h"

#include <QAbstractTextDocumentLayout>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <utility>

void DocumentLayout::LayoutGroup::restorePictureFlow()
{
    if (wrappedParagraphs.isEmpty())
        return;

    QTextCursor transaction(layout.get());
    transaction.beginEditBlock();
    for (auto &wrapped : wrappedParagraphs) {
        auto &mapping = *wrapped.paragraph;
        QTextCursor cursor(mapping.projectedBlock);
        const int start = mapping.projectedPosition();
        for (auto range = wrapped.addedRanges.crbegin(); range != wrapped.addedRanges.crend(); ++range) {
            cursor.setPosition(start + range->first);
            cursor.setPosition(start + range->first + range->second, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        }
        cursor.setBlockFormat(wrapped.format);
        mapping.insertions = std::move(wrapped.originalInsertions);
    }
    transaction.endEditBlock();
    wrappedParagraphs.clear();
}

QList<PlacedPicture> DocumentLayout::placePictures(const PageSection &section, LayoutGroup &group) const
{
    if (!group.layout)
        return {};
    group.restorePictureFlow();
    auto &document = *group.layout;
    auto *layout = document.documentLayout();
    const TableLayout tableLayout(m_geometry);
    const qreal pageHeight = section.paper.height();
    const QRectF body(section.margins.left(), section.margins.top(),
                      section.paper.width() - section.margins.left() - section.margins.right(),
                      pageHeight - section.margins.top() - section.margins.bottom());
    struct Candidate
    {
        QTextCursor marker;
        PictureRef picture;
        int source;
        std::optional<QTextTableCell> cell;
    };
    QList<Candidate> candidates;
    for (auto &mapping : group.paragraphs) {
        mapping.affectedByPictureWrap = false;
        if (!mapping.hasFloatingPictures)
            continue;
        const auto block = m_body.findBlock(mapping.source);
        for (auto entry = block.begin(); !entry.atEnd(); ++entry) {
            const auto fragment = entry.fragment();
            const auto picture = PictureObject::fromFormat(fragment.charFormat());
            if (!picture || !picture->anchor || picture->hidden)
                continue;
            for (int i = 0; i < fragment.length(); ++i) {
                QTextCursor cursor(&document);
                const int position = fragment.position() + i;
                cursor.setPosition(group.project(position));
                const auto *table = cursor.currentTable();
                if (table && picture->anchor->layoutInCell) {
                    const auto cell = table->cellAt(cursor);
                    if (cell.isValid()) {
                        candidates.append({cursor, picture, position, cell});
                        continue;
                    }
                }
                candidates.append({cursor, picture, position, {}});
            }
        }
    }
    if (candidates.isEmpty() && !group.hasFloatingTables) {
        group.hasWrappingPictures = false;
        return {};
    }
    const auto place = [&](const Candidate &candidate) {
        const auto block = candidate.marker.block();
        const auto paragraph = layout->blockBoundingRect(block);
        const int offset = candidate.marker.position() - block.position();
        const auto line = block.layout()->lineForTextPosition(offset);
        const auto lineRect = line.rect().translated(paragraph.topLeft());
        const auto &anchor = *candidate.picture->anchor;
        const auto vertical = anchor.vertical.reference;
        const bool atLine = vertical == AnchorReference::Line || vertical == AnchorReference::Character;
        int index = qMax(0, qFloor(((atLine ? lineRect.top() : paragraph.top()) + 0.01) / pageHeight));
        const int referencePage = group.firstPage + index;
        const bool insideLeft = referencePage % 2 == 0;
        const qreal shift = section.mirrorMargins && !insideLeft ? section.margins.right() - section.margins.left() : 0;
        const QRectF paper(-shift, index * pageHeight, section.paper.width(), pageHeight);
        const auto area = body.translated(0, paper.top());
        const bool inCell = candidate.cell.has_value();
        const QRectF column = inCell ? QRectF(paragraph.left(), area.top(),
            qMax(1.0, tableLayout.cellContentWidth(*candidate.marker.currentTable(), *candidate.cell)), area.height()) : area;
        auto rect = AnchorLayout::place(*candidate.picture, {paper, area, column, paragraph, lineRect,
                                                             paragraph.left() + line.cursorToX(offset), insideLeft});
        if (anchor.simplePosition || vertical == AnchorReference::Page) {
            const qreal pageOffset = std::floor((rect.top() - paper.top()) / pageHeight);
            const auto requested = index + pageOffset;
            const auto last = qreal(qMax(0, document.pageCount() - 1));
            if (requested > last)
                rect.translate(0, (last - requested) * pageHeight);
            index = int(qBound(0.0, requested, last));
        }
        return PlacedPicture{candidate.picture, rect, candidate.source, index, inCell ? column : QRectF{}, referencePage};
    };

    QList<PlacedPicture> placed;
    placed.reserve(candidates.size());
    for (const auto &candidate : candidates)
        placed.append(place(candidate));
    const bool checkOverlap = std::ranges::any_of(candidates, [](const Candidate &candidate) {
        return !candidate.picture->anchor->allowOverlap;
    });
    const auto avoidOverlap = [&](int index) {
        if (!checkOverlap)
            return;
        auto &current = placed[index];
        for (int i = 0; i < index; ++i) {
            const auto &previous = placed.at(i);
            if ((current.picture->anchor->allowOverlap && previous.picture->anchor->allowOverlap)
                || current.page != previous.page || candidates.at(i).cell != candidates.at(index).cell)
                continue;
            if (PictureGeometry::bounds(current.rect, current.picture->rotation)
                    .intersects(PictureGeometry::bounds(previous.rect, previous.picture->rotation))) {
                const auto bottom = PictureGeometry::bounds(previous.rect, previous.picture->rotation).bottom();
                const auto top = PictureGeometry::bounds(current.rect, current.picture->rotation).top();
                current.rect.translate(0, bottom - top);
                i = -1;
            }
        }
    };
    for (int i = 0; i < placed.size(); ++i)
        avoidOverlap(i);

    const auto byLayer = [](const PlacedPicture &a, const PlacedPicture &b) {
        return a.picture->anchor->zOrder < b.picture->anchor->zOrder;
    };
    group.hasWrappingPictures = group.hasFloatingTables || std::ranges::any_of(candidates, [](const Candidate &candidate) {
        return candidate.picture->anchor->wrap != PictureWrap::None;
    });
    if (!group.hasWrappingPictures) {
        std::ranges::stable_sort(placed, byLayer);
        return placed;
    }

    const auto wrappingBounds = [](const PlacedPicture &picture) {
        return picture.picture->anchor->wrap == PictureWrap::None ? QRectF() : AnchorLayout::wrapBounds(picture);
    };
    QList<QRectF> wrapBounds;
    wrapBounds.reserve(placed.size());
    for (const auto &picture : placed)
        wrapBounds.append(wrappingBounds(picture));

    const auto tableBox = [&](const PositionMapping &mapping) {
        const auto next = mapping.projectedBlock.next();
        const qreal anchor = layout->blockBoundingRect(next.isValid() ? next : mapping.projectedBlock).top();
        const int page = qMax(0, qFloor(anchor / pageHeight));
        const bool insideLeft = (group.firstPage + page) % 2 == 0;
        const qreal shift = section.mirrorMargins && !insideLeft ? section.margins.right() - section.margins.left() : 0;
        const QRectF paper(-shift, page * pageHeight, section.paper.width(), pageHeight);
        const auto &preview = *mapping.floatingTable;
        const auto rect = floatingTableRect(preview, paper, body.translated(0, paper.top()), anchor, insideLeft);
        return AnchorLayout::WrapBox{rect.marginsAdded(preview.placement.distance), page};
    };
    QList<AnchorLayout::WrapBox> tableBoxes;
    if (group.hasFloatingTables) {
        for (const auto &mapping : group.paragraphs) {
            if (mapping.floatingTable)
                tableBoxes.append(tableBox(mapping));
        }
    }
    qsizetype nextTable = 0;
    qsizetype nextAnchor = 0;
    for (auto &mapping : group.paragraphs) {
        while (nextAnchor < candidates.size() && candidates.at(nextAnchor).source < mapping.source + mapping.length) {
            const auto &candidate = candidates.at(nextAnchor);
            const auto &anchor = *candidate.picture->anchor;
            if (!anchor.simplePosition && anchor.vertical.reference != AnchorReference::Page
                && anchor.vertical.reference != AnchorReference::Line
                && anchor.horizontal.reference != AnchorReference::Character) {
                placed[nextAnchor] = place(candidate);
                avoidOverlap(int(nextAnchor));
                wrapBounds[nextAnchor] = wrappingBounds(placed.at(nextAnchor));
            }
            ++nextAnchor;
        }
        if (mapping.floatingTable) {
            tableBoxes[nextTable++] = tableBox(mapping);
            continue;
        }
        if (mapping.table)
            continue;
        const auto block = mapping.projectedBlock;
        const auto original = layout->blockBoundingRect(block);
        const auto intersectsParagraph = [&](const QRectF &bounds) {
            return !bounds.isNull() && bounds.top() < original.bottom() && bounds.bottom() > original.top();
        };
        const bool wrapsTable = !QTextCursor(block).currentTable()
            && std::ranges::any_of(tableBoxes, [&](const auto &box) { return intersectsParagraph(box.bounds); });
        if (!wrapsTable && std::ranges::none_of(wrapBounds, intersectsParagraph))
            continue;
        const auto *table = QTextCursor(block).currentTable();
        std::optional<QTextTableCell> cell;
        if (table) {
            const auto hit = table->cellAt(block.position());
            if (hit.isValid())
                cell = hit;
        }
        QList<PlacedPicture> obstacles;
        bool wrapsParagraph = wrapsTable;
        for (int i = 0; i < candidates.size(); ++i) {
            const auto &picture = placed.at(i);
            if (picture.picture->anchor->wrap == PictureWrap::None
                || candidates.at(i).cell != cell)
                continue;
            obstacles.append(picture);
            wrapsParagraph |= intersectsParagraph(wrapBounds.at(i));
        }
        mapping.affectedByPictureWrap = wrapsParagraph;
        if (!mapping.affectedByPictureWrap || block.length() <= 1)
            continue;
        const auto format = block.blockFormat();
        const qreal x = table ? original.left() : body.left();
        const qreal width = cell ? tableLayout.cellContentWidth(*table, *cell) : body.width();
        const auto paragraph = QRectF(x + format.leftMargin(), original.top(),
                                      qMax(1.0, width - format.leftMargin() - format.rightMargin()), original.height());
        const QList<AnchorLayout::WrapBox> boxes = table ? QList<AnchorLayout::WrapBox>{} : tableBoxes;
        const auto insertions = AnchorFlow::reflow(block, paragraph, body, pageHeight, obstacles, boxes, m_device);
        if (insertions.isEmpty())
            continue;

        QTextCursor cursor(block);
        cursor.beginEditBlock();
        auto flowed = format;
        flowed.setNonBreakableLines(true);
        flowed.setAlignment(Qt::AlignLeft);
        cursor.setBlockFormat(flowed);
        auto before = mapping.insertions;
        LayoutGroup::WrappedParagraph wrapped{&mapping, format, mapping.insertions, {}};
        const int projectedStart = mapping.projectedPosition();
        int added = 0;
        for (const auto &insertion : insertions) {
            const int source = mapping.sourceOffset(insertion.offset);
            const int projected = insertion.offset + added;
            cursor.setPosition(projectedStart + projected);
            AnchorFlow::insert(cursor, insertion);
            const int count = cursor.position() - projectedStart - projected;
            wrapped.addedRanges.append({projected, count});
            for (int i = 0; i < count; ++i)
                before.append({source, projected + i});
            for (qsizetype i = 0; i < mapping.insertions.size(); ++i) {
                if (mapping.insertions.at(i).projected >= insertion.offset)
                    before[i].projected += count;
            }
            added += count;
        }
        std::ranges::stable_sort(before, {}, &PositionMapping::InsertedCharacter::projected);
        mapping.insertions = std::move(before);
        group.wrappedParagraphs.append(std::move(wrapped));
        cursor.endEditBlock();
    }
    for (int i = 0; i < placed.size(); ++i) {
        const auto &anchor = *placed.at(i).picture->anchor;
        if (anchor.wrap == PictureWrap::None && !anchor.simplePosition
            && anchor.vertical.reference != AnchorReference::Page) {
            placed[i] = place(candidates.at(i));
            avoidOverlap(i);
        }
    }
    std::ranges::stable_sort(placed, byLayer);
    return placed;
}
