#include "ui/drawing/ShapeMenus.h"

#include "editor/PagedEditor.h"
#include "layout/drawing/ShapeGeometry.h"

#include <QColorDialog>
#include <QMenu>
#include <QPainter>

namespace ShapeMenus {
using namespace Qt::StringLiterals;

void populateInsertMenu(QMenu &menu, PagedEditor &editor)
{
    const auto icon = [](ShapePreset preset) {
        QPixmap pixmap(24, 24);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        GraphicShape shape;
        shape.preset = preset;
        const auto rect = preset == ShapePreset::Line ? QRectF(4, 6, 16, 12) : QRectF(3, 4, 18, 16);
        ShapeGeometry::paint(painter, rect, shape);
        painter.end();
        return QIcon(pixmap);
    };
    const auto add = [&](ShapePreset preset, const QString &label) {
        menu.addAction(icon(preset), label, &editor, [&editor, preset, label] {
            editor.insertShape(preset, label);
            editor.setFocus();
        });
    };
    menu.setIcon(icon(ShapePreset::Diamond));
    add(ShapePreset::Line, u"直线"_s);
    menu.addSeparator();
    add(ShapePreset::Rectangle, u"矩形"_s);
    add(ShapePreset::RoundedRectangle, u"圆角矩形"_s);
    add(ShapePreset::Ellipse, u"椭圆"_s);
    add(ShapePreset::Triangle, u"等腰三角形"_s);
    add(ShapePreset::Diamond, u"菱形"_s);
    add(ShapePreset::Parallelogram, u"平行四边形"_s);
    add(ShapePreset::Trapezoid, u"梯形"_s);
    add(ShapePreset::Pentagon, u"五边形"_s);
    add(ShapePreset::Hexagon, u"六边形"_s);
    add(ShapePreset::Octagon, u"八边形"_s);
    menu.addSeparator();
    add(ShapePreset::RightArrow, u"右箭头"_s);
    add(ShapePreset::LeftArrow, u"左箭头"_s);
    add(ShapePreset::UpArrow, u"上箭头"_s);
    add(ShapePreset::DownArrow, u"下箭头"_s);
    add(ShapePreset::Chevron, u"燕尾形"_s);
    menu.addSeparator();
    add(ShapePreset::Plus, u"十字形"_s);
    add(ShapePreset::Star, u"五角星"_s);
    add(ShapePreset::Callout, u"矩形标注"_s);
}

void populatePaintMenu(QMenu &menu, PagedEditor &editor, bool outline)
{
    auto *none = menu.addAction(outline ? u"无轮廓"_s : u"无填充"_s, &editor,
                                [&editor, outline] { editor.setShapeColor(outline, {}); });
    none->setCheckable(true);
    QObject::connect(&menu, &QMenu::aboutToShow, none, [&editor, outline, none] {
        const auto shape = editor.selectedShape();
        none->setChecked(shape && !(outline ? shape->outline : shape->fill).isValid());
    });
    menu.addAction(u"选择颜色…"_s, &editor, [&editor, outline] {
        const auto shape = editor.selectedShape();
        if (!shape)
            return;
        const auto current = outline ? shape->outline : shape->fill;
        const auto color = QColorDialog::getColor(current.isValid() ? current : QColor(Qt::black), &editor,
                                                   outline ? u"形状轮廓"_s : u"形状填充"_s);
        if (color.isValid())
            editor.setShapeColor(outline, color);
    });
    if (outline) {
        menu.addSeparator();
        for (const qreal points : {0.5, 1.0, 1.5, 2.25, 3.0, 4.5, 6.0}) {
            const qreal width = points * (96.0 / 72.0);
            auto *action = menu.addAction(u"%1 磅"_s.arg(points), &editor,
                                          [&editor, width] { editor.setShapeOutlineWidth(width); });
            action->setCheckable(true);
            QObject::connect(&menu, &QMenu::aboutToShow, action, [&editor, action, width] {
                const auto shape = editor.selectedShape();
                action->setChecked(shape && qAbs(shape->outlineWidth - width) < 0.001);
            });
        }
    }
}

}
