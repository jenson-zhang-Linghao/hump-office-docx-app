#include "editor/PagedEditor.h"

#include <cmath>

void PagedEditor::insertShape(ShapePreset preset, const QString &name)
{
    finishComposition();
    if (!canPaste()) {
        emit editBlocked();
        return;
    }
    if (hasSelection()) {
        m_cursor.setPosition(m_selection.end());
        m_selection.clearFlow();
    }
    Drawing drawing;
    drawing.name = name;
    drawing.lockAspect = false;
    drawing.size = preset == ShapePreset::Line ? QSizeF(144, 4) : QSizeF(144, 80);
    drawing.shape.emplace();
    drawing.shape->preset = preset;
    if (preset == ShapePreset::Line)
        drawing.shape->fill = QColor();
    insertDrawing(std::move(drawing), true);
}

std::optional<GraphicShape> PagedEditor::selectedShape() const
{
    const auto drawing = selectedPicture();
    return drawing && canCut() ? drawing->shape : std::nullopt;
}

void PagedEditor::setShapeColor(bool outline, const QColor &color)
{
    finishComposition();
    const auto drawing = selectedPicture();
    if (!drawing || !drawing->shape || !canCut())
        return;
    auto changed = std::make_shared<Drawing>(*drawing);
    auto &paint = outline ? changed->shape->outline : changed->shape->fill;
    if (paint != color) {
        paint = color;
        replaceSelectedPicture(changed);
    }
}

void PagedEditor::setShapeOutlineWidth(qreal width)
{
    finishComposition();
    const auto drawing = selectedPicture();
    if (!drawing || !drawing->shape || !canCut() || !std::isfinite(width) || width <= 0
        || drawing->shape->outlineWidth == width)
        return;
    auto changed = std::make_shared<Drawing>(*drawing);
    changed->shape->outlineWidth = width;
    replaceSelectedPicture(changed);
}
