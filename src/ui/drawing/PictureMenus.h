#pragma once

#include <QImage>
#include <QList>
#include <QString>

class QAction;
class QMenu;
class QWidget;
class PagedEditor;

namespace PictureMenus {

struct Commands
{
    QMenu *correction;
    QMenu *color;
    QMenu *transparency;
    QMenu *more;
    QList<QAction *> styles;
    QMenu *border;
    QMenu *effects;
    QMenu *position;
    QMenu *wrap;
    QMenu *arrange;
    QMenu *crop;
};

struct ImageFile
{
    QImage image;
    QString name;
};

Commands create(QWidget &parent, PagedEditor &editor);
QWidget *sizeFields(PagedEditor &editor);
ImageFile chooseImage(QWidget &parent, const QString &title);
void replaceImage(PagedEditor &editor);
void editDescription(PagedEditor &editor);

}
