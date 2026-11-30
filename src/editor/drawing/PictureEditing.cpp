#include "editor/PagedEditor.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "layout/drawing/PictureGeometry.h"
#include "layout/drawing/ShapeGeometry.h"
#include "ui/contextmenu/ContextMenuAppearance.h"
#include "ui/drawing/PicturePositionDialog.h"
#include "ui/drawing/PictureSizeDialog.h"
#include "ui/drawing/ShapeMenus.h"

#include <QApplication>
#include <QCursor>
#include <QFontMetricsF>
#include <QMenu>
#include <QPainter>
#include <QtMath>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

PictureRef PagedEditor::selectedPicture() const
{
    if (m_selection.hasCellSelection())
        return {};
    const auto start = m_selection.start();
    const auto end = m_selection.end();
    if (end - start != 1 || m_document.characterAt(start) != QChar::ObjectReplacementCharacter)
        return {};
    auto cursor = m_cursor;
    cursor.setPosition(end);
    return PictureObject::fromFormat(cursor.charFormat());
}

void PagedEditor::selectPicture(int position)
{
    m_selection.selectSpan(position, position + 1);
}

QSizeF PagedEditor::inlinePictureLimit(const QTextCursor &cursor) const
{
    const auto &pages = m_layout.pages();
    QSizeF limit;
    if (!pages.isEmpty())
        limit = pages.at(m_layout.locateCursor(cursor.position()).page).body.size();
    const auto cellWidth = m_layout.cellContentWidth(cursor.position());
    if (cellWidth > 0)
        limit.setWidth(cellWidth);
    const auto paragraph = cursor.blockFormat();
    if (limit.width() > 0)
        limit.setWidth(qMax(1.0, limit.width() - paragraph.leftMargin() - paragraph.rightMargin()
                                           - qMax(0.0, paragraph.textIndent())));
    if (limit.height() > 0)
        limit.setHeight(qMax(1.0, limit.height() - QFontMetricsF(m_document.defaultFont(), &m_layoutDevice).height()
                                            - paragraph.topMargin() - paragraph.bottomMargin()));
    return limit;
}

void PagedEditor::insertPicture(QImage image, const QString &name)
{
    if (image.isNull())
        return;
    const auto size = image.deviceIndependentSize();
    insertDrawing(Drawing{std::move(image), size, name, {}}, false);
}

void PagedEditor::insertDrawing(Drawing drawing, bool select)
{
    finishComposition();
    if (!canPaste()) {
        emit editBlocked();
        return;
    }

    auto target = m_cursor;
    if (hasSelection())
        target.setPosition(m_selection.start());
    drawing.size = PictureGeometry::fittedSize(drawing.size, inlinePictureLimit(target));
    const auto picture = std::make_shared<const Drawing>(std::move(drawing));
    auto format = target.charFormat();
    if (PictureObject::fromFormat(format)) {
        format = PictureObject::textFormat(format);
        format.clearProperty(DocumentAdapter::SourceRun);
    }

    m_cursor.beginEditBlock();
    if (hasSelection())
        m_selection.remove();
    PictureObject::insert(m_cursor, picture, format);
    m_cursor.endEditBlock();
    if (select)
        selectPicture(m_cursor.position() - 1);
    cursorChanged();
}

