#pragma once

#include <QByteArrayView>
#include <QImage>

namespace Docx {

QImage rasterizeEmfPlus(QByteArrayView bytes);

}
