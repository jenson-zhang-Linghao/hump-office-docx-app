#include "ui/drawing/PicturePositionDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace {
using namespace Qt::StringLiterals;
constexpr qreal MillimetersPerPixel = 25.4 / 96;

template <typename Enum>
void addOptions(QComboBox &box, std::initializer_list<std::pair<QString, Enum>> options, Enum current)
{
    for (const auto &[title, value] : options)
        box.addItem(title, int(value));
    box.setCurrentIndex(qMax(0, box.findData(int(current))));
}

QDoubleSpinBox *measure(qreal pixels, qreal minimum = 0)
{
    auto *input = new QDoubleSpinBox;
    input->setDecimals(3);
    input->setSuffix(u" 毫米"_s);
    input->setRange(minimum, 10000);
    input->setValue(pixels * MillimetersPerPixel);
    return input;
}

struct AxisControls
{
    QComboBox *reference;
    QComboBox *alignment;
    QDoubleSpinBox *offset;
    qreal original;
    qreal displayed;

    AnchorAxis value() const
    {
        return {AnchorReference(reference->currentData().toInt()), AnchorAlignment(alignment->currentData().toInt()),
                offset->value() == displayed ? original : offset->value() / MillimetersPerPixel};
    }
};

AxisControls addAxis(QHBoxLayout &row, bool horizontal, const AnchorAxis &current)
{
    auto *group = new QGroupBox(horizontal ? u"水平位置"_s : u"垂直位置"_s);
    row.addWidget(group);
    auto *form = new QFormLayout(group);
    auto *reference = new QComboBox;
    using Ref = AnchorReference;
    if (horizontal) {
        addOptions(*reference, {{u"页面"_s, Ref::Page}, {u"页边距"_s, Ref::Margin}, {u"栏或单元格"_s, Ref::Column},
                                {u"字符"_s, Ref::Character}, {u"左页边距"_s, Ref::LeftMargin},
                                {u"右页边距"_s, Ref::RightMargin}, {u"内侧页边距"_s, Ref::InsideMargin},
                                {u"外侧页边距"_s, Ref::OutsideMargin}}, current.reference);
        if (current.reference == Ref::Paragraph) {
            reference->addItem(u"段落"_s, int(Ref::Paragraph));
            reference->setCurrentIndex(reference->count() - 1);
        }
    } else {
        addOptions(*reference, {{u"页面"_s, Ref::Page}, {u"页边距"_s, Ref::Margin}, {u"段落"_s, Ref::Paragraph},
                                {u"行"_s, Ref::Line}, {u"字符"_s, Ref::Character}, {u"上页边距"_s, Ref::TopMargin},
                                {u"下页边距"_s, Ref::BottomMargin}, {u"内侧页边距"_s, Ref::InsideMargin},
                                {u"外侧页边距"_s, Ref::OutsideMargin}}, current.reference);
    }
    auto *alignment = new QComboBox;
    using Align = AnchorAlignment;
    addOptions(*alignment, {{u"偏移"_s, Align::Offset}, {horizontal ? u"左对齐"_s : u"顶端对齐"_s, Align::Start},
                            {u"居中"_s, Align::Center}, {horizontal ? u"右对齐"_s : u"底端对齐"_s, Align::End},
                            {u"内侧"_s, Align::Inside}, {u"外侧"_s, Align::Outside}}, current.alignment);
    auto *offset = measure(current.offset, -10000);
    const auto toggle = [offset, alignment] { offset->setEnabled(alignment->currentData().toInt() == int(Align::Offset)); };
    QObject::connect(alignment, &QComboBox::currentIndexChanged, offset, toggle);
    toggle();
    form->addRow(u"相对于"_s, reference);
    form->addRow(u"对齐方式"_s, alignment);
    form->addRow(u"偏移量"_s, offset);
    return {reference, alignment, offset, current.offset, offset->value()};
}

}

std::optional<PictureAnchor> editPicturePosition(QWidget *parent, const PictureAnchor &current)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"图片位置"_s);
    auto *layout = new QVBoxLayout(&dialog);
    auto *axes = new QHBoxLayout;
    layout->addLayout(axes);
    const auto horizontalStart = current.simplePosition
        ? AnchorAxis{AnchorReference::Page, AnchorAlignment::Offset, current.simplePosition->x()} : current.horizontal;
    const auto verticalStart = current.simplePosition
        ? AnchorAxis{AnchorReference::Page, AnchorAlignment::Offset, current.simplePosition->y()} : current.vertical;
    const auto horizontal = addAxis(*axes, true, horizontalStart);
    const auto vertical = addAxis(*axes, false, verticalStart);
    auto *distances = new QGroupBox(u"环绕距离"_s);
    auto *form = new QFormLayout(distances);
    auto *side = new QComboBox;
    addOptions(*side, {{u"两侧"_s, WrapSide::Both}, {u"左侧"_s, WrapSide::Left},
                       {u"右侧"_s, WrapSide::Right}, {u"较宽的一侧"_s, WrapSide::Largest}}, current.side);
    side->setEnabled(current.wrap != PictureWrap::None && current.wrap != PictureWrap::TopAndBottom);
    auto *left = measure(current.distance.left());
    auto *right = measure(current.distance.right());
    auto *top = measure(current.distance.top());
    auto *bottom = measure(current.distance.bottom());
    const auto distanceInputs = {left, top, right, bottom};
    QList<qreal> displayed;
    for (const auto *input : distanceInputs)
        displayed.append(input->value());
    form->addRow(u"文字所在侧"_s, side);
    form->addRow(u"左"_s, left);
    form->addRow(u"右"_s, right);
    form->addRow(u"上"_s, top);
    form->addRow(u"下"_s, bottom);
    layout->addWidget(distances);

    auto *flags = new QHBoxLayout;
    auto *overlap = new QCheckBox(u"允许重叠"_s);
    overlap->setChecked(current.allowOverlap);
    auto *cell = new QCheckBox(u"在单元格内排版"_s);
    cell->setChecked(current.layoutInCell);
    flags->addWidget(overlap);
    flags->addWidget(cell);
    layout->addLayout(flags);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return {};

    auto result = current;
    if (horizontal.value() != horizontalStart || vertical.value() != verticalStart) {
        result.horizontal = horizontal.value();
        result.vertical = vertical.value();
        result.simplePosition.reset();
    }
    const auto distance = [&](int index, QDoubleSpinBox *input, qreal original) {
        return input->value() == displayed.at(index) ? original : input->value() / MillimetersPerPixel;
    };
    result.distance = QMarginsF(distance(0, left, current.distance.left()), distance(1, top, current.distance.top()),
                               distance(2, right, current.distance.right()), distance(3, bottom, current.distance.bottom()));
    result.side = WrapSide(side->currentData().toInt());
    result.allowOverlap = overlap->isChecked();
    result.layoutInCell = cell->isChecked();
    return result;
}
