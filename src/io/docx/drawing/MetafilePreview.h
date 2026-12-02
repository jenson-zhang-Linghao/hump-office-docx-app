#pragma once

#include "model/inline/DrawingImage.h"

namespace Docx {

DrawingImage readEnhancedMetafilePreview(const QByteArray &bytes, const DrawingImage::CacheRef &cache);

}
