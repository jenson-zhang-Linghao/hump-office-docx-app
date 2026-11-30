#include "ui/drawing/PictureMenus.h"
#include "editor/PagedEditor.h"
#include "layout/drawing/PictureGeometry.h"
#include "ui/contextmenu/ContextMenuAppearance.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QWidgetAction>
#include <utility>

using namespace Qt::StringLiterals;

namespace {

auto icon(QStringView name)
{
    return ContextMenuAppearance::icon(name);
}

QMenu *pictureMenu(QWidget &parent, QStringView label, const QIcon &artwork)
{
    auto *menu = new QMenu(label.toString(), &parent);
    menu->setIcon(artwork);
    ContextMenuAppearance::style(*menu);
    return menu;
}

template<typename T>
void appearanceChoice(QMenu &menu, PagedEditor &editor, const QString &label, T PictureAppearance::*member, T value)
{
    auto *action = menu.addAction(label, &editor, [&editor, member, value] {
        editor.formatPicture([&](PictureAppearance &appearance) { appearance.*member = value; });
    });
    action->setCheckable(true);
    QObject::connect(&menu, &QMenu::aboutToShow, action, [&editor, action, member, value] {
        const auto picture = editor.selectedPicture();
        action->setChecked(picture && picture->appearance.*member == value);
    });
}

void editCrop(PagedEditor &editor)
{
    const auto picture = editor.selectedPicture();
    if (!picture || picture->shape)
        return;
    QDialog dialog(&editor);
    dialog.setWindowTitle(u"精确裁剪"_s);
    auto *form = new QFormLayout(&dialog);
    const auto field = [&](const QString &label, qreal fraction) {
        auto *input = new QDoubleSpinBox(&dialog);
        input->setRange(0, 95);
        input->setDecimals(3);
        input->setSuffix(u" %"_s);
        input->setValue(fraction * 100);
        form->addRow(label, input);
        return input;
    };
    const auto &crop = picture->appearance.crop;
    auto *left = field(u"左侧"_s, crop.left());
    auto *right = field(u"右侧"_s, crop.right());
    auto *top = field(u"上侧"_s, crop.top());
    auto *bottom = field(u"下侧"_s, crop.bottom());
    const auto value = [=] { return QMarginsF(left->value() / 100, top->value() / 100,
                                            right->value() / 100, bottom->value() / 100); };
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(u"应用裁剪"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form->addRow(buttons);
    for (auto *input : {left, right, top, bottom}) {
        QObject::connect(input, &QDoubleSpinBox::valueChanged, &dialog, [buttons, value] {
            buttons->button(QDialogButtonBox::Ok)->setEnabled(PictureCrop::valid(value()));
        });
    }
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted && editor.selectedPicture() == picture)
        editor.formatPicture([&](PictureAppearance &appearance) { appearance.crop = value(); });
}

QIcon stylePreview(const PictureAppearance &style, const QImage &sample)
{
    QPixmap image(80, 64);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    Drawing picture;
    picture.image = sample;
    picture.size = {28, 20};
    picture.appearance = style;
    PictureGeometry::paint(painter, QRectF(5, 4, 28, 20), picture);
    return QIcon(image);
}

QList<QAction *> styleActions(QWidget &parent, PagedEditor &editor)
{
    constexpr auto dark = 0xff26394e;
    PictureAppearance frame;
    frame.border = PictureBorder{Qt::white, 5};
    frame.shadow = PictureShadow{};
    PictureAppearance outline;
    outline.border = PictureBorder{QColor::fromRgba(dark), 2};
    PictureAppearance rounded;
    rounded.rounded = true;
    PictureAppearance shadow;
    shadow.shadow = PictureShadow{};
    const QList<std::pair<QStringView, PictureAppearance>> styles{
        {u"无样式", {}}, {u"白色相框", frame}, {u"深色细框", outline}, {u"圆角图片", rounded}, {u"柔和阴影", shadow},
    };
    QList<QAction *> actions;
    auto *gallery = new QActionGroup(&parent);
    for (const auto &[title, style] : styles) {
        auto *action = gallery->addAction(title.toString());
        action->setCheckable(true);
        QObject::connect(action, &QAction::triggered, &editor, [&editor, style] {
            editor.formatPicture([style](PictureAppearance &appearance) {
                appearance.border = style.border;
                appearance.rounded = style.rounded;
                appearance.shadow = style.shadow;
            });
        });
        actions.append(action);
    }
    QObject::connect(&editor, &PagedEditor::editorStateChanged, &parent,
                     [&editor, actions, styles, source = DrawingImage{}]() mutable {
        const auto picture = editor.selectedPicture();
        if (!picture || picture->shape) {
            source = {};
            return;
        }
        const bool refresh = source != picture->image;
        QImage sample;
        if (refresh) {
            source = picture->image;
            sample = source.pixels().scaled(56, 40, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        const auto &format = picture->appearance;
        for (qsizetype i = 0; i < actions.size(); ++i) {
            auto *action = actions.at(i);
            const auto &style = styles.at(i).second;
            action->setChecked(format.border == style.border && format.rounded == style.rounded
                               && format.shadow.has_value() == style.shadow.has_value());
            if (refresh)
                action->setIcon(stylePreview(style, sample));
        }
    });
    return actions;
}

QIcon positionPreview(int column, int row)
{
    QPixmap image(48, 48);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setPen(QColor(u"#6b7d93"_s));
    painter.setBrush(Qt::white);
    painter.drawRect(QRect(3, 1, 17, 21));
    painter.fillRect(QRect(5 + column * 4, 4 + row * 5, 6, 5), QColor(u"#3796ce"_s));
    return QIcon(image);
}

void addPositions(QMenu &menu, PagedEditor &editor)
{
    auto *gridAction = new QWidgetAction(&menu);
    auto *gallery = new QWidget;
    auto *layout = new QGridLayout(gallery);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(4);
    const QString vertical[] = {u"顶端"_s, u"中部"_s, u"底端"_s};
    const QString horizontal[] = {u"靠左"_s, u"居中"_s, u"靠右"_s};
    const AnchorAlignment alignments[] = {AnchorAlignment::Start, AnchorAlignment::Center, AnchorAlignment::End};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            auto *button = new QToolButton(gallery);
            const auto title = vertical[row] + horizontal[column];
            button->setAccessibleName(title);
            button->setToolTip(title);
            button->setIcon(positionPreview(column, row));
            button->setIconSize(QSize(24, 24));
            button->setFixedSize(54, 38);
            button->setCheckable(true);
            const auto h = alignments[column];
            const auto v = alignments[row];
            QObject::connect(button, &QToolButton::clicked, &menu, [&menu, &editor, h, v] {
                menu.close();
                editor.alignPicture(AnchorReference::Margin, h, v);
            });
            QObject::connect(&menu, &QMenu::aboutToShow, button, [&editor, button, h, v] {
                const auto selected = editor.selectedPicture();
                const auto anchor = selected ? selected->anchor : std::nullopt;
                button->setChecked(anchor && !anchor->simplePosition && anchor->horizontal.reference == AnchorReference::Margin
                    && anchor->vertical.reference == AnchorReference::Margin
                    && anchor->horizontal.alignment == h && anchor->vertical.alignment == v);
            });
            layout->addWidget(button, row, column);
        }
    }
    gridAction->setDefaultWidget(gallery);
    menu.addAction(gridAction);
    menu.addSeparator();
    menu.addAction(u"其他布局选项…"_s, &editor, &PagedEditor::showPicturePositionDialog);
}

void addArrange(QMenu &menu, PagedEditor &editor)
{
    using A = AnchorAlignment;
    auto *layers = menu.addMenu(icon(u"alignObjects"), u"层次"_s);
    layers->addAction(u"上移一层"_s, &editor, [&editor] { editor.moveSelectedPictureLayer(-1); });
    layers->addAction(u"置于顶层"_s, &editor, [&editor] { editor.moveSelectedPictureLayer(-1, true); });
    layers->addAction(u"下移一层"_s, &editor, [&editor] { editor.moveSelectedPictureLayer(1); });
    layers->addAction(u"置于底层"_s, &editor, [&editor] { editor.moveSelectedPictureLayer(1, true); });
    layers->addSeparator();
    layers->addAction(u"浮于文字上方"_s, &editor, [&editor] { editor.setPictureWrapping(PictureWrap::None); });
    layers->addAction(u"衬于文字下方"_s, &editor, [&editor] { editor.setPictureWrapping(PictureWrap::None, true); });

    auto *align = menu.addMenu(icon(u"alignCenter"), u"对齐与分布"_s);
    auto *reference = new QActionGroup(align);
    auto *page = reference->addAction(u"对齐页面"_s);
    auto *margin = reference->addAction(u"对齐页边距"_s);
    page->setCheckable(true);
    margin->setCheckable(true);
    margin->setChecked(true);
    const auto choice = [&](QStringView label, A horizontal, A vertical) {
        align->addAction(label.toString(), &editor, [&editor, page, horizontal, vertical] {
            editor.alignPicture(page->isChecked() ? AnchorReference::Page : AnchorReference::Margin, horizontal, vertical);
        });
    };
    choice(u"左对齐", A::Start, A::Offset);
    choice(u"水平居中", A::Center, A::Offset);
    choice(u"右对齐", A::End, A::Offset);
    choice(u"顶端对齐", A::Offset, A::Start);
    choice(u"垂直居中", A::Offset, A::Center);
    choice(u"底端对齐", A::Offset, A::End);
    align->addSeparator();
    auto *horizontal = align->addAction(u"横向分布"_s, &editor, [&editor] { editor.distributePictures(Qt::Horizontal); });
    auto *vertical = align->addAction(u"纵向分布"_s, &editor, [&editor] { editor.distributePictures(Qt::Vertical); });
    QObject::connect(align, &QMenu::aboutToShow, &editor, [&editor, horizontal, vertical] {
        const bool enabled = editor.canDistributePictures();
        horizontal->setEnabled(enabled);
        vertical->setEnabled(enabled);
    });
    align->addSeparator();
    align->addActions(reference->actions());
    editor.addPictureRotationActions(*menu.addMenu(icon(u"undo"), u"旋转与翻转"_s));
}

}

