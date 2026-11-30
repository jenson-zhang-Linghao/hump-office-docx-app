#pragma once

#include <QtGlobal>

class QComboBox;
class QString;

namespace TypographyMenus {

QComboBox *createFontMenu();
QComboBox *createSizeMenu();
void syncFont(QComboBox &menu, const QString &family);
void syncSize(QComboBox &menu, qreal size);

}
