#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"
#include "layout/drawing/PictureGeometry.h"
#include "ui/drawing/PicturePositionDialog.h"

#include <algorithm>
#include <numeric>

PictureAnchor PagedEditor::pictureAnchorForSelection(const Picture &picture) const
{
    if (picture.anchor)
        return *picture.anchor;
    PictureAnchor anchor;
    const int position = m_selection.start();
    const auto location = m_layout.locateCursor(position);
    const auto &page = m_layout.pages().at(location.page);
    anchor.horizontal.offset = qBound(0.0, location.rect.left() - page.body.left(),
                                      qMax(0.0, page.body.width() - picture.size.width()));
    if (isInTable()) {
        anchor.horizontal.offset = 0;
    } else {
        const auto lines = m_layout.linesForParagraph(position);
        if (!lines.isEmpty() && lines.first().pageIndex == location.page)
            anchor.vertical.offset = location.rect.top() - lines.first().box.top();
    }
    anchor.distance = QMarginsF(8, 0, 8, 0);
    return anchor;
}

void PagedEditor::showPicturePositionDialog()
{
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return;
    if (const auto anchor = editPicturePosition(this, pictureAnchorForSelection(*picture));
        anchor && picture == selectedPicture() && anchor != picture->anchor) {
        auto updated = std::make_shared<Picture>(*picture);
        updated->anchor = anchor;
        replaceSelectedPicture(updated);
    }
}

void PagedEditor::alignPicture(AnchorReference reference, AnchorAlignment horizontal, AnchorAlignment vertical)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return;
    auto anchor = pictureAnchorForSelection(*picture);
    if (const auto location = selectedPictureLocation(); location && anchor.simplePosition) {
        anchor.horizontal = {AnchorReference::Page, AnchorAlignment::Offset, location->rect.left()};
        anchor.vertical = {AnchorReference::Page, AnchorAlignment::Offset,
            location->rect.top() + (location->page - location->referencePage) * m_layout.pages().at(location->page).paper.height()};
    }
    anchor.simplePosition.reset();
    if (horizontal != AnchorAlignment::Offset)
        anchor.horizontal = {reference, horizontal, 0};
    if (vertical != AnchorAlignment::Offset)
        anchor.vertical = {reference, vertical, 0};
    if (picture->shape && picture->shape->text && !picture->anchor)
        anchor.wrap = PictureWrap::None;
    if (anchor == picture->anchor)
        return;
    auto updated = std::make_shared<Picture>(*picture);
    updated->anchor = anchor;
    replaceSelectedPicture(updated);
}

void PagedEditor::moveSelectedPictureLayer(int direction, bool extreme)
{
    if (canTransformPicture())
        moveDrawingLayer(m_selection.start(), direction, extreme);
}

QList<PlacedPicture> PagedEditor::picturesForDistribution() const
{
    const auto selected = selectedPicture();
    if (!selected || !selected->anchor || !canCut())
        return {};
    const auto location = selectedPictureLocation();
    if (!location)
        return {};

    const auto position = m_selection.start();
    auto caret = m_cursor;
    caret.setPosition(position);
    const auto *table = caret.currentTable();
    const auto cell = table ? table->cellAt(caret) : QTextTableCell{};
    QList<PlacedPicture> candidates;
    for (const auto &placed : m_layout.pages().at(location->page).pictures) {
        if (placed.picture->anchor->behind != selected->anchor->behind || placed.clip != location->clip)
            continue;
        caret.setPosition(placed.position);
        if (caret.currentTable() != table || (table && table->cellAt(caret) != cell))
            continue;
        caret.setPosition(placed.position + 1, QTextCursor::KeepAnchor);
        if (editableRange(caret))
            candidates.append(placed);
    }
    return candidates;
}

bool PagedEditor::canDistributePictures() const
{
    return picturesForDistribution().size() >= 3;
}

void PagedEditor::distributePictures(Qt::Orientation axis)
{
    finishComposition();
    const auto pictures = picturesForDistribution();
    if (pictures.size() < 3)
        return;
    const auto location = selectedPictureLocation();
    if (!location)
        return;
    const auto &page = m_layout.pages().at(location->page);
    const bool horizontal = axis == Qt::Horizontal;
    struct Entry {
        PlacedPicture picture;
        qreal start;
        qreal length;
    };
    QList<Entry> entries;
    for (const auto &picture : pictures) {
        const auto bounds = PictureGeometry::bounds(picture.rect, picture.picture->rotation);
        entries.append({picture, horizontal ? bounds.left() : bounds.top(),
                        horizontal ? bounds.width() : bounds.height()});
    }
    std::ranges::stable_sort(entries, {}, &Entry::start);
    const qreal total = std::accumulate(entries.cbegin(), entries.cend(), 0.0,
        [](qreal sum, const Entry &entry) { return sum + entry.length; });
    const qreal gap = (entries.last().start + entries.last().length - entries.first().start - total)
        / (entries.size() - 1);

    const int selected = m_selection.start();
    auto edit = m_cursor;
    edit.beginEditBlock();
    qreal next = entries.first().start + entries.first().length + gap;
    for (qsizetype i = 1; i < entries.size() - 1; ++i) {
        const auto &entry = entries.at(i);
        const qreal delta = next - entry.start;
        next += entry.length + gap;
        if (qAbs(delta) < 0.01)
            continue;
        const auto &placed = entry.picture;
        const auto rect = placed.rect.translated(horizontal ? QPointF(delta, 0) : QPointF(0, delta));
        auto drawing = std::make_shared<Picture>(*placed.picture);
        auto &anchor = *drawing->anchor;
        const auto referenceY = (location->page - placed.referencePage) * page.paper.height();
        if (horizontal || anchor.simplePosition)
            anchor.horizontal = {AnchorReference::Page, AnchorAlignment::Offset, rect.left()};
        if (!horizontal || anchor.simplePosition)
            anchor.vertical = {AnchorReference::Page, AnchorAlignment::Offset, rect.top() + referenceY};
        anchor.simplePosition.reset();
        auto cursor = drawingCursor(placed.position);
        PictureObject::insert(cursor, drawing, cursor.charFormat());
    }
    edit.endEditBlock();
    selectPicture(selected);
    cursorChanged(false);
}
