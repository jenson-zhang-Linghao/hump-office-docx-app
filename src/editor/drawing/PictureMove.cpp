#include "editor/PagedEditor.h"
#include "layout/drawing/PictureGeometry.h"

#include <QScrollBar>
#include <limits>

namespace {
constexpr int ScrollEdge = 36;
}

void PagedEditor::beginPictureMove(QPointF point)
{
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return;
    if (const auto location = selectedPictureLocation()) {
        const auto grabOffset = (point - pageOrigin(location->page)) / scale() - location->rect.topLeft();
        m_pictureDrag = PictureDrag{picture, *location, point, {}, {}, location->rect, picture->rotation,
                                    false, location->page, grabOffset, point};
    }
}

void PagedEditor::updatePictureMove(PictureDrag &drag, QPointF point)
{
    const auto &rect = drag.location.rect;
    const auto &pages = m_layout.pages();
    const bool insideCell = !drag.location.clip.isNull();
    drag.previewPage = insideCell ? drag.location.page : pageAtViewportY(point.y());
    if (!pages.at(drag.previewPage).hasBody())
        drag.previewPage = drag.previewPage + 1 < pages.size() ? drag.previewPage + 1 : drag.location.page;
    const auto &page = pages.at(drag.previewPage);
    const auto area = insideCell ? drag.location.clip : QRectF(QPointF(), page.paper);
    const auto bounds = PictureGeometry::bounds(rect, drag.rotation);
    const auto topLeft = (point - pageOrigin(drag.previewPage)) / scale() - drag.grabOffset;
    const auto desired = topLeft - rect.topLeft();
    const auto dx = qBound(area.left() - bounds.left(), desired.x(),
                           qMax(area.left() - bounds.left(), area.right() - bounds.right()));
    const auto minimumY = qMax(area.top() - bounds.top(), -rect.top());
    const auto dy = qBound(minimumY, desired.y(), qMax(minimumY, area.bottom() - bounds.bottom()));
    drag.preview = rect.translated(dx, dy);
    drag.pointer = point;
    const bool atEdge = point.y() < ScrollEdge || point.y() > viewport()->height() - ScrollEdge;
    if (!insideCell && atEdge) {
        if (!m_pictureScroll.isActive())
            m_pictureScroll.start();
    } else {
        m_pictureScroll.stop();
    }
}

void PagedEditor::finishPictureMove(const PictureDrag &drag, QPointF point)
{
    if (!viewport()->rect().contains(point.toPoint()))
        return;
    const int source = m_selection.start();
    const auto &pages = m_layout.pages();
    const auto local = (point - pageOrigin(drag.previewPage)) / scale();
    auto target = m_cursor;
    target.setPosition(source);
    const bool sourceInCell = target.currentTable();
    if (!drag.picture->anchor && sourceInCell) {
        // An inline picture in a table remains part of the destination cell's text.
        target.setPosition(m_layout.positionAt(drag.previewPage, local, source));
        if (target.currentTable() && editableRange(target) && target.position() != source
            && target.position() != source + 1)
            replaceSelectedPicture(drag.picture, target.position());
        return;
    }
    if (drag.previewPage == drag.location.page && drag.preview == drag.location.rect)
        return;

    auto updated = std::make_shared<Picture>(*drag.picture);
    if (!updated->anchor) {
        updated->size = drag.location.rect.size();
        updated->anchor = PictureAnchor{};
        updated->anchor->distance = QMarginsF(8, 0, 8, 0);
    }
    auto &anchor = *updated->anchor;
    int referencePage = drag.picture->anchor ? drag.location.referencePage
        : m_layout.locateCursor(target.block().position()).page;
    if (!sourceInCell && !anchor.locked && drag.previewPage != referencePage) {
        // Move the anchor with the picture when the destination has an editable paragraph.
        QTextCursor landing(&m_document);
        landing.setPosition(m_layout.positionAt(drag.previewPage, local, source));
        const auto candidate = [&](const QTextBlock &block) {
            QTextCursor at(block);
            return !at.currentTable() && editableRange(at) && m_layout.locateCursor(at.position()).page == drag.previewPage;
        };
        auto block = landing.block();
        if (!candidate(block)) {
            qreal best = std::numeric_limits<qreal>::infinity();
            for (auto other = m_document.begin(); other.isValid(); other = other.next()) {
                if (!candidate(other))
                    continue;
                const auto caret = m_layout.locateCursor(other.position());
                const auto distance = qAbs(caret.rect.top() - local.y());
                if (distance < best) {
                    best = distance;
                    block = other;
                }
            }
        }
        if (candidate(block)) {
            target.setPosition(block.position());
            referencePage = drag.previewPage;
        }
    }
    const auto &page = pages.at(drag.previewPage);
    if (page.group != pages.at(referencePage).group)
        return;
    anchor.simplePosition.reset();
    anchor.horizontal = {AnchorReference::Page, AnchorAlignment::Offset, drag.preview.left()};
    anchor.vertical = {AnchorReference::Page, AnchorAlignment::Offset,
                       drag.preview.top() + (drag.previewPage - referencePage) * page.paper.height()};
    replaceSelectedPicture(updated, target.position());
}

void PagedEditor::scrollPictureDrag()
{
    if (!m_pictureDrag) {
        m_pictureScroll.stop();
        return;
    }
    const auto point = m_pictureDrag->pointer;
    const auto bottom = viewport()->height() - ScrollEdge;
    const auto speed = point.y() < ScrollEdge ? point.y() - ScrollEdge : point.y() > bottom ? point.y() - bottom : 0;
    auto *bar = verticalScrollBar();
    const int before = bar->value();
    bar->setValue(before + qRound(qBound(-48.0, speed, 48.0)));
    if (bar->value() != before)
        updatePictureDrag(point, Qt::NoModifier);
    else
        m_pictureScroll.stop();
}