namespace PictureMenus {

ImageFile chooseImage(QWidget &parent, const QString &title)
{
    QStringList extensions;
    for (const auto &format : QImageReader::supportedImageFormats())
        extensions.append(u"*."_s + QString::fromLatin1(format));
    const auto path = QFileDialog::getOpenFileName(&parent, title, {}, u"图片 (%1)"_s.arg(extensions.join(u' ')));
    if (path.isEmpty())
        return {};
    QImageReader reader(path);
    reader.setAutoTransform(true);
    auto image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(&parent, title, u"无法读取所选图片。\n%1"_s.arg(reader.errorString()));
        return {};
    }
    return {std::move(image), QFileInfo(path).fileName()};
}

void replaceImage(PagedEditor &editor)
{
    const auto picture = editor.selectedPicture();
    if (!picture || picture->shape)
        return;
    auto selection = chooseImage(editor, u"更改图片"_s);
    if (picture == editor.selectedPicture())
        editor.replacePictureImage(std::move(selection.image));
}

void editDescription(PagedEditor &editor)
{
    const auto picture = editor.selectedPicture();
    if (!picture || picture->shape)
        return;
    bool accepted = false;
    const auto text = QInputDialog::getMultiLineText(&editor, u"替代文字"_s, u"描述图片内容"_s,
                                                     picture->description, &accepted);
    if (accepted && editor.selectedPicture() == picture)
        editor.setPictureDescription(text);
}

