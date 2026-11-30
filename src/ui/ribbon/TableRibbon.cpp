#include "ui/ribbon/TableRibbon.h"
#include "editor/PagedEditor.h"
#include "ui/contextmenu/ContextMenuAppearance.h"

#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QMenu>
#include <QMessageBox>
#include <QSpinBox>
#include <QPainter>
#include <QSignalBlocker>

namespace {
using namespace Qt::StringLiterals;
using ContextMenuAppearance::icon;
using ContextMenuAppearance::Symbol;

constexpr qreal PixelsPerCm = 96.0 / 2.54;
constexpr Qt::AlignmentFlag Horizontal[] = {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight};
constexpr QTextCharFormat::VerticalAlignment Vertical[] = {
    QTextCharFormat::AlignTop, QTextCharFormat::AlignMiddle, QTextCharFormat::AlignBottom,
};

QIcon gridIcon(int row, int column, bool alignment)
{
    QImage image(48, 48, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    image.setDevicePixelRatio(2);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(u"#294967"_s), 1.2, Qt::SolidLine, Qt::RoundCap));
    const QRectF frame(3, 4, 18, 16);
    if (alignment) {
        painter.drawRoundedRect(frame, 2, 2);
        painter.setPen(QPen(QColor(u"#187eae"_s), 1.3, Qt::SolidLine, Qt::RoundCap));
        const QPointF p(5 + column * 3, 7 + row * 4);
        painter.drawLine(p, p + QPointF(8, 0));
        painter.drawLine(p + QPointF(0, 2.5), p + QPointF(6, 2.5));
    } else {
        const auto rect = QRectF(column < 0 ? 3 : 3 + 6 * column, row < 0 ? 4 : 4 + 16.0 / 3 * row,
                                 column < 0 ? 18 : 6, row < 0 ? 16 : 16.0 / 3);
        painter.fillRect(rect, QColor(u"#c9e8ff"_s));
        painter.drawRoundedRect(frame, 1, 1);
        for (int i : {1, 2}) {
            painter.drawLine(QPointF(3 + i * 6, 4), QPointF(3 + i * 6, 20));
            painter.drawLine(QPointF(3, 4 + i * 16.0 / 3), QPointF(21, 4 + i * 16.0 / 3));
        }
    }
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}

