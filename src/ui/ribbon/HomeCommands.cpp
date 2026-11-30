#include "ui/ribbon/HomeCommands.h"
#include "ui/ribbon/HomeListMenus.h"
#include "ui/ribbon/RibbonColors.h"
#include "ui/ribbon/RibbonGallery.h"
#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "model/style/GalleryStyles.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <functional>
#include <memory>

namespace {
using namespace Qt::StringLiterals;

QIcon previewStyle(const GalleryStyle &style)
{
    QImage image(88 * 2, 32 * 2, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    auto font = QFont(u"Georgia"_s);
    font.setPixelSize(qBound(13, qRound(style.points * 1.11), 25));
    font.setBold(style.bold);
    font.setItalic(style.italic);
    if (style.smallCaps)
        font.setCapitalization(QFont::SmallCaps);
    painter.setFont(font);
    painter.setPen(style.ink ? QColor::fromRgba(style.ink) : QColor(u"#263649"_s));
    const auto metrics = painter.fontMetrics();
    QString sample = u"AaBbCcDd"_s;
    while (sample.size() > 1 && metrics.horizontalAdvance(sample) > 86)
        sample.chop(1);
    painter.drawText(QRect(0, 0, 88, 32), Qt::AlignCenter, sample);
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}

QIcon borderIcon(TableBorder mode)
{
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    const QRectF frame(2, 2, 12, 12);
    const QPointF center = frame.center();
    const QLineF lines[] = {
        {frame.topLeft(), frame.topRight()}, {frame.topRight(), frame.bottomRight()},
        {frame.bottomLeft(), frame.bottomRight()}, {frame.topLeft(), frame.bottomLeft()},
        {frame.topLeft(), frame.bottomRight()}, {frame.topRight(), frame.bottomLeft()},
        {QPointF(frame.left(), center.y()), QPointF(frame.right(), center.y())},
        {QPointF(center.x(), frame.top()), QPointF(center.x(), frame.bottom())},
    };
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(u"#a2acb8"_s), 0.75, Qt::DotLine));
    for (int i : {0, 1, 2, 3, 6, 7})
        painter.drawLine(lines[i]);
    painter.setPen(QPen(QColor(u"#294967"_s), 1.4));
    for (int i = 0; i < 8; ++i) {
        const bool outside = i < 4;
        const bool inside = i >= 6;
        if ((i < 6 && int(mode) == i) || (outside && (mode == TableBorder::Outside || mode == TableBorder::All))
            || (inside && (mode == TableBorder::Inside || mode == TableBorder::All))
            || (i == 6 && mode == TableBorder::InsideHorizontal) || (i == 7 && mode == TableBorder::InsideVertical)) {
            if (mode != TableBorder::None)
                painter.drawLine(lines[i]);
        }
    }
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}

void sortDialog(QWidget &window, PagedEditor &editor)
{
    QDialog dialog(&window);
    dialog.setWindowTitle(u"排序"_s);
    QFormLayout form(&dialog);
    QSpinBox column;
    const int columns = editor.sortingColumnCount();
    if (columns) {
        column.setRange(1, columns);
        form.addRow(u"排序列"_s, &column);
    }
    QComboBox type;
    type.addItems({u"文字"_s, u"数字"_s, u"日期"_s});
    form.addRow(u"类型"_s, &type);
    QComboBox order;
    order.addItems({u"升序"_s, u"降序"_s});
    form.addRow(u"顺序"_s, &order);
    QCheckBox header(u"保留首行作为标题"_s);
    form.addRow(&header);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted
        && !editor.sortSelection(column.value() - 1, SortType(type.currentIndex()), order.currentIndex() == 1, header.isChecked()))
        QMessageBox::information(&window, u"排序"_s, u"请选择至少两个可编辑段落或表格行。表格排序要求选中的行没有合并单元格或嵌套表格。"_s);
}