QWidget *sizeFields(PagedEditor &editor)
{
    constexpr qreal cmPerPixel = 2.54 / 96;
    auto *panel = new QWidget;
    auto *form = new QFormLayout(panel);
    form->setContentsMargins(2, 0, 2, 0);
    form->setVerticalSpacing(1);
    form->setHorizontalSpacing(4);
    const auto field = [&](const QString &label) {
        auto *input = new QDoubleSpinBox(panel);
        input->setRange(0.01, 1000);
        input->setDecimals(2);
        input->setSingleStep(0.1);
        input->setSuffix(u" cm"_s);
        input->setFixedSize(80, 20);
        input->setKeyboardTracking(false);
        input->setAccessibleName(label);
        form->addRow(label, input);
        return input;
    };
    auto *width = field(u"宽度"_s);
    auto *height = field(u"高度"_s);
    auto *lock = new QCheckBox(u"锁定纵横比"_s, panel);
    form->addRow(lock);
    const auto sync = [&editor, width, height, lock] {
        const auto selected = editor.selectedPicture();
        if (!selected)
            return;
        const QSignalBlocker blocker(lock);
        width->setValue(selected->size.width() * cmPerPixel);
        height->setValue(selected->size.height() * cmPerPixel);
        lock->setChecked(selected->lockAspect);
    };
    const auto commit = [&editor, sync](qreal cm, bool horizontal) {
        const auto selected = editor.selectedPicture();
        if (!selected || !editor.canTransformPicture())
            return;
        const auto original = horizontal ? selected->size.width() : selected->size.height();
        if (qAbs(cm - original * cmPerPixel) <= 0.005)
            return;
        auto size = selected->size;
        const qreal length = cm / cmPerPixel;
        if (selected->lockAspect)
            size *= length / original;
        else if (horizontal)
            size.setWidth(length);
        else
            size.setHeight(length);
        editor.setPictureSize(size, selected->lockAspect);
        sync();
    };
    QObject::connect(&editor, &PagedEditor::editorStateChanged, panel, sync);
    QObject::connect(width, &QDoubleSpinBox::editingFinished, panel, [width, commit] { commit(width->value(), true); });
    QObject::connect(height, &QDoubleSpinBox::editingFinished, panel, [height, commit] { commit(height->value(), false); });
    QObject::connect(lock, &QCheckBox::toggled, panel, [&editor](bool checked) {
        if (const auto selected = editor.selectedPicture())
            editor.setPictureSize(selected->size, checked);
    });
    return panel;
}

