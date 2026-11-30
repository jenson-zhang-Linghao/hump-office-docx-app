#include "ui/ribbon/CoverMenu.h"
#include "editor/PagedEditor.h"
#include "model/document/CoverPage.h"
#include "ui/ribbon/RibbonGallery.h"

#include <QMenu>
#include <QPainter>

using namespace Qt::StringLiterals;

namespace {

QIcon coverPreview(const CoverPage::Template &preset)
{
    QPixmap preview(69, 88);
    preview.fill(Qt::transparent);
    QPainter paint(&preview);
    paint.setPen(QColor(u"#b7c4d1"_s));
    paint.setBrush(Qt::white);
    paint.drawRect(QRect(4, 1, 61, 85));
    qreal y = 7;
    for (std::size_t i = 0; i < preset.lines.size(); ++i) {
        const auto &line = preset.lines.at(i);
        y += line.before * 0.12;
        const qreal x = 9 + line.inset / 4;
        const QRectF bounds(x, y, 51 - line.inset / 4, i == 1 ? 14 : 8);
        if (line.fill)
            paint.fillRect(bounds, QColor::fromRgba(line.fill));
        auto font = paint.font();
        font.setPixelSize(i == 1 ? 10 : 5);
        font.setBold(line.bold);
        paint.setFont(font);
        paint.setPen(QColor::fromRgba(line.color));
        const QString titles[] = {preset.label.toString(), u"文档标题"_s, u"文档副标题"_s, u"作者姓名"_s, u"日期"_s};
        paint.drawText(bounds, line.alignment | Qt::AlignVCenter, titles[i]);
        y += bounds.height();
    }
    return QIcon(preview);
}

}

void populateCoverMenu(QMenu &menu, PagedEditor &editor, bool withGallery)
{
    auto *gallery = withGallery ? RibbonGallery::insertInto(menu) : nullptr;
    if (!gallery) {
        for (const auto &preset : CoverPage::Templates)
            menu.addAction(preset.name.toString(), &editor, [&editor, id = preset.id] { editor.insertCover(id); });
        menu.addSeparator();
    }
    auto *remove = menu.addAction(u"删除封面"_s, &editor, [&editor] { editor.insertCover({}); });
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, [gallery, remove, &editor] {
        const auto current = editor.coverTemplate();
        remove->setEnabled(!current.isEmpty());
        if (!gallery)
            return;
        gallery->clear();
        QList<RibbonGallery::Tile> items;
        for (const auto &preset : CoverPage::Templates) {
            items.append({preset.name.toString(), preset.name.toString(), coverPreview(preset), current == preset.id,
                          true, [&editor, id = preset.id] { editor.insertCover(id); }});
        }
        gallery->addSection(u"封面"_s, items, 3, QSize(82, 110), QSize(69, 88));
        gallery->fitContents();
    });
}