void inlineDialog(QWidget &window, PagedEditor &editor, InlineLayout kind, const QString &title)
{
    QDialog dialog(&window);
    dialog.setWindowTitle(title);
    QFormLayout form(&dialog);
    const auto selected = editor.inlineLayoutText();
    const auto format = editor.inlineLayoutFormat();
    const bool editing = format.intProperty(InlineTypography::Kind) == int(kind);
    const auto initial = editing ? format.stringProperty(InlineTypography::Option) : QString{};
    QLineEdit text(selected.isEmpty() ? kind == InlineLayout::Enclosed ? u"字"_s
        : kind == InlineLayout::Horizontal ? u"12"_s : u"中文版式"_s : selected);
    form.addRow(u"文字"_s, &text);
    QComboBox options;
    QCheckBox flag(kind == InlineLayout::Enclosed ? u"增大圈号"_s : u"压缩至适合行宽"_s);
    QDoubleSpinBox width;
    if (kind == InlineLayout::Enclosed) {
        options.addItems({u"○ 圆形"_s, u"□ 正方形"_s, u"△ 三角形"_s, u"◇ 菱形"_s});
        options.setCurrentIndex(int(qMax(qsizetype(0), initial.isEmpty() ? qsizetype(0) : InlineTypography::Shapes.indexOf(initial))));
        flag.setChecked(editing && format.boolProperty(InlineTypography::Enlarged));
        form.addRow(u"圈号"_s, &options);
        form.addRow(&flag);
    } else if (kind == InlineLayout::TwoLines) {
        options.addItem(u"( )"_s, u"round"_s);
        options.addItem(u"[ ]"_s, u"square"_s);
        options.addItem(u"{ }"_s, u"curly"_s);
        options.addItem(u"〈 〉"_s, u"angle"_s);
        options.addItem(u"无"_s, u"none"_s);
        options.setCurrentIndex(qMax(0, options.findData(initial)));
        form.addRow(u"括号"_s, &options);
    } else if (kind == InlineLayout::FitWidth) {
        width.setRange(12, 360);
        width.setValue(editing ? initial.toDouble() * 72 / 96 : 36);
        width.setSuffix(u" 磅"_s);
        form.addRow(u"目标宽度"_s, &width);
    } else if (kind == InlineLayout::Horizontal) {
        flag.setChecked(!editing || initial != u"0");
        form.addRow(&flag);
    }
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *remove = buttons.addButton(u"取消版式"_s, QDialogButtonBox::ResetRole);
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
    text.selectAll();
    const auto result = dialog.exec();
    if (result == 2) {
        editor.setInlineLayout(InlineLayout::None, {}, false);
    } else if (result == QDialog::Accepted) {
        QString option;
        if (kind == InlineLayout::Enclosed)
            option = InlineTypography::Shapes.mid(options.currentIndex(), 1).toString();
        else if (kind == InlineLayout::TwoLines)
            option = options.currentData().toString();
        else if (kind == InlineLayout::FitWidth)
            option = QString::number(width.value() * 96 / 72);
        else if (kind == InlineLayout::Horizontal)
            option = flag.isChecked() ? u"1"_s : u"0"_s;
        editor.setInlineLayout(kind, option, kind == InlineLayout::Enclosed && flag.isChecked(), text.text().trimmed());
    }
}

void tableBorders(QMenu &menu, PagedEditor &editor)
{
    const auto pen = std::make_shared<QPen>(QColor(u"#000000"_s));
    pen->setWidthF(4.0 / 6);
    constexpr std::pair<QStringView, TableBorder> borders[] = {
        {u"下框线", TableBorder::Bottom}, {u"上框线", TableBorder::Top},
        {u"左框线", TableBorder::Left}, {u"右框线", TableBorder::Right},
        {u"无框线", TableBorder::None}, {u"所有框线", TableBorder::All},
        {u"外侧框线", TableBorder::Outside}, {u"内部框线", TableBorder::Inside},
        {u"内部横框线", TableBorder::InsideHorizontal}, {u"内部竖框线", TableBorder::InsideVertical},
        {u"左上到右下斜线", TableBorder::DiagonalDown}, {u"右上到左下斜线", TableBorder::DiagonalUp},
    };
    for (const auto &[label, mode] : borders) {
        if (mode == TableBorder::None || mode == TableBorder::DiagonalDown)
            menu.addSeparator();
        menu.addAction(borderIcon(mode), label.toString(), &editor, [&editor, mode, pen] { editor.applyTableBorder(mode, *pen); });
    }
    menu.addSeparator();
    auto *colors = menu.addMenu(u"线条颜色"_s);
    populateRibbonColors(*colors, RibbonColorPalette::Border, [pen](QColor color) { pen->setColor(color); },
                         [pen] { return pen->color(); });
    auto *widths = menu.addMenu(u"线条粗细"_s);
    for (const auto point : {.5, .75, 1.0, 1.5, 2.25, 3.0})
        widths->addAction(u"%1 磅"_s.arg(point), &menu, [pen, point] { pen->setWidthF(point * 96 / 72); });
    auto *styles = menu.addMenu(u"线型"_s);
    styles->addAction(u"实线"_s, &menu, [pen] { pen->setStyle(Qt::SolidLine); });
    styles->addAction(u"虚线"_s, &menu, [pen] { pen->setStyle(Qt::DashLine); });
    styles->addAction(u"点线"_s, &menu, [pen] { pen->setStyle(Qt::DotLine); });
}

}

