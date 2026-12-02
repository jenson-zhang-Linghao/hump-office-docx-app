#include "editor/PagedEditor.h"
#include "layout/drawing/PictureGeometry.h"

#include <cmath>
#include <utility>

namespace {

QSizeF uncroppedSize(const Picture &picture)
{
    const auto visible = PictureCrop::visible(picture.appearance.crop);
    return {picture.size.width() / visible.width(), picture.size.height() / visible.height()};
}

bool isRasterPicture(const PictureRef &picture)
{
    return picture && !picture->shape && !picture->image.isNull();
}

bool eraseSolidBackground(QImage &image)
{
    const int width = image.width();
    const int height = image.height();
    const auto base = image.pixel(0, 0);
    const auto matches = [base](QRgb pixel) {
        constexpr int tolerance = 32;
        return qAlpha(pixel) && qAbs(qRed(pixel) - qRed(base)) <= tolerance
            && qAbs(qGreen(pixel) - qGreen(base)) <= tolerance && qAbs(qBlue(pixel) - qBlue(base)) <= tolerance;
    };
    if (!matches(base) || !matches(image.pixel(width - 1, 0)) || !matches(image.pixel(0, height - 1))
        || !matches(image.pixel(width - 1, height - 1)))
        return false;

    QList<int> pixels;
    auto *data = reinterpret_cast<QRgb *>(image.bits());
    const auto visit = [&](int index) {
        if (matches(data[index])) {
            data[index] = 0;
            pixels.append(index);
        }
    };
    for (int x = 0; x < width; ++x) {
        visit(x);
        visit((height - 1) * width + x);
    }
    for (int y = 1; y < height - 1; ++y) {
        visit(y * width);
        visit(y * width + width - 1);
    }
    for (qsizetype i = 0; i < pixels.size(); ++i) {
        const int index = pixels.at(i);
        if (index % width > 0)
            visit(index - 1);
        if (index % width < width - 1)
            visit(index + 1);
        if (index >= width)
            visit(index - width);
        if (index < (height - 1) * width)
            visit(index + width);
    }
    return pixels.size() < qsizetype(width) * height;
}

}

void PagedEditor::formatPicture(const std::function<void(PictureAppearance &)> &change)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!isRasterPicture(picture) || !canCut())
        return;
    auto updated = std::make_shared<Picture>(*picture);
    change(updated->appearance);
    if (updated->appearance == picture->appearance || !PictureCrop::valid(updated->appearance.crop))
        return;
    if (updated->appearance.crop != picture->appearance.crop) {
        const auto full = uncroppedSize(*picture);
        const auto visible = PictureCrop::visible(updated->appearance.crop);
        updated->size = QSizeF(full.width() * visible.width(), full.height() * visible.height());
        if (const auto location = selectedPictureLocation())
            updated->size = PictureGeometry::fittedSize(updated->size, pictureSizeLimit(*picture, *location), picture->rotation);
    }
    replaceSelectedPicture(updated);
}

void PagedEditor::cropPictureToRatio(qreal ratio)
{
    const auto picture = selectedPicture();
    if (!picture || !std::isfinite(ratio) || ratio <= 0)
        return;
    const auto crop = PictureCrop::centered(uncroppedSize(*picture), ratio);
    formatPicture([crop](PictureAppearance &appearance) { appearance.crop = crop; });
}

void PagedEditor::setPictureDescription(const QString &description)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!isRasterPicture(picture) || !canCut())
        return;
    const auto text = description.trimmed().left(1000);
    if (text == picture->description)
        return;
    auto updated = std::make_shared<Picture>(*picture);
    updated->description = text;
    replaceSelectedPicture(updated);
}

void PagedEditor::replacePictureImage(QImage image)
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!isRasterPicture(picture) || !canCut() || image.isNull())
        return;
    auto updated = std::make_shared<Picture>(*picture);
    const auto crop = PictureCrop::centered(image.size(), picture->size.width() / picture->size.height());
    updated->appearance.crop = PictureCrop::valid(crop) ? crop : QMarginsF();
    updated->image = std::move(image);
    replaceSelectedPicture(updated);
}

bool PagedEditor::compressPicture()
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!isRasterPicture(picture) || picture->image.hasOnlyPlaceholder() || !canCut())
        return false;
    const auto full = uncroppedSize(*picture) * (150.0 / 96);
    const auto source = picture->image.size();
    const auto scale = qMax(full.width() / source.width(), full.height() / source.height());
    const QSize target(qMax(1, qRound(source.width() * scale)), qMax(1, qRound(source.height() * scale)));
    if (scale >= 1 || target == source)
        return false;
    const auto image = picture->image.pixels().scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    if (image.isNull())
        return false;
    auto updated = std::make_shared<Picture>(*picture);
    updated->image = image;
    replaceSelectedPicture(updated);
    return true;
}

bool PagedEditor::removePictureBackground()
{
    finishComposition();
    const auto picture = selectedPicture();
    if (!isRasterPicture(picture) || picture->image.hasOnlyPlaceholder() || !canCut())
        return false;
    auto image = picture->image.pixels();
    if (image.isNull())
        return false;
    constexpr qreal maxPixels = 10000000;
    const qreal pixels = qreal(image.width()) * image.height();
    if (pixels > maxPixels)
        image = image.scaled((QSizeF(image.size()) * std::sqrt(maxPixels / pixels)).toSize().expandedTo({1, 1}),
                             Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    image = std::move(image).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull() || !eraseSolidBackground(image))
        return false;
    auto updated = std::make_shared<Picture>(*picture);
    updated->image = std::move(image);
    replaceSelectedPicture(updated);
    return true;
}
