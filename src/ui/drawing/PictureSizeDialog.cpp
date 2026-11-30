#include "ui/drawing/PictureSizeDialog.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSignalBlocker>

using namespace Qt::StringLiterals;

std::optional<PictureSizeSettings> editPictureSize(QWidget *parent, const Picture &picture)
{
    constexpr qreal MillimetersPerPixel = 25.4 / 96;
    QDialog dialog(parent);
    dialog.setWindowTitle(picture.shape ? u"形状大小"_s : u"图片大小"_s);
    auto *form = new QFormLayout(&dialog);
    const auto field = [&](const QString &label, qreal pixels) {
        auto *input = new QDoubleSpinBox;
        input->setDecimals(3);
        input->setRange(0.001, qMax(10000.0, pixels * MillimetersPerPixel));
        input->setSuffix(u" 毫米"_s);
        input->setValue(pixels * MillimetersPerPixel);
        input->setKeyboardTracking(false);
        form->addRow(label, input);
        return input;
    };
    auto *width = field(u"宽度"_s, picture.size.width());
    auto *height = field(u"高度"_s, picture.size.height());
    const auto oldWidth = width->value();
    const auto oldHeight = height->value();
    auto *lock = new QCheckBox(u"锁定纵横比"_s);
    lock->setChecked(picture.lockAspect);
    form->addRow(lock);
    qreal ratio = picture.size.width() / picture.size.height();
    QObject::connect(lock, &QCheckBox::toggled, &dialog, [&](bool enabled) {
        if (enabled)
            ratio = width->value() / height->value();
    });
    QObject::connect(width, &QDoubleSpinBox::valueChanged, height, [&](qreal value) {
        if (lock->isChecked()) {
            const QSignalBlocker blocker(height);
            height->setValue(value / ratio);
        }
    });
    QObject::connect(height, &QDoubleSpinBox::valueChanged, width, [&](qreal value) {
        if (lock->isChecked()) {
            const QSignalBlocker blocker(width);
            width->setValue(value * ratio);
        }
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    const qreal w = width->value() == oldWidth ? picture.size.width() : width->value() / MillimetersPerPixel;
    const qreal h = height->value() == oldHeight ? picture.size.height() : height->value() / MillimetersPerPixel;
    return PictureSizeSettings{QSizeF(w, h), lock->isChecked()};
}