HomeCommands createHomeCommands(QWidget &window, PagedEditor &editor)
{
    const auto action = [&](QString name, auto apply) {
        auto *result = new QAction(name, &window);
        QObject::connect(result, &QAction::triggered, &editor, apply);
        return result;
    };
    const auto menu = [&](QString title) {
        auto *popup = new QMenu(title, &window);
        popup->setStyleSheet(uR"(
            QMenu { background: #ffffff; border: 1px solid #c9d3de; padding: 4px 0; }
            QMenu::item { padding: 5px 26px 5px 12px; color: #243247; }
            QMenu::item:selected { background: #e7f1fb; }
            QMenu::item:disabled { color: #9aA4b1; }
            QMenu::separator { height: 1px; background: #dfe5ed; margin: 3px 7px; }
        )"_s);
        return popup;
    };
    HomeCommands home {
        .painter = action(u"格式刷"_s, [&editor] { editor.toggleFormatPainter(); }),
        .continuousPainter = action(u"连续使用格式刷"_s, [&editor] { editor.toggleFormatPainter(true); }),
        .clearFormat = action(u"清除所有格式"_s, [&editor] { editor.clearFormatting(); }),
        .enclosed = action(u"带圈字符"_s, [&window, &editor] { inlineDialog(window, editor, InlineLayout::Enclosed, u"带圈字符"_s); }),
        .sort = action(u"排序"_s, [&window, &editor] { sortDialog(window, editor); }),
        .marks = action(u"显示/隐藏编辑标记"_s, [&editor](bool show) { editor.setShowEditingMarks(show); }),
        .toggleBullets = new QAction(u"项目符号"_s, &window),
        .toggleNumbering = new QAction(u"编号"_s, &window),
        .letterCase = menu(u"更改大小写"_s),
        .highlight = menu(u"突出显示"_s),
        .fontPalette = menu(u"字体颜色"_s),
        .textShading = menu(u"字符底纹"_s),
        .paragraphShading = menu(u"底纹"_s),
        .bullets = menu(u"项目符号"_s),
        .numbering = menu(u"编号"_s),
        .multilevel = menu(u"多级列表"_s),
        .asian = menu(u"中文版式"_s),
        .borders = menu(u"边框"_s),
        .styles = menu(u"样式库"_s),
    };
    home.painter->setCheckable(true);
    home.marks->setCheckable(true);
    home.toggleBullets->setCheckable(true);
    home.toggleNumbering->setCheckable(true);
    auto *copyFormat = action(u"复制格式"_s, [&editor] { editor.copyFormatting(); });
    copyFormat->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    auto *pasteFormat = action(u"粘贴格式"_s, [&editor] { editor.pasteFormatting(); });
    pasteFormat->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V));
    window.addActions({copyFormat, pasteFormat});

    constexpr std::pair<QStringView, TextCase> cases[] = {
        {u"句首字母大写", TextCase::Sentence}, {u"小写", TextCase::Lower}, {u"大写", TextCase::Upper},
        {u"每个单词首字母大写", TextCase::Title}, {u"切换大小写", TextCase::Toggle},
        {u"半角", TextCase::HalfWidth}, {u"全角", TextCase::FullWidth},
    };
    for (const auto &[label, mode] : cases)
        home.letterCase->addAction(label.toString(), &editor, [&editor, mode] { editor.changeCase(mode); });
    const auto brushColor = [](QBrush brush) { return brush.style() == Qt::NoBrush ? QColor{} : brush.color(); };
    populateRibbonColors(*home.highlight, RibbonColorPalette::Highlight, [&editor](QColor color) {
        editor.setTextBackground(color, true);
    }, [&editor] { return editor.characterFormat().property(DocumentBlock::Highlight).value<QColor>(); });
    populateRibbonColors(*home.textShading, RibbonColorPalette::Shading, [&editor](QColor color) {
        editor.setTextBackground(color, false);
    }, [&editor, brushColor] { return brushColor(editor.characterFormat().background()); });
    populateRibbonColors(*home.paragraphShading, RibbonColorPalette::Shading, [&editor](QColor color) {
        editor.setParagraphBackground(color);
    }, [&editor, brushColor] { return brushColor(editor.paragraphFormat().background()); });
    populateRibbonColors(*home.fontPalette, RibbonColorPalette::Font, [&editor](QColor color) {
        QTextCharFormat format;
        format.setForeground(color.isValid() ? QBrush(color) : QBrush{});
        editor.formatText(format);
    }, [&editor, brushColor] { return brushColor(editor.characterFormat().foreground()); });

    populateHomeLists(window, editor, *home.bullets, *home.numbering, *home.multilevel,
                      *home.toggleBullets, *home.toggleNumbering);
    constexpr std::pair<QStringView, InlineLayout> asian[] = {
        {u"纵横混排", InlineLayout::Horizontal}, {u"合并字符", InlineLayout::Combine},
        {u"双行合一", InlineLayout::TwoLines}, {u"调整宽度", InlineLayout::FitWidth},
    };
    for (const auto &[name, kind] : asian)
        home.asian->addAction(name.toString(), &editor, [&window, &editor, kind, name] {
            inlineDialog(window, editor, kind, name.toString());
        });
    home.asian->addSeparator();
    home.asian->addAction(u"取消中文版式"_s, &editor, [&editor] { editor.setInlineLayout(InlineLayout::None, {}, false); });
    tableBorders(*home.borders, editor);

    auto *gallery = RibbonGallery::insertInto(*home.styles);
    QList<QAction *> styles;
    for (const auto &style : GalleryStyles) {
        auto *preset = action(style.label.toString(), [&editor, style] { editor.applyGalleryStyle(style); });
        preset->setData(style.id.toString());
        preset->setIcon(previewStyle(style));
        styles.append(preset);
        if (home.styleCards.size() < 4)
            home.styleCards.append(preset);
    }
    QObject::connect(home.styles, &QMenu::aboutToShow, gallery, [gallery, styles, &editor] {
        const auto paragraph = editor.paragraphFormat().stringProperty(DocumentBlock::ParagraphStyle);
        const auto character = editor.characterFormat().stringProperty(DocumentBlock::CharacterStyle);
        QList<RibbonGallery::Tile> tiles;
        for (auto *preset : styles) {
            const auto id = preset->data().toString();
            const bool active = id == paragraph || id == character || (id == u"Normal" && paragraph.isEmpty());
            tiles.append({preset->text(), preset->text(), preset->icon(), active, true, [preset] { preset->trigger(); }});
        }
        gallery->clear();
        gallery->addSection({}, tiles, 4, QSize(94, 62), QSize(88, 32));
        gallery->fitContents();
    });
    home.styles->addSeparator();
    home.styles->addAction(u"清除格式"_s, home.clearFormat, &QAction::trigger);
    const auto sync = [home, &editor, copyFormat, pasteFormat] {
        const bool writable = editor.canFormat();
        const bool body = writable && !editor.isEditingTextBox();
        for (auto *action : {home.clearFormat, copyFormat, pasteFormat})
            action->setEnabled(writable);
        for (auto *action : {home.enclosed, home.toggleBullets, home.toggleNumbering})
            action->setEnabled(body);
        const auto listId = editor.paragraphFormat().intProperty(DocumentBlock::NumberingId);
        const auto level = editor.paragraphFormat().intProperty(DocumentBlock::NumberingLevel);
        const auto *current = editor.numbering().level({listId, level});
        home.toggleBullets->setChecked(current && current->format == u"bullet");
        home.toggleNumbering->setChecked(current && current->format != u"bullet" && current->format != u"none");
        home.painter->setEnabled(body || editor.formatPainterActive());
        home.painter->setChecked(editor.formatPainterActive());
        const bool inTable = editor.hasTableTarget();
        home.sort->setEnabled(body && (editor.hasSelection() || inTable));
        home.borders->menuAction()->setEnabled(inTable);
        for (auto *menu : {home.letterCase, home.highlight, home.fontPalette, home.textShading, home.paragraphShading,
                           home.styles})
            menu->menuAction()->setEnabled(writable);
        for (auto *menu : {home.bullets, home.numbering, home.multilevel, home.asian})
            menu->menuAction()->setEnabled(body);
        const auto style = editor.paragraphFormat().stringProperty(DocumentBlock::ParagraphStyle);
        for (auto *card : home.styleCards) {
            card->setEnabled(writable);
            card->setCheckable(true);
            card->setChecked(style == card->data().toString() || (style.isEmpty() && card == home.styleCards.first()));
        }
    };
    QObject::connect(&editor, &PagedEditor::editorStateChanged, &window, sync);
    sync();
    return home;
}
