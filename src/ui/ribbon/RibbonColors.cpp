#include "ui/ribbon/RibbonColors.h"
#include "ui/ribbon/RibbonGallery.h"

#include <QColorDialog>
#include <QMenu>
#include <QImage>
#include <QPixmap>

namespace {
using namespace Qt::StringLiterals;

constexpr std::pair<QStringView, QRgb> Highlights[] = {
    {u"黄色", 0xffff00}, {u"亮绿色", 0x00ff00}, {u"青色", 0x00ffff}, {u"品红", 0xff00ff},
    {u"蓝色", 0x0000ff}, {u"红色", 0xff0000}, {u"深蓝", 0x000080}, {u"深青", 0x008080},
    {u"深绿", 0x008000}, {u"深紫", 0x800080}, {u"深红", 0x800000}, {u"橄榄色", 0x808000},
    {u"深灰", 0x808080}, {u"浅灰", 0xc0c0c0}, {u"黑色", 0}, {u"白色", 0xffffff},
};
constexpr std::pair<QStringView, QRgb> Standard[] = {
    {u"深红", 0xc00000}, {u"红色", 0xff0000}, {u"橙色", 0xffc000}, {u"黄色", 0xffff00},
    {u"浅绿", 0x92d050}, {u"绿色", 0x00b050}, {u"浅蓝", 0x00b0f0}, {u"蓝色", 0x0070c0},
    {u"深蓝", 0x002060}, {u"紫色", 0x7030a0},
};
constexpr QRgb Bases[] = {0xffffff, 0, 0xe7e6e6, 0x44546a, 0x5b9bd5, 0xed7d31, 0xa5a5a5, 0xffc000, 0x4472c4, 0x70ad47};

QColor tint(QRgb rgb, qreal amount)
{
    const auto channel = [amount](int value) {
        return qRound(amount < 0 ? value * (1 + amount) : value + (255 - value) * amount);
    };
    return QColor(channel(qRed(rgb)), channel(qGreen(rgb)), channel(qBlue(rgb)));
}

QIcon colorIcon(QColor color)
{
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    image.fill(color);
    image.setDevicePixelRatio(2);
    return QIcon(QPixmap::fromImage(image));
}
}

void populateRibbonColors(QMenu &menu, RibbonColorPalette kind, std::function<void(QColor)> apply,
                          std::function<QColor()> current)
{
    if (kind != RibbonColorPalette::Border)
        menu.addAction(kind == RibbonColorPalette::Font ? u"自动"_s : u"无颜色"_s, &menu, [apply] { apply({}); });
    auto *gallery = RibbonGallery::insertInto(menu);
    QObject::connect(&menu, &QMenu::aboutToShow, gallery, [gallery, kind, apply, current] {
        gallery->clear();
        const auto active = current();
        const auto tile = [&](QColor color, QStringView name = {}) {
            const QString label = name.isEmpty() ? color.name().toUpper() : name.toString();
            return RibbonGallery::Tile{label, {}, colorIcon(color), active == color, true, [apply, color] { apply(color); }};
        };
        QList<RibbonGallery::Tile> tiles;
        if (kind == RibbonColorPalette::Highlight) {
            for (const auto &[name, rgb] : Highlights)
                tiles.append(tile(QColor::fromRgb(rgb), name));
            gallery->addSection({}, tiles, 8, QSize(20, 20), QSize(16, 16), 3);
        } else {
            for (const auto amount : {0.0, 0.8, 0.6, 0.4, -0.25, -0.5})
                for (auto rgb : Bases)
                    tiles.append(tile(tint(rgb, amount)));
            gallery->addSection(u"主题颜色"_s, tiles, 10, QSize(20, 20), QSize(16, 16), 2);
            tiles.clear();
            for (const auto &[name, rgb] : Standard)
                tiles.append(tile(QColor::fromRgb(rgb), name));
            gallery->addSection(u"标准色"_s, tiles, 10, QSize(20, 20), QSize(16, 16), 2);
        }
        gallery->fitContents();
    });
    if (kind != RibbonColorPalette::Highlight) {
        menu.addSeparator();
        menu.addAction(u"更多颜色…"_s, &menu, [apply, current, &menu] {
            const auto selected = current();
            const auto color = QColorDialog::getColor(selected.isValid() ? selected : QColor(Qt::black),
                                                       menu.parentWidget(), u"更多颜色"_s);
            if (color.isValid())
                apply(color);
        });
    }
}
