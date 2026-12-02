#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>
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
    void keepMetafile(const QString &extension, std::function<QByteArray()> readBytes, bool placeholder);
    QString metafileExtension() const;
    QByteArray metafileBytes() const;
    bool hasOnlyPlaceholder() const;
    bool operator==(const DrawingImage &other) const;

private:
    struct EncodedImage;
    struct Metafile;
    std::shared_ptr<const EncodedImage> m_encoded;
    std::shared_ptr<const Metafile> m_metafile;
    QImage m_image;
};