QIcon insertionIcon(TableEdit edit)
{
    QImage image(48, 48, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    image.setDevicePixelRatio(2);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool row = edit == TableEdit::RowAbove || edit == TableEdit::RowBelow;
    const bool before = edit == TableEdit::RowAbove || edit == TableEdit::ColumnLeft;
    const QRectF frame(5, 5, 14, 14);
    painter.setPen(QPen(QColor(u"#294967"_s), 1.1, Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(QColor(u"#e7f4fe"_s));
    painter.drawRoundedRect(frame, 1, 1);
    painter.setPen(QPen(QColor(u"#187eae"_s), 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF direction = row ? QPointF(0, before ? -1 : 1) : QPointF(before ? -1 : 1, 0);
    const QPointF side = row ? QPointF(1, 0) : QPointF(0, 1);
    const QPointF tail(12, 12);
    const QPointF end = tail + direction * 9;
    painter.drawLine(tail, end);
    painter.drawLine(end, end - direction * 3 + side * 3);
    painter.drawLine(end, end - direction * 3 - side * 3);
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}

QDoubleSpinBox *dimension(QWidget *parent, const QString &label, qreal maximum = 55.88)
{
    auto *field = new QDoubleSpinBox(parent);
    field->setRange(0, maximum);
    field->setDecimals(2);
    field->setSingleStep(.1);
    field->setSuffix(u" cm"_s);
    field->setKeyboardTracking(false);
    field->setAccessibleName(label);
    return field;
}

bool confirm(QDialog &dialog, QFormLayout &form)
{
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}

void propertiesDialog(QWidget &window, PagedEditor &editor)
{
    const auto state = editor.tableLayoutState();
    if (!state.rows)
        return;
    QDialog dialog(&window);
    dialog.setWindowTitle(u"表格属性"_s);
    QFormLayout form(&dialog);
    QComboBox alignment;
    alignment.addItems({u"左对齐"_s, u"居中"_s, u"右对齐"_s});
    alignment.setCurrentIndex(state.tableAlignment.testFlag(Qt::AlignRight) ? 2
        : state.tableAlignment.testFlag(Qt::AlignHCenter) ? 1 : 0);
    form.addRow(u"表格对齐"_s, &alignment);
    auto *width = dimension(&dialog, u"表格宽度"_s, 200);
    width->setValue(state.width / PixelsPerCm);
    form.addRow(u"表格宽度"_s, width);
    QComboBox rule;
    rule.addItems({u"自动"_s, u"最小值"_s, u"固定值"_s});
    rule.setCurrentIndex(int(state.rowHeightRule));
    form.addRow(u"选中行的行高规则"_s, &rule);
    auto *height = dimension(&dialog, u"指定行高"_s);
    height->setValue(state.rowHeight.value_or(24) / PixelsPerCm);
    height->setEnabled(rule.currentIndex() != 0);
    form.addRow(u"指定行高"_s, height);
    QObject::connect(&rule, &QComboBox::currentIndexChanged, height, [height](int index) { height->setEnabled(index != 0); });
    if (!confirm(dialog, form))
        return;
    const auto chosenAlignment = Horizontal[alignment.currentIndex()];
    const auto chosenWidth = width->value() * PixelsPerCm;
    const auto chosenHeight = height->value() * PixelsPerCm;
    const auto mode = TableRowHeightRule(rule.currentIndex());
    const bool rowChanged = mode != state.rowHeightRule
        || (mode != TableRowHeightRule::Auto && qAbs(chosenHeight - state.rowHeight.value_or(0)) > .5);
    editor.setTableProperties(state.tableAlignment.testFlag(chosenAlignment) ? std::nullopt : std::optional(Qt::Alignment(chosenAlignment)),
                              qAbs(chosenWidth - state.width) > .5 ? std::optional(chosenWidth) : std::nullopt,
                              rowChanged ? std::optional(mode) : std::nullopt, chosenHeight);
}

void splitDialog(QWidget &window, PagedEditor &editor)
{
    const auto state = editor.tableLayoutState();
    if (!state.split)
        return;
    QDialog dialog(&window);
    dialog.setWindowTitle(u"拆分单元格"_s);
    QFormLayout form(&dialog);
    QSpinBox rows;
    QSpinBox columns;
    rows.setRange(1, 12);
    columns.setRange(1, 12);
    rows.setValue(state.splitRows);
    columns.setValue(state.splitRows == 1 && state.splitColumns == 1 ? 2 : state.splitColumns);
    form.addRow(u"拆成几行"_s, &rows);
    form.addRow(u"拆成几列"_s, &columns);
    if (!confirm(dialog, form) || rows.value() * columns.value() == 1)
        return;
    if (!editor.splitTableCell(rows.value(), columns.value()))
        QMessageBox::information(&window, dialog.windowTitle(), u"拆分后的行列数超出该表格可用范围。"_s);
}

void marginsDialog(QWidget &window, PagedEditor &editor)
{
    const auto state = editor.tableLayoutState();
    if (!state.rows)
        return;
    QDialog dialog(&window);
    dialog.setWindowTitle(u"单元格边距"_s);
    QFormLayout form(&dialog);
    const auto fields = [&](const QString &label, qreal inset) {
        auto *field = dimension(&dialog, label, 2.54);
        field->setValue(inset / PixelsPerCm);
        form.addRow(label, field);
        return field;
    };
    auto *top = fields(u"上边距"_s, state.cellMargins.top());
    auto *bottom = fields(u"下边距"_s, state.cellMargins.bottom());
    auto *left = fields(u"左边距"_s, state.cellMargins.left());
    auto *right = fields(u"右边距"_s, state.cellMargins.right());
    if (confirm(dialog, form))
        editor.setTableCellMargins(QMarginsF(left->value(), top->value(), right->value(), bottom->value()) * PixelsPerCm);
}

}

TableRibbonCommands createTableRibbon(QWidget &window, PagedEditor &editor, QAction &sort)
{
    const auto action = [&window, &editor](QStringView name, const QIcon &artwork, auto callback) {
        auto *item = new QAction(artwork, name.toString(), &window);
        QObject::connect(item, &QAction::triggered, &editor, callback);
        return item;
    };
    const auto menu = [&window](QStringView name, const QIcon &artwork) {
        auto *popup = new QMenu(name.toString(), &window);
        ContextMenuAppearance::style(*popup);
        popup->setIcon(artwork);
        return popup;
    };
    TableRibbonCommands tools {
        .selection = menu(u"选择", icon(u"selectionPane")),
        .deleteMenu = menu(u"删除", icon(Symbol::Delete)),
        .merge = action(u"合并单元格", icon(Symbol::Merge), [&editor] { editor.editTable(TableEdit::Merge); }),
        .split = action(u"拆分单元格", icon(Symbol::Split), [&window, &editor] { splitDialog(window, editor); }),
        .autoFit = menu(u"自动调整", icon(u"table")),
        .height = dimension(&window, u"行高"_s),
        .width = dimension(&window, u"列宽"_s, 200),
        .distributeRows = action(u"平均分布行", icon(Symbol::Row), [&editor] { editor.distributeTableRows(); }),
        .distributeColumns = action(u"平均分布列", icon(Symbol::Column), [&editor] { editor.distributeTableColumns(); }),
        .repeatHeader = action(u"重复标题行", gridIcon(0, -1, false), [&editor] { editor.toggleTableHeader(); }),
        .more = menu(u"更多", icon(u"chevronDown")),
    };
    const auto add = [&editor](QMenu &popup, QStringView title, const QIcon &artwork, auto apply) {
        return popup.addAction(artwork, title.toString(), &editor, apply);
    };
    add(*tools.selection, u"选择单元格", gridIcon(0, 0, false), [&editor] { editor.selectTableScope(TableSelectionScope::Cell); });
    add(*tools.selection, u"选择行", gridIcon(1, -1, false), [&editor] { editor.selectTableScope(TableSelectionScope::Row); });
    add(*tools.selection, u"选择列", gridIcon(-1, 1, false), [&editor] { editor.selectTableScope(TableSelectionScope::Column); });
    add(*tools.selection, u"选择整张表格", gridIcon(-1, -1, false), [&editor] { editor.selectTableScope(TableSelectionScope::Table); });

    auto *deleteRows = add(*tools.deleteMenu, u"删除所选行", icon(Symbol::Row), [&editor] { editor.editTable(TableEdit::DeleteRows); });
    auto *deleteColumns = add(*tools.deleteMenu, u"删除所选列", icon(Symbol::Column), [&editor] { editor.editTable(TableEdit::DeleteColumns); });
    tools.deleteMenu->addSeparator();
    add(*tools.deleteMenu, u"删除整张表格", icon(Symbol::Delete), [&editor] { editor.deleteTable(); });
    static constexpr std::pair<QStringView, TableEdit> insertions[] = {
        {u"上方插行", TableEdit::RowAbove}, {u"下方插行", TableEdit::RowBelow},
        {u"左侧插列", TableEdit::ColumnLeft}, {u"右侧插列", TableEdit::ColumnRight},
    };
    for (int i = 0; i < int(tools.insert.size()); ++i) {
        const auto [title, edit] = insertions[i];
        tools.insert.at(i) = action(title, insertionIcon(edit), [&editor, edit] { editor.editTable(edit); });
    }
    add(*tools.autoFit, u"根据内容调整列宽", icon(u"table"), [&editor] { editor.autoFitTable(TableAutoFit::Contents); });
    add(*tools.autoFit, u"适应版心宽度", gridIcon(-1, -1, false), [&editor] { editor.autoFitTable(TableAutoFit::Window); });
    add(*tools.autoFit, u"固定当前列宽", icon(Symbol::Column), [&editor] { editor.autoFitTable(TableAutoFit::Fixed); });
    for (auto *field : {tools.height, tools.width}) {
        field->setSpecialValueText(u"混合"_s);
        field->setFixedWidth(78);
    }
    QObject::connect(tools.height, &QDoubleSpinBox::valueChanged, &editor, [&editor](qreal cm) {
        if (cm > 0)
            editor.setTableRowHeight(cm * PixelsPerCm);
    });
    QObject::connect(tools.width, &QDoubleSpinBox::valueChanged, &editor, [&editor](qreal cm) {
        if (cm > 0)
            editor.setTableColumnWidth(cm * PixelsPerCm);
    });

    const QStringView horizontalNames[] = {u"左对齐", u"水平居中", u"右对齐"};
    const QStringView verticalNames[] = {u"顶端", u"垂直居中", u"底端"};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            auto *item = action(verticalNames[row].toString() + u" · "_s + horizontalNames[column], gridIcon(row, column, true),
                                [&editor, row, column] { editor.alignTableCells(Horizontal[column], Vertical[row]); });
            item->setCheckable(true);
            tools.alignment.at(row * 3 + column) = item;
        }
    }
    tools.repeatHeader->setCheckable(true);
    add(*tools.more, u"表格属性…", icon(u"table"), [&window, &editor] { propertiesDialog(window, editor); });
    add(*tools.more, u"单元格边距…", icon(u"firstLine"), [&window, &editor] { marginsDialog(window, editor); });
    auto *gridlines = add(*tools.more, u"查看网格线", gridIcon(-1, -1, false), [&editor](bool on) { editor.setTableGridlines(on); });
    gridlines->setCheckable(true);
    tools.more->addSeparator();
    tools.more->addAction(&sort);

    const auto sync = [tools, &editor, deleteRows, deleteColumns, gridlines] {
        const auto state = editor.tableLayoutState();
        const bool hasTable = state.rows > 0;
        for (auto *popup : {tools.selection, tools.deleteMenu, tools.autoFit, tools.more})
            popup->setEnabled(hasTable);
        deleteRows->setEnabled(hasTable && state.rows > state.rowCount);
        deleteColumns->setEnabled(hasTable && state.columns > state.columnCount);
        for (int i = 0; i < int(tools.insert.size()); ++i)
            tools.insert.at(i)->setEnabled(hasTable && editor.canApplyTableEdit(insertions[i].second));
        tools.merge->setEnabled(state.merge);
        tools.split->setEnabled(state.split);
        tools.distributeRows->setEnabled(state.rows > 1);
        tools.distributeColumns->setEnabled(state.columns > 1);
        tools.repeatHeader->setEnabled(state.canRepeatHeader);
        tools.repeatHeader->setChecked(state.repeatHeader);
        gridlines->setChecked(state.gridlines);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                auto *item = tools.alignment.at(row * 3 + column);
                item->setEnabled(hasTable);
                item->setChecked(state.horizontal == Qt::Alignment(Horizontal[column]) && state.vertical == Vertical[row]);
            }
        }
        for (const auto &[field, size] : {std::pair{tools.height, state.rowHeight}, {tools.width, state.columnWidth}}) {
            field->setEnabled(hasTable);
            if (!field->hasFocus()) {
                const QSignalBlocker blocker(field);
                field->setValue(size.value_or(0) / PixelsPerCm);
            }
        }
    };
    QObject::connect(&editor, &PagedEditor::editorStateChanged, &window, sync);
    sync();
    return tools;
}
