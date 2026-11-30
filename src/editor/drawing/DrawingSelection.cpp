#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"

#include <QScrollBar>
#include <algorithm>
#include <limits>

QList<PagedEditor::DrawingEntry> PagedEditor::drawingEntries() const
{
    QList<DrawingEntry> entries;
    for (auto block = m_document.begin(); block.isValid(); block = block.next()) {
        for (auto item = block.begin(); !item.atEnd(); ++item) {
            const auto fragment = item.fragment();
            const auto drawing = PictureObject::fromFormat(fragment.charFormat());
            if (!drawing)
                continue;
            auto cursor = m_cursor;
            for (int position = fragment.position(); position < fragment.position() + fragment.length(); ++position) {
                cursor.setPosition(position);
                cursor.setPosition(position + 1, QTextCursor::KeepAnchor);
                entries.append({position, drawing, m_selection.contains(position), editableRange(cursor)});
            }
        }
    }
    std::ranges::stable_sort(entries, [](const DrawingEntry &a, const DrawingEntry &b) {
        if (a.drawing->anchor.has_value() != b.drawing->anchor.has_value())
            return a.drawing->anchor.has_value();
        if (a.drawing->anchor) {
            if (a.drawing->anchor->behind != b.drawing->anchor->behind)
                return !a.drawing->anchor->behind;
            if (a.drawing->anchor->zOrder != b.drawing->anchor->zOrder)
                return a.drawing->anchor->zOrder > b.drawing->anchor->zOrder;
        }
        return a.position > b.position;
    });
    return entries;
}

QTextCursor PagedEditor::drawingCursor(int position)
{
    if (position < 0 || position >= m_document.characterCount() - 1
        || m_document.characterAt(position) != QChar::ObjectReplacementCharacter)
        return {};
    QTextCursor cursor(&m_document);
    cursor.setPosition(position);
    cursor.setPosition(position + 1, QTextCursor::KeepAnchor);
    return PictureObject::fromFormat(cursor.charFormat()) ? cursor : QTextCursor();
}

void PagedEditor::selectDrawingFromPane(int position)
{
    finishComposition();
    if (drawingCursor(position).isNull())
        return;
    selectPicture(position);
    cursorChanged();
    if (const auto location = selectedPictureLocation()) {
        const auto center = toViewport({location->page, location->rect}).center();
        if (!viewport()->rect().contains(center.toPoint()))
            verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(center.y() - viewport()->height() / 2));
    }
}

void PagedEditor::setDrawingHidden(int position, bool hidden)
{
    finishComposition();
    auto cursor = drawingCursor(position);
    if (cursor.isNull() || !editableRange(cursor))
        return;
    const auto drawing = PictureObject::fromFormat(cursor.charFormat());
    if (drawing->hidden == hidden)
        return;
    auto changed = std::make_shared<Drawing>(*drawing);
    changed->hidden = hidden;
    cursor.beginEditBlock();
    PictureObject::insert(cursor, changed, cursor.charFormat());
    cursor.endEditBlock();
    selectPicture(position);
    cursorChanged(false);
}

void PagedEditor::moveDrawingLayer(int position, int direction, bool extreme)
{
    finishComposition();
    if (direction != -1 && direction != 1)
        return;
    auto entries = drawingEntries();
    const auto found = std::ranges::find(entries, position, &DrawingEntry::position);
    if (found == entries.end() || !found->editable)
        return;
    auto selection = *found;
    const bool inlinePicture = !selection.drawing->anchor;
    if (inlinePicture && (m_selection.start() != position || selectedPicture() != selection.drawing))
        return;
    const bool behind = !inlinePicture && selection.drawing->anchor->behind;
    entries.removeIf([behind](const DrawingEntry &entry) {
        return !entry.drawing->anchor || entry.drawing->anchor->behind != behind;
    });
    if (inlinePicture) {
        auto drawing = std::make_shared<Picture>(*selection.drawing);
        drawing->anchor = pictureAnchorForSelection(*drawing);
        if (drawing->shape && drawing->shape->text)
            drawing->anchor->wrap = PictureWrap::None;
        if (!entries.isEmpty()) {
            const auto front = entries.first().drawing->anchor->zOrder;
            drawing->anchor->zOrder = front < std::numeric_limits<quint32>::max() ? front + 1 : front;
        }
        selection.drawing = drawing;
        entries.prepend(selection);
    }
    const auto index = std::ranges::find(entries, position, &DrawingEntry::position) - entries.begin();
    const auto target = extreme ? (direction < 0 ? 0 : entries.size() - 1)
        : qBound<qsizetype>(0, index + direction, entries.size() - 1);
    if (target == index && !inlinePicture)
        return;

    QList<quint32> order;
    for (const auto &entry : entries)
        order.append(entry.drawing->anchor->zOrder);
    const bool hasTies = std::ranges::adjacent_find(order) != order.end();
    const auto first = hasTies ? 0 : qMin(index, target);
    const auto last = hasTies ? entries.size() - 1 : qMax(index, target);
    for (auto i = first; i <= last; ++i) {
        if (!entries.at(i).editable)
            return;
    }
    if (index != target)
        entries.move(index, target);
    auto edit = m_cursor;
    edit.beginEditBlock();
    for (auto i = first; i <= last; ++i) {
        const auto &entry = entries.at(i);
        const auto zOrder = hasTies ? quint32(entries.size() - i) : order.at(i);
        if (zOrder == entry.drawing->anchor->zOrder && !(inlinePicture && entry.position == position))
            continue;
        auto cursor = drawingCursor(entry.position);
        auto changed = std::make_shared<Drawing>(*entry.drawing);
        changed->anchor->zOrder = zOrder;
        PictureObject::insert(cursor, changed, cursor.charFormat());
    }
    edit.endEditBlock();
    selectPicture(position);
    cursorChanged(false);
}
