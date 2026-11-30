#include "ui/contextmenu/ContextMenuAppearance.h"

#include <QImage>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>

using namespace Qt::StringLiterals;

void ContextMenuAppearance::style(QMenu &menu)
{
    menu.setObjectName(u"editorContextMenu"_s);
    menu.setMinimumWidth(228);
    menu.setStyleSheet(uR"(
        QMenu {
            background-color: #fff; color: #25374b;
            border: 1px solid #cfd8e2; border-radius: 6px;
            padding: 4px; font-size: 13px;
        }
        QMenu::item {
            min-height: 22px; margin: 0 1px; padding: 3px 28px 3px 29px;
            border-radius: 4px; background: transparent;
        }
        QMenu::item:checked { background: #e7f1fb; }
        QMenu::item:selected { background: #e5f1fb; color: #194873; }
        QMenu::item:checked:selected { background: #d4e8f8; }
        QMenu::item:disabled { color: #9ba6b4; }
        QMenu::separator { height: 1px; background: #e2e8ef; margin: 4px 8px; }
        QMenu::icon { left: 7px; }
    )"_s);
}

QIcon ContextMenuAppearance::icon(QStringView name)
{
    return name.isEmpty() ? QIcon{} : QIcon(u":/ribbon/"_s + name + u".png");
}

QIcon ContextMenuAppearance::icon(Symbol symbol)
{
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    image.setDevicePixelRatio(2);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(u"#294967"_s), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath path;
    if (symbol == Symbol::Delete) {
        painter.drawLine(QPointF(3.5, 4.5), QPointF(12.5, 4.5));
        painter.drawRect(QRectF(6.2, 3, 3.6, 1.5));
        path.moveTo(5, 4.5);
        path.lineTo(5.7, 13);
        path.lineTo(10.3, 13);
        path.lineTo(11, 4.5);
    } else if (symbol == Symbol::Font) {
        path.moveTo(3.5, 13);
        path.lineTo(8, 3);
        path.lineTo(12.5, 13);
        painter.drawLine(QPointF(5.5, 9), QPointF(10.5, 9));
    } else if (symbol == Symbol::Crop) {
        path.moveTo(5.2, 2);
        path.lineTo(5.2, 10.8);
        path.lineTo(14, 10.8);
        path.moveTo(2, 5.2);
        path.lineTo(10.8, 5.2);
        path.lineTo(10.8, 14);
        painter.fillRect(QRectF(5.8, 5.8, 4.4, 4.4), QColor(u"#b5ddf4"_s));
    } else if (symbol == Symbol::Wrap) {
        painter.drawRect(QRectF(3, 5.5, 6, 5));
        painter.drawLine(QPointF(3, 2.5), QPointF(13, 2.5));
        painter.drawLine(QPointF(11, 6.3), QPointF(13, 6.3));
        painter.drawLine(QPointF(11, 9.7), QPointF(13, 9.7));
        painter.drawLine(QPointF(3, 13.5), QPointF(13, 13.5));
    } else {
        painter.drawRect(QRectF(2.5, 3, 11, 10));
        if (symbol == Symbol::Row || symbol == Symbol::Split || symbol == Symbol::Merge)
            painter.drawLine(QPointF(symbol == Symbol::Merge ? 6 : 2.5, 8), QPointF(symbol == Symbol::Merge ? 10 : 13.5, 8));
        if (symbol == Symbol::Column || symbol == Symbol::Split || symbol == Symbol::Merge)
            painter.drawLine(QPointF(8, symbol == Symbol::Merge ? 6 : 3), QPointF(8, symbol == Symbol::Merge ? 10 : 13));
    }
    painter.drawPath(path);
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}
