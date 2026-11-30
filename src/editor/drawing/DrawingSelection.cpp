#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"

#include <QScrollBar>
#include <algorithm>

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

void PagedEditor::moveDrawingLayer(int position, int direction)
{
    finishComposition();
    auto entries = drawingEntries();
    const auto selection = std::ranges::find(entries, position, &DrawingEntry::position);
    if (selection == entries.end() || !selection->drawing->anchor || !selection->editable)
        return;
    const bool behind = selection->drawing->anchor->behind;
    entries.removeIf([behind](const DrawingEntry &entry) {
        return !entry.drawing->anchor || entry.drawing->anchor->behind != behind;
    });
    const auto found = std::ranges::find(entries, position, &DrawingEntry::position);
    const auto index = found - entries.begin();
    const auto neighbor = index + direction;
    if (neighbor < 0 || neighbor >= entries.size() || !entries.at(neighbor).editable)
        return;
    std::swap(entries[index], entries[neighbor]);

    const bool canSwap = entries.at(index).drawing->anchor->zOrder != entries.at(neighbor).drawing->anchor->zOrder;
    auto edit = m_cursor;
    edit.beginEditBlock();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const auto &entry = entries.at(i);
        if (!entry.editable || (canSwap && i != index && i != neighbor))
            continue;
        const auto zOrder = canSwap ? entries.at(i == index ? neighbor : index).drawing->anchor->zOrder
                                    : quint32(entries.size() - i);
        if (zOrder == entry.drawing->anchor->zOrder)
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
