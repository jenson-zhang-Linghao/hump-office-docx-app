#include "ui/drawing/ShapeMenus.h"

#include "editor/PagedEditor.h"
#include "layout/drawing/ShapeGeometry.h"
#include "ui/contextmenu/ContextMenuAppearance.h"
#include "ui/ribbon/RibbonColors.h"
#include "ui/ribbon/RibbonGallery.h"

#include <QMenu>
#include <QPainter>

namespace ShapeMenus {
namespace {
using namespace Qt::StringLiterals;
using ContextMenuAppearance::icon;

struct Preset
{
    ShapePreset shape;
    QStringView label;
    int category;
};

constexpr Preset Presets[] = {
    {ShapePreset::Line, u"直线", 0},
    {ShapePreset::Rectangle, u"矩形", 1}, {ShapePreset::RoundedRectangle, u"圆角矩形", 1},
    {ShapePreset::Ellipse, u"椭圆", 1}, {ShapePreset::Triangle, u"等腰三角形", 1},
    {ShapePreset::Diamond, u"菱形", 1}, {ShapePreset::Parallelogram, u"平行四边形", 1},
    {ShapePreset::Trapezoid, u"梯形", 1}, {ShapePreset::Pentagon, u"五边形", 1},
    {ShapePreset::Hexagon, u"六边形", 1}, {ShapePreset::Octagon, u"八边形", 1},
    {ShapePreset::RightArrow, u"右箭头", 2}, {ShapePreset::LeftArrow, u"左箭头", 2},
    {ShapePreset::UpArrow, u"上箭头", 2}, {ShapePreset::DownArrow, u"下箭头", 2},
    {ShapePreset::Chevron, u"燕尾形", 2},
    {ShapePreset::Plus, u"十字形", 3}, {ShapePreset::Star, u"五角星", 3},
    {ShapePreset::Callout, u"矩形标注", 3},
};

QIcon shapeIcon(ShapePreset preset)
{
    QPixmap pixmap(48, 48);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    GraphicShape shape;
    shape.preset = preset;
    ShapeGeometry::paint(painter, QRectF(3, 4, 18, 16), shape);
    return QIcon(pixmap);
}

QIcon styleIcon(QColor fill, QColor line, qreal width)
{
    QPixmap pixmap(70, 48);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    GraphicShape shape;
    shape.fill = fill;
    shape.outline = line;
    shape.outlineWidth = width;
    ShapeGeometry::paint(painter, QRectF(2, 2, 31, 20), shape);
    painter.setPen(ShapeTextLayout::foreground(shape));
    auto font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    painter.drawText(QRectF(0, 0, 35, 24), Qt::AlignCenter, u"Abc"_s);
    return QIcon(pixmap);
}

struct PresetStyle
{
    QStringView label;
    quint32 fill;
    quint32 line;
    qreal width = 1;
};

constexpr PresetStyle Styles[] = {
    {u"黑色轮廓，白色填充", 0xffffffff, 0xff000000},
    {u"主题蓝色轮廓", 0xffffffff, 0xff4472c4, 1.5},
    {u"橙色轮廓", 0xffffffff, 0xffed7d31, 1.5},
    {u"绿色轮廓", 0xffffffff, 0xff70ad47, 1.5},
    {u"浅蓝填充，细轮廓", 0xffd9e1f2, 0xff4472c4},
    {u"浅橙填充，细轮廓", 0xfffce4d6, 0xffed7d31},
    {u"浅金填充，细轮廓", 0xfffff2cc, 0xffffc000},
    {u"浅绿填充，细轮廓", 0xffe2efda, 0xff70ad47},
    {u"深蓝实心填充", 0xff4472c4, 0xff2f5597},
    {u"橙色实心填充", 0xffed7d31, 0xffc55a11},
    {u"灰色实心填充", 0xffa5a5a5, 0xff7b7b7b},
    {u"金色实心填充", 0xffffc000, 0xffbf9000},
    {u"透明填充，灰线轮廓", 0, 0xff7f7f7f},
    {u"无填充无轮廓", 0, 0},
};

}

void populateTextBoxMenu(QMenu &menu, PagedEditor &editor)
{
    menu.setIcon(icon(u"textBox"));
    menu.addAction(icon(u"textBox"), u"绘制文本框"_s, &editor,
                   [&editor] { editor.beginTextBoxDrawing(TextBoxDirection::Horizontal); });
    menu.addAction(icon(u"asianLayout"), u"绘制竖排文本框"_s, &editor,
                   [&editor] { editor.beginTextBoxDrawing(TextBoxDirection::Vertical); });
}

void populateInsertMenu(QMenu &menu, PagedEditor &editor)
{
    populateTextBoxMenu(menu, editor);
    menu.setIcon(shapeIcon(ShapePreset::Diamond));
    int category = -1;
    for (const auto &preset : Presets) {
        if (preset.category != category) {
            menu.addSeparator();
            category = preset.category;
        }
        menu.addAction(shapeIcon(preset.shape), preset.label.toString(), &editor, [&editor, preset] {
            editor.insertShape(preset.shape, preset.label.toString());
        });
    }
}

void populatePaintMenu(QMenu &menu, PagedEditor &editor, bool outline)
{
    auto *none = menu.addAction(outline ? u"无轮廓"_s : u"无填充"_s, &editor,
                                [&editor, outline] { editor.setShapeColor(outline, {}); });
    none->setCheckable(true);
    const auto current = [&editor, outline] {
        const auto shape = editor.selectedShape();
        return shape ? (outline ? shape->outline : shape->fill) : QColor();
    };
    QObject::connect(&menu, &QMenu::aboutToShow, none, [none, current] { none->setChecked(!current().isValid()); });
    populateRibbonColors(menu, RibbonColorPalette::Border,
        [&editor, outline](QColor color) { editor.setShapeColor(outline, color); }, current);
    if (outline) {
        menu.addSection(u"线宽"_s);
        for (const qreal points : {0.5, 0.75, 1.0, 1.5, 2.25, 3.0, 4.5, 6.0}) {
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

Commands create(QWidget &parent, PagedEditor &editor)
{
    const auto menu = [&](const QString &title, const QIcon &image) {
        auto *result = new QMenu(title, &parent);
        result->setIcon(image);
        ContextMenuAppearance::style(*result);
        return result;
    };
    Commands commands{
        menu(u"更改形状"_s, shapeIcon(ShapePreset::Diamond)),
        menu(u"形状样式"_s, icon(u"paraShading")),
        menu(u"形状填充"_s, icon(u"paraShading")),
        menu(u"形状轮廓"_s, icon(u"border")),
        menu(u"文字方向"_s, icon(u"asianLayout")),
        menu(u"对齐文本"_s, icon(u"alignCenter")),
        new QAction(icon(u"textBox"), u"编辑文字"_s, &parent)
    };
    QObject::connect(commands.text, &QAction::triggered, &editor, &PagedEditor::editSelectedTextBox);

    auto *presets = RibbonGallery::insertInto(*commands.preset);
    QObject::connect(commands.preset, &QMenu::aboutToShow, presets, [presets, &editor] {
        presets->clear();
        const auto current = editor.selectedShape();
        QList<RibbonGallery::Tile> tiles;
        for (const auto &preset : Presets) {
            if (preset.shape == ShapePreset::Line)
                continue;
            tiles.append({preset.label.toString(), {}, shapeIcon(preset.shape),
                          current && current->preset == preset.shape, true,
                          [&editor, shape = preset.shape] { editor.setShapePreset(shape); }});
        }
        presets->addSection({}, tiles, 6, QSize(33, 30), QSize(24, 24), 3);
        presets->fitContents();
    });

    auto *styles = RibbonGallery::insertInto(*commands.styles);
    QObject::connect(commands.styles, &QMenu::aboutToShow, styles, [styles, &editor] {
        styles->clear();
        const auto current = editor.selectedShape();
        QList<RibbonGallery::Tile> tiles;
        for (const auto &preset : Styles) {
            const QColor fill = preset.fill ? QColor::fromRgba(preset.fill) : QColor();
            const QColor line = preset.line ? QColor::fromRgba(preset.line) : QColor();
            tiles.append({preset.label.toString(), {}, styleIcon(fill, line, preset.width),
                current && current->fill == fill && current->outline == line
                    && (!line.isValid() || qAbs(current->outlineWidth - preset.width) < 0.001),
                true, [&editor, fill, line, width = preset.width] { editor.setShapeStyle(fill, line, width); }});
        }
        styles->addSection({}, tiles, 5, QSize(41, 32), QSize(35, 24), 3);
        styles->fitContents();
    });

    populatePaintMenu(*commands.fill, editor, false);
    populatePaintMenu(*commands.outline, editor, true);
    for (const auto direction : {TextBoxDirection::Horizontal, TextBoxDirection::Vertical}) {
        auto *action = commands.direction->addAction(direction == TextBoxDirection::Horizontal ? u"横排"_s : u"竖排"_s,
            &editor, [&editor, direction] { editor.setShapeTextDirection(direction); });
        action->setCheckable(true);
        QObject::connect(commands.direction, &QMenu::aboutToShow, action, [&editor, action, direction] {
            const auto shape = editor.selectedShape();
            action->setChecked(shape && shape->text.value_or(ShapeText{}).direction == direction);
        });
    }
    const Qt::AlignmentFlag alignments[] = {Qt::AlignTop, Qt::AlignVCenter, Qt::AlignBottom};
    const QString normal[] = {u"顶端"_s, u"居中"_s, u"底端"_s};
    const QString vertical[] = {u"靠右"_s, u"居中"_s, u"靠左"_s};
    for (int i = 0; i < 3; ++i) {
        auto *action = commands.alignment->addAction(normal[i], &editor,
            [&editor, alignment = alignments[i]] { editor.setShapeTextAlignment(alignment); });
        action->setCheckable(true);
        QObject::connect(commands.alignment, &QMenu::aboutToShow, action,
                         [&editor, action, alignment = alignments[i], h = normal[i], v = vertical[i]] {
            const auto shape = editor.selectedShape();
            const auto text = shape && shape->text ? *shape->text : ShapeText{};
            action->setText(text.direction == TextBoxDirection::Vertical ? v : h);
            action->setChecked(text.verticalAlignment == alignment);
        });
    }
    return commands;
}

}
