#pragma once

#include <QByteArray>
#include <QImage>
#include <functional>
#include <memory>

class DrawingImage
{
public:
    struct Cache;
    using CacheRef = std::shared_ptr<Cache>;

    DrawingImage() = default;
    DrawingImage(QImage image);

    static CacheRef createCache();
    static DrawingImage fromEncoded(std::function<QByteArray()> readBytes, const CacheRef &cache);

    bool isNull() const;
    QSize size() const;
    QImage pixels() const;
    bool operator==(const DrawingImage &other) const;

private:
    struct EncodedImage;
    std::shared_ptr<const EncodedImage> m_encoded;
    QImage m_image;
};