void PagedEditor::setPictureWrapping(std::optional<PictureWrap> wrap, bool behind)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return;
    if ((!wrap && !picture->anchor) || (wrap && picture->anchor && picture->anchor->wrap == *wrap
                                        && picture->anchor->behind == behind))
        return;

    const int position = m_selection.start();
    auto updated = std::make_shared<Picture>(*picture);
    if (!wrap) {
        updated->anchor.reset();
    } else {
        if (!updated->anchor) {
            updated->anchor = PictureAnchor{};
            auto &anchor = *updated->anchor;
            const auto location = m_layout.locateCursor(position);
            const auto &page = m_layout.pages().at(location.page);
            anchor.horizontal.offset = qBound(0.0, location.rect.left() - page.body.left(),
                                               qMax(0.0, page.body.width() - picture->size.width()));
            if (isInTable()) {
                anchor.horizontal.offset = 0;
            } else {
                const auto lines = m_layout.linesForParagraph(position);
                if (!lines.isEmpty() && lines.first().pageIndex == location.page)
                    anchor.vertical.offset = location.rect.top() - lines.first().box.top();
            }
            anchor.distance = QMarginsF(8, 0, 8, 0);
        }
        updated->anchor->wrap = *wrap;
        updated->anchor->behind = behind;
        if (updated->shape && updated->anchor->polygon.isEmpty()
            && (*wrap == PictureWrap::Tight || *wrap == PictureWrap::Through)
            && updated->shape->preset != ShapePreset::Line) {
            const QRectF frame(QPointF(), updated->size);
            const auto path = ShapeGeometry::path(updated->shape->preset, frame);
            updated->anchor->polygon = QTransform().scale(21600 / frame.width(), 21600 / frame.height())
                .map(path.toFillPolygon());
        }
    }
    replaceSelectedPicture(updated);
}

void PagedEditor::replaceSelectedPicture(const PictureRef &picture, int destination)
{
    int position = m_selection.start();
    selectPicture(position);
    const auto format = m_cursor.charFormat();
    m_cursor.beginEditBlock();
    if (destination >= 0 && destination != position) {
        auto target = m_cursor;
        target.setPosition(destination);
        m_cursor.removeSelectedText();
        position = target.position();
        m_cursor.setPosition(position);
    }
    PictureObject::insert(m_cursor, picture, format);
    m_cursor.endEditBlock();
    selectPicture(position);
    cursorChanged();
}

void PagedEditor::addPictureActions(QMenu &menu)
{
    if (const auto selected = selectedPicture(); selected && canCut()) {
        using ContextMenuAppearance::icon;
        auto *wrapping = menu.addMenu(icon(ContextMenuAppearance::Symbol::Wrap), u"文字环绕"_s);
        const auto mode = [&](const QString &label, std::optional<PictureWrap> wrap, bool behind = false) {
            auto *action = wrapping->addAction(label, this, [this, wrap, behind] { setPictureWrapping(wrap, behind); });
            action->setCheckable(true);
            action->setChecked(wrap ? selected->anchor && selected->anchor->wrap == *wrap
                                               && selected->anchor->behind == behind : !selected->anchor);
        };
        mode(u"嵌入型"_s, std::nullopt);
        mode(u"四周型"_s, PictureWrap::Square);
        mode(u"紧密型"_s, PictureWrap::Tight);
        mode(u"穿越型"_s, PictureWrap::Through);
        mode(u"上下型"_s, PictureWrap::TopAndBottom);
        mode(u"衬于文字下方"_s, PictureWrap::None, true);
        mode(u"浮于文字上方"_s, PictureWrap::None);
        menu.addSeparator();
        if (selected->shape && selected->shape->text)
            menu.addAction(icon(u"textBox"), u"编辑文本框文字…"_s, this, &PagedEditor::editSelectedTextBox);
        menu.addAction(icon(u"picture"), selected->shape ? u"形状大小…"_s : u"图片大小…"_s,
                       this, &PagedEditor::showPictureSizeDialog);
        addPictureRotationActions(*menu.addMenu(icon(u"undo"), u"旋转与翻转"_s));
        if (selected->shape) {
            if (selected->shape->preset != ShapePreset::Line)
                ShapeMenus::populatePaintMenu(*menu.addMenu(icon(u"paraShading"), u"形状填充"_s), *this, false);
            ShapeMenus::populatePaintMenu(*menu.addMenu(icon(u"border"), u"形状轮廓"_s), *this, true);
        }
        if (selected->anchor) {
            menu.addAction(icon(u"alignObjects"), selected->shape ? u"形状位置…"_s : u"图片位置…"_s, this, [this, selected] {
                if (const auto anchor = editPicturePosition(this, *selected->anchor); anchor && anchor != selected->anchor) {
                    auto updated = std::make_shared<Picture>(*selected);
                    updated->anchor = anchor;
                    replaceSelectedPicture(updated);
                }
            });
        }
    }
}

