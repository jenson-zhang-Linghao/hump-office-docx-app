#include "model/inline/DrawingImage.h"

#include <QCache>
#include <QMutex>
#include <utility>

struct DrawingImage::Cache
{
    QMutex mutex;
    qsizetype nextId = 0;
    QCache<qsizetype, QImage> decoded{32 * 1024 * 1024};
};

struct DrawingImage::EncodedImage
{
    std::function<QByteArray()> readBytes;
    QSize size;
    CacheRef cache;
    qsizetype id;
};

struct DrawingImage::Metafile
{
    QString extension;
    std::function<QByteArray()> readBytes;
    bool placeholder;
};

DrawingImage::DrawingImage(QImage image) : m_image(std::move(image)) {}

DrawingImage::CacheRef DrawingImage::createCache()
{
    return std::make_shared<Cache>();
}

DrawingImage DrawingImage::fromEncoded(std::function<QByteArray()> readBytes, const CacheRef &cache)
{
    // Validate the original during import to preserve the fallback for
    // unreadable images. Keep the data source so painting can decode again.
    const auto decoded = QImage::fromData(readBytes());
    if (decoded.isNull())
        return {};
    const QMutexLocker lock(&cache->mutex);
    DrawingImage image;
    image.m_encoded = std::make_shared<EncodedImage>(
        EncodedImage{std::move(readBytes), decoded.size(), cache, cache->nextId++});
    return image;
}

bool DrawingImage::isNull() const
{
    return !m_encoded && m_image.isNull();
}

QSize DrawingImage::size() const
{
    return m_encoded ? m_encoded->size : m_image.size();
}

QImage DrawingImage::pixels() const
{
    if (!m_encoded)
        return m_image;
    auto &cache = *m_encoded->cache;
    const QMutexLocker lock(&cache.mutex);
    if (const auto *cached = cache.decoded.object(m_encoded->id))
        return *cached;
    const auto image = QImage::fromData(m_encoded->readBytes());
    if (!image.isNull() && image.sizeInBytes() <= cache.decoded.maxCost())
        cache.decoded.insert(m_encoded->id, new QImage(image), image.sizeInBytes());
    return image;
}

bool DrawingImage::operator==(const DrawingImage &other) const
{
    return m_encoded == other.m_encoded && m_image.cacheKey() == other.m_image.cacheKey()
        && m_metafile == other.m_metafile;
}

void DrawingImage::keepMetafile(const QString &extension, std::function<QByteArray()> readBytes, bool placeholder)
{
    m_metafile = std::make_shared<Metafile>(Metafile{extension, std::move(readBytes), placeholder});
}

QString DrawingImage::metafileExtension() const { return m_metafile ? m_metafile->extension : QString(); }
QByteArray DrawingImage::metafileBytes() const { return m_metafile ? m_metafile->readBytes() : QByteArray(); }
bool DrawingImage::hasOnlyPlaceholder() const { return m_metafile && m_metafile->placeholder; }
