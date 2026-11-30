#include "editor/PagedEditor.h"
#include "layout/drawing/ShapeGeometry.h"

#include <cmath>

std::optional<GraphicShape> PagedEditor::selectedShape() const
{
    const auto drawing = selectedPicture();
    return drawing && canCut() ? drawing->shape : std::nullopt;
}

void PagedEditor::editShape(const std::function<void(GraphicShape &)> &change)
{
    finishComposition();
    const auto drawing = selectedPicture();
    if (!drawing || !drawing->shape || !canCut())
        return;
    auto updated = std::make_shared<Drawing>(*drawing);
    change(*updated->shape);
    if (*updated->shape == *drawing->shape)
        return;
    if (auto &anchor = updated->anchor; anchor && updated->shape->preset != drawing->shape->preset
        && (anchor->wrap == PictureWrap::Tight || anchor->wrap == PictureWrap::Through)) {
        const auto path = ShapeGeometry::path(updated->shape->preset, QRectF(0, 0, 21600, 21600));
        anchor->polygon = path.toFillPolygon();
    }
    replaceSelectedPicture(updated);
}

void PagedEditor::setShapePreset(ShapePreset preset)
{
    editShape([preset](GraphicShape &shape) {
        if (preset != ShapePreset::Line)
            shape.preset = preset;
    });
}

void PagedEditor::setShapeStyle(const QColor &fill, const QColor &outline, qreal width)
{
    editShape([&](GraphicShape &shape) {
        shape.fill = fill;
        shape.outline = outline;
        shape.outlineWidth = width;
    });
}

void PagedEditor::setShapeColor(bool outline, const QColor &color)
{
    editShape([&](GraphicShape &shape) { (outline ? shape.outline : shape.fill) = color; });
}

void PagedEditor::setShapeOutlineWidth(qreal width)
{
    if (std::isfinite(width) && width > 0)
        editShape([width](GraphicShape &shape) { shape.outlineWidth = width; });
}

void PagedEditor::setShapeTextDirection(TextBoxDirection direction)
{
    editShape([direction](GraphicShape &shape) {
        if (shape.preset == ShapePreset::Line)
            return;
        if (!shape.text)
            shape.text.emplace();
        shape.text->direction = direction;
    });
}

void PagedEditor::setShapeTextAlignment(Qt::Alignment alignment)
{
    editShape([alignment](GraphicShape &shape) {
        if (shape.preset == ShapePreset::Line)
            return;
        if (!shape.text)
            shape.text.emplace();
        shape.text->verticalAlignment = alignment;
    });
}