int PagedEditor::pictureAt(QPointF point, bool includeBehind) const
{
    const auto &pages = m_layout.pages();
    if (pages.isEmpty())
        return -1;
    const int page = pageAtViewportY(point.y());
    const auto local = (point - pageOrigin(page)) / scale();
    const auto contains = [&](const QRectF &rect, const Drawing &drawing) {
        auto point = PictureGeometry::rotationAround(rect.center(), -drawing.rotation).map(local);
        if (!drawing.shape || drawing.shape->preset != ShapePreset::Line)
            return rect.contains(point);
        if (drawing.flipHorizontal)
            point.setX(2 * rect.center().x() - point.x());
        if (drawing.flipVertical)
            point.setY(2 * rect.center().y() - point.y());
        QPainterPathStroker hit;
        hit.setWidth(qMax(drawing.shape->outlineWidth, 10 / scale()));
        return hit.createStroke(ShapeGeometry::path(ShapePreset::Line, rect)).contains(point);
    };
    const auto &pictures = pages.at(page).pictures;
    const auto floatingAt = [&](bool behind) {
        for (auto it = pictures.crbegin(); it != pictures.crend(); ++it) {
            if (it->picture->anchor->behind != behind)
                continue;
            if (behind && !includeBehind && (it->position != m_selection.start() || selectedPicture() != it->picture))
                continue;
            if ((it->clip.isNull() || it->clip.contains(local)) && contains(it->rect, *it->picture))
                return it->position;
        }
        return -1;
    };
    if (const int front = floatingAt(false); front >= 0)
        return front;
    const int hit = positionAt(point);
    for (int position : {hit, hit - 1}) {
        if (position < 0 || m_document.characterAt(position) != QChar::ObjectReplacementCharacter)
            continue;
        const auto geometry = m_layout.locateInlinePicture(position);
        if (geometry.page != page || geometry.rect.isEmpty())
            continue;
        auto cursor = m_cursor;
        cursor.setPosition(position + 1);
        if (const auto picture = PictureObject::fromFormat(cursor.charFormat());
            picture && contains(geometry.rect, *picture))
            return position;
    }
    return floatingAt(true);
}

std::optional<PagedEditor::PictureLocation> PagedEditor::selectedPictureLocation() const
{
    const auto picture = selectedPicture();
    if (!picture)
        return {};
    const int position = m_selection.start();
    if (!picture->anchor) {
        const auto geometry = m_layout.locateInlinePicture(position);
        if (!geometry.rect.isEmpty())
            return PictureLocation{geometry.rect, {}, geometry.page, geometry.page};
        return {};
    }
    const auto &pages = m_layout.pages();
    for (int page = 0; page < pages.size(); ++page) {
        for (const auto &placed : pages.at(page).pictures) {
            if (placed.position == position)
                return PictureLocation{placed.rect, placed.clip, page, placed.referencePage};
        }
    }
    return {};
}

QSizeF PagedEditor::pictureSizeLimit(const Picture &picture, const PictureLocation &location) const
{
    if (!picture.anchor)
        return inlinePictureLimit(m_cursor);
    const auto &page = m_layout.pages().at(location.page);
    return location.clip.isNull() ? page.paper : location.clip.size();
}

bool PagedEditor::canTransformPicture() const
{
    return selectedPicture() && canCut();
}

void PagedEditor::showPictureSizeDialog()
{
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return;
    if (const auto settings = editPictureSize(this, *picture))
        setPictureSize(settings->size, settings->lockAspect);
}

void PagedEditor::addPictureRotationActions(QMenu &menu)
{
    const auto command = [&](const QString &label, PictureTransform operation) {
        menu.addAction(label, this, [this, operation] { transformPicture(operation); });
    };
    command(u"向右旋转 90°"_s, PictureTransform::RotateRight);
    command(u"向左旋转 90°"_s, PictureTransform::RotateLeft);
    command(u"水平翻转"_s, PictureTransform::FlipHorizontal);
    command(u"垂直翻转"_s, PictureTransform::FlipVertical);
    menu.addSeparator();
    command(u"重置旋转与翻转"_s, PictureTransform::Reset);
}

