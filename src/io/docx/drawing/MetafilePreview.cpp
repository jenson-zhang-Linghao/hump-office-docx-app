#include "io/docx/drawing/MetafilePreview.h"
#include "io/docx/drawing/EmfPlusRaster.h"

#include <QTemporaryFile>

namespace Docx {

DrawingImage readEnhancedMetafilePreview(const QByteArray &bytes, const DrawingImage::CacheRef &cache)
{
    const auto raster = rasterizeEmfPlus(bytes);
    if (raster.isNull())
        return {};
    auto file = std::make_shared<QTemporaryFile>();
    if (!file->open() || !raster.save(file.get(), "PNG") || !file->flush())
        return {};
    file->close();
    return DrawingImage::fromEncoded([file] {
        QFile preview(file->fileName());
        return preview.open(QIODevice::ReadOnly) ? preview.readAll() : QByteArray{};
    }, cache);
}

}