Commands create(QWidget &parent, PagedEditor &editor)
{
    Commands menus{
        pictureMenu(parent, u"更正", icon(u"highlight")),
        pictureMenu(parent, u"颜色", icon(u"fontColor")),
        pictureMenu(parent, u"透明度", icon(u"charShading")),
        pictureMenu(parent, u"更多", icon(u"chevronDown")),
        styleActions(parent, editor),
        pictureMenu(parent, u"边框", icon(u"border")),
        pictureMenu(parent, u"效果", icon(u"paraShading")),
        pictureMenu(parent, u"位置", positionPreview(1, 1)),
        pictureMenu(parent, u"环绕文字", ContextMenuAppearance::icon(ContextMenuAppearance::Symbol::Wrap)),
        pictureMenu(parent, u"排列", icon(u"alignObjects")),
        pictureMenu(parent, u"裁剪", ContextMenuAppearance::icon(ContextMenuAppearance::Symbol::Crop)),
    };
    const auto correction = [&](QStringView title, qreal brightness, qreal contrast) {
        auto *action = menus.correction->addAction(title.toString(), &editor, [&editor, brightness, contrast] {
            editor.formatPicture([=](PictureAppearance &appearance) {
                appearance.brightness = brightness;
                appearance.contrast = contrast;
            });
        });
        action->setCheckable(true);
        QObject::connect(menus.correction, &QMenu::aboutToShow, action, [&editor, action, brightness, contrast] {
            const auto selected = editor.selectedPicture();
            action->setChecked(selected && selected->appearance.brightness == brightness
                               && selected->appearance.contrast == contrast);
        });
    };
    correction(u"原始亮度和对比度", 0, 0);
    correction(u"提亮", 0.2, 0);
    correction(u"降低亮度", -0.2, 0);
    correction(u"增强对比度", 0, 0.25);
    correction(u"降低对比度", 0, -0.2);

    appearanceChoice(*menus.color, editor, u"原始颜色"_s, &PictureAppearance::color, PictureColor::Original);
    appearanceChoice(*menus.color, editor, u"灰度"_s, &PictureAppearance::color, PictureColor::Grayscale);
    appearanceChoice(*menus.color, editor, u"黑白"_s, &PictureAppearance::color, PictureColor::BlackAndWhite);
    for (const int amount : {0, 15, 30, 50, 75})
        appearanceChoice(*menus.transparency, editor, u"%1%"_s.arg(amount), &PictureAppearance::opacity, (100 - amount) / 100.0);

    menus.more->addAction(icon(u"picture"), u"更改图片…"_s, &editor, [&editor] { replaceImage(editor); });
    menus.more->addAction(u"压缩图片（150 ppi）"_s, &editor, [&editor] {
        if (!editor.compressPicture())
            QMessageBox::information(&editor, u"压缩图片"_s, u"当前图片无需降低分辨率。"_s);
    });
    menus.more->addAction(u"删除纯色背景"_s, &editor, [&editor] {
        if (!editor.removePictureBackground())
            QMessageBox::information(&editor, u"删除纯色背景"_s, u"未找到可从边缘移除的纯色背景。"_s);
    });
    menus.more->addSeparator();
    menus.more->addAction(icon(u"clearFormat"), u"重置图片格式"_s, &editor, [&editor] {
        editor.formatPicture([](PictureAppearance &appearance) { appearance = {}; });
    });
    menus.more->addAction(u"替代文字…"_s, &editor, [&editor] { editDescription(editor); });

    const auto border = [&](QStringView label, std::optional<PictureBorder> value) {
        appearanceChoice(*menus.border, editor, label.toString(), &PictureAppearance::border, value);
    };
    border(u"无边框", {});
    border(u"深色 · 1.5 磅", PictureBorder{QColor(u"#26394e"_s), 2});
    border(u"白色 · 3 磅", PictureBorder{Qt::white, 4});
    border(u"蓝色 · 2.25 磅", PictureBorder{QColor(u"#2b579a"_s), 3});
    appearanceChoice(*menus.effects, editor, u"无阴影"_s, &PictureAppearance::shadow, std::optional<PictureShadow>{});
    appearanceChoice(*menus.effects, editor, u"柔和阴影"_s, &PictureAppearance::shadow, std::optional(PictureShadow{}));

    addPositions(*menus.position, editor);
    QObject::connect(menus.wrap, &QMenu::aboutToShow, &editor, [&editor, wrap = menus.wrap] {
        wrap->clear();
        editor.addPictureWrappingActions(*wrap);
    });
    addArrange(*menus.arrange, editor);

    const std::pair<QStringView, qreal> ratios[] = {{u"正方形（1:1）", 1}, {u"横向（4:3）", 4.0 / 3},
        {u"宽屏（16:9）", 16.0 / 9}, {u"纵向（3:4）", 0.75}};
    for (const auto &[title, ratio] : ratios)
        menus.crop->addAction(title.toString(), &editor, [&editor, ratio] { editor.cropPictureToRatio(ratio); });
    menus.crop->addSeparator();
    menus.crop->addAction(u"精确裁剪…"_s, &editor, [&editor] { editCrop(editor); });
    menus.crop->addAction(u"取消裁剪"_s, &editor, [&editor] {
        editor.formatPicture([](PictureAppearance &appearance) { appearance.crop = {}; });
    });
    return menus;
}

}