void PagedEditor::setPictureSize(QSizeF size, bool lockAspect)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!picture || !canCut() || size.isEmpty() || !std::isfinite(size.width()) || !std::isfinite(size.height()))
        return;
    auto updated = std::make_shared<Picture>(*picture);
    updated->lockAspect = lockAspect;
    if (size != picture->size) {
        if (const auto location = selectedPictureLocation())
            size = PictureGeometry::fittedSize(size, pictureSizeLimit(*picture, *location), picture->rotation);
        updated->size = size;
    }
    if (updated->size != picture->size || updated->lockAspect != picture->lockAspect)
        replaceSelectedPicture(updated);
}

void PagedEditor::transformPicture(PictureTransform operation)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return;
    auto updated = std::make_shared<Picture>(*picture);
    switch (operation) {
    case PictureTransform::RotateRight: updated->rotation = PictureGeometry::normalizedAngle(picture->rotation + 90); break;
    case PictureTransform::RotateLeft: updated->rotation = PictureGeometry::normalizedAngle(picture->rotation - 90); break;
    case PictureTransform::FlipHorizontal: updated->flipHorizontal = !picture->flipHorizontal; break;
    case PictureTransform::FlipVertical: updated->flipVertical = !picture->flipVertical; break;
    case PictureTransform::Reset:
        updated->rotation = 0;
        updated->flipHorizontal = false;
        updated->flipVertical = false;
        break;
    }
    if (updated->rotation != picture->rotation || updated->flipHorizontal != picture->flipHorizontal
        || updated->flipVertical != picture->flipVertical)
        replaceSelectedPicture(updated);
}

void PagedEditor::updatePictureCursor(QPointF point)
{
    if (m_formatPainterActive) {
        viewport()->setCursor(Qt::CrossCursor);
        return;
    }
    auto shape = Qt::IBeamCursor;
    if (m_pictureDrag) {
        if (const auto handle = m_pictureDrag->handle)
            shape = *handle == PictureHandle::Rotate ? Qt::ClosedHandCursor
                                                    : PictureHandles::cursorShape(*handle, m_pictureDrag->rotation);
        else
            shape = Qt::SizeAllCursor;
    } else if (!m_selecting && viewport()->rect().contains(point.toPoint())) {
        if (const auto picture = selectedPicture(); picture && canCut()) {
            if (const auto location = selectedPictureLocation()) {
                const auto rect = toViewport({location->page, location->rect});
                if (const auto handle = PictureHandles::at(point, rect, picture->rotation))
                    shape = PictureHandles::cursorShape(*handle, picture->rotation);
            }
        }
        if (shape == Qt::IBeamCursor) {
            if (const int position = pictureAt(point); position >= 0) {
                auto range = m_cursor;
                range.setPosition(position);
                range.setPosition(position + 1, QTextCursor::KeepAnchor);
                if (editableRange(range))
                    shape = Qt::SizeAllCursor;
            }
        }
    }
    if (viewport()->cursor().shape() != shape)
        viewport()->setCursor(shape);
}

bool PagedEditor::beginPictureControlDrag(QPointF point)
{
    const auto picture = selectedPicture();
    if (!picture || !canCut())
        return false;
    const auto location = selectedPictureLocation();
    if (!location)
        return false;
    const auto handle = PictureHandles::at(point, toViewport({location->page, location->rect}), picture->rotation);
    if (!handle)
        return false;
    m_pictureDrag = PictureDrag{picture, *location, point, handle, pictureSizeLimit(*picture, *location),
                                location->rect, picture->rotation};
    return true;
}

void PagedEditor::updatePictureDrag(QPointF point, Qt::KeyboardModifiers modifiers)
{
    auto &drag = *m_pictureDrag;
    const auto delta = point - drag.press;
    if (!drag.moved && delta.manhattanLength() < QApplication::startDragDistance())
        return;
    if (drag.location.page >= m_layout.pages().size() || selectedPicture() != drag.picture) {
        m_pictureDrag.reset();
        m_pictureScroll.stop();
        viewport()->update();
        return;
    }
    const auto &rect = drag.location.rect;
    if (drag.handle == PictureHandle::Rotate) {
        const auto center = toViewport({drag.location.page, rect}).center();
        const auto angle = [](QPointF direction) { return qRadiansToDegrees(std::atan2(direction.y(), direction.x())); };
        const auto snapped = modifiers.testFlag(Qt::ShiftModifier) ? 15.0 : 0.1;
        const auto rotation = drag.picture->rotation + angle(point - center) - angle(drag.press - center);
        drag.rotation = PictureGeometry::normalizedAngle(std::round(rotation / snapped) * snapped);
    } else if (drag.handle) {
        drag.preview = PictureHandles::resize(rect, *drag.handle, delta / scale(), drag.rotation,
                                             drag.picture->lockAspect, drag.limit);
        if (const auto &anchor = drag.picture->anchor; anchor && !anchor->simplePosition) {
            // Keep explicitly aligned anchors aligned when their extent changes.
            const auto axisShift = [](AnchorAlignment alignment, qreal change, bool insideAtStart) {
                if (alignment == AnchorAlignment::Center)
                    return change / 2;
                if (alignment == AnchorAlignment::End || (alignment == AnchorAlignment::Inside && !insideAtStart)
                    || (alignment == AnchorAlignment::Outside && insideAtStart))
                    return change;
                return 0.0;
            };
            if (anchor->horizontal.alignment != AnchorAlignment::Offset)
                drag.preview.moveLeft(rect.left() + axisShift(anchor->horizontal.alignment,
                    rect.width() - drag.preview.width(), drag.location.page % 2 == 0));
            if (anchor->vertical.alignment != AnchorAlignment::Offset)
                drag.preview.moveTop(rect.top() + axisShift(anchor->vertical.alignment, rect.height() - drag.preview.height(), true));
        }
    } else {
        updatePictureMove(drag, point);
    }
    drag.moved = true;
    viewport()->update();
}

void PagedEditor::finishPictureDrag(QPointF point, Qt::KeyboardModifiers modifiers)
{
    updatePictureDrag(point, modifiers);
    const auto drag = std::exchange(m_pictureDrag, {});
    m_pictureScroll.stop();
    if (!drag || !drag->moved || !canCut() || selectedPicture() != drag->picture) {
        viewport()->update();
        return;
    }
    if (!drag->handle) {
        finishPictureMove(*drag, point);
        viewport()->update();
        return;
    }
    if (drag->preview == drag->location.rect && drag->rotation == drag->picture->rotation) {
        viewport()->update();
        return;
    }
    auto updated = std::make_shared<Picture>(*drag->picture);
    if (drag->handle == PictureHandle::Rotate) {
        updated->rotation = drag->rotation;
    } else {
        updated->size = drag->preview.size();
        if (auto &anchor = updated->anchor; anchor) {
            const auto delta = drag->preview.topLeft() - drag->location.rect.topLeft();
            if (anchor->simplePosition) {
                *anchor->simplePosition += delta;
            } else {
                if (anchor->horizontal.alignment == AnchorAlignment::Offset)
                    anchor->horizontal.offset += delta.x();
                if (anchor->vertical.alignment == AnchorAlignment::Offset)
                    anchor->vertical.offset += delta.y();
            }
        }
    }
    replaceSelectedPicture(updated);
}

void PagedEditor::drawPictureControls(QPainter &painter) const
{
    if (m_pictureDrag && m_pictureDrag->moved) {
        const auto &drag = *m_pictureDrag;
        const auto rect = toViewport({drag.handle ? drag.location.page : drag.previewPage, drag.preview});
        if (!drag.handle) {
            painter.save();
            painter.setOpacity(0.55);
            PictureGeometry::paint(painter, rect, *drag.picture);
            painter.restore();
        }
        PictureHandles::paint(painter, rect, drag.rotation);
    } else if (const auto picture = selectedPicture(); picture && canCut()) {
        if (const auto location = selectedPictureLocation())
            PictureHandles::paint(painter, toViewport({location->page, location->rect}), picture->rotation);
    }
}
