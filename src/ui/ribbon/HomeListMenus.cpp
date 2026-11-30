#include "ui/ribbon/HomeListMenus.h"
#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "ui/ribbon/RibbonGallery.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QImage>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QSpinBox>
#include <algorithm>
#include <array>
#include <climits>
#include <memory>

namespace {
using namespace Qt::StringLiterals;

struct NumberPreset
{
    QStringView example;
    QStringView format;
    QStringView pattern;
};

constexpr NumberPreset Presets[] = {
    {u"1.  2.  3.", u"decimal", u"%1."},
    {u"1)  2)  3)", u"decimal", u"%1)"},
    {u"一、二、三、", u"chineseCounting", u"%1、"},
    {u"A.  B.  C.", u"upperLetter", u"%1."},
    {u"(一)  (二)  (三)", u"chineseCounting", u"(%1)"},
    {u"a)  b)  c)", u"lowerLetter", u"%1)"},
    {u"i.  ii.  iii.", u"lowerRoman", u"%1."},
    {u"I.  II.  III.", u"upperRoman", u"%1."},
    {u"01.  02.  03.", u"decimalZero", u"%1."},
    {u"①  ②  ③", u"decimalEnclosedCircle", u"%1"},
};

void addFormats(QComboBox &combo)
{
    for (const auto &preset : Presets)
        if (combo.findData(preset.format.toString()) < 0)
            combo.addItem(preset.example.toString(), preset.format.toString());
    combo.addItem(u"项目符号"_s, u"bullet"_s);
    combo.addItem(u"无编号"_s, u"none"_s);
}

void addButtons(QDialog &dialog, QBoxLayout &layout)
{
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout.addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
}

QHash<int, NumberingLevel> outlinePreset(QStringView preset)
{
    QHash<int, NumberingLevel> levels;
    constexpr QStringView mixed[] = {u"upperRoman", u"upperLetter", u"decimal", u"lowerLetter", u"lowerRoman",
                                     u"decimal", u"lowerLetter", u"lowerRoman", u"decimal"};
    const bool heading = preset.endsWith(u"heading");
    for (int i = 0; i < 9; ++i) {
        NumberingLevel item;
        item.heading = heading ? i + 1 : 0;
        const auto counter = u"%"_s + QString::number(i + 1);
        if (preset.startsWith(u"roman")) {
            item.format = mixed[i].toString();
            item.label = counter + (i == 3 || i == 5 || i == 7 ? u')' : u'.');
        } else if (preset == u"article-heading") {
            item.format = i == 0 ? u"upperRoman"_s : i == 1 ? u"decimalZero"_s : i == 2 ? u"lowerLetter"_s
                : i % 2 ? u"lowerRoman"_s : u"decimal"_s;
            item.label = i == 0 ? u"第 %1 条"_s : i == 1 ? u"节 %1.%2"_s : u"("_s + counter + u')';
            item.legal = i == 1;
        } else if (preset == u"chapter-heading") {
            item.format = i == 0 ? u"chineseCounting"_s : u"none"_s;
            item.label = i == 0 ? u"第%1章"_s : QString{};
        } else {
            QStringList parts;
            for (int j = 0; j <= i; ++j)
                parts.append(u"%"_s + QString::number(j + 1));
            item.label = parts.join(u'.');
            if (preset == u"decimal-dot")
                item.label += u'.';
        }
        levels.insert(i, item);
    }
    return levels;
}

QString bulletSymbol(const NumberingLevel &level)
{
    const auto &text = level.label;
    return text.isEmpty() || (text.front().unicode() >= 0xf000 && text.front().unicode() <= 0xf0ff) ? u"•"_s : text;
}

struct PreviewRow
{
    QString label;
    int indent = 0;
};

QIcon listPreview(const QList<PreviewRow> &rows)
{
    QImage image(70 * 2, 60 * 2, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    auto font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    const auto metrics = painter.fontMetrics();
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const auto &row = rows.at(i);
        const int top = 5 + 17 * int(i);
        const int x = 4 + row.indent;
        const auto label = metrics.elidedText(row.label, Qt::ElideRight, 48 - row.indent);
        const auto lineStart = x + metrics.horizontalAdvance(label) + (label.isEmpty() ? 0 : 4);
        painter.setPen(QColor(u"#263649"_s));
        painter.drawText(QRect(x, top, 62 - x, 15), Qt::AlignLeft | Qt::AlignVCenter, label);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(u"#a0a9b3"_s));
        painter.drawRoundedRect(QRectF(lineStart, top + 7, qMax(4, 65 - lineStart), 2), 1, 1);
    }
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}

QList<PreviewRow> numberRows(const NumberingLevel &level)
{
    QList<PreviewRow> rows;
    for (int i = 0; i < 3; ++i) {
        auto label = level.label.isEmpty() ? u"%1."_s : level.label;
        label.replace(u"%1"_s, numberingValue(int(qMin<qint64>(INT_MAX, qint64(level.start) + i)), level.format));
        rows.append({label});
    }
    return rows;
}

QList<PreviewRow> outlineRows(const QHash<int, NumberingLevel> &levels)
{
    QList<PreviewRow> rows;
    for (int i = 0; i < 3 && levels.contains(i); ++i) {
        const auto level = levels.value(i);
        auto label = level.label;
        if (level.format == u"bullet")
            label = bulletSymbol(level);
        else if (level.format == u"none")
            label.clear();
        else {
            for (int k = 0; k <= i; ++k) {
                const auto basis = levels.value(k);
                label.replace(u"%"_s + QString::number(k + 1),
                              numberingValue(basis.start, level.legal ? QStringView(u"decimal") : QStringView(basis.format)));
            }
        }
        if (level.heading)
            label += (label.isEmpty() ? QString{} : u" "_s) + u"标题 %1"_s.arg(level.heading);
        rows.append({label, i * 6});
    }
    return rows;
}

bool sameNumbers(const NumberingLevel &a, const NumberingLevel &b)
{
    return a.format == b.format && a.label == b.label && a.start == b.start;
}

bool sameOutline(const QHash<int, NumberingLevel> &a, const QHash<int, NumberingLevel> &b)
{
    if (a.size() != b.size())
        return false;
    for (auto it = a.cbegin(); it != a.cend(); ++it) {
        if (!b.contains(it.key()))
            return false;
        const auto other = b.value(it.key());
        if (!sameNumbers(it.value(), other) || it->heading != other.heading || it->legal != other.legal)
            return false;
    }
    return true;
}

QString customBullet(QWidget &window, const QString &initial)
{
    QDialog dialog(&window);
    dialog.setWindowTitle(u"定义新项目符号"_s);
    QVBoxLayout layout(&dialog);
    QFormLayout form;
    layout.addLayout(&form);
    QLineEdit symbol(initial.isEmpty() ? u"●"_s : initial);
    symbol.setMaxLength(12);
    form.addRow(u"符号字符"_s, &symbol);
    auto *gallery = new RibbonGallery(&dialog);
    QList<RibbonGallery::Tile> tiles;
    for (const auto glyph : {u"●", u"○", u"•", u"◦", u"■", u"□", u"▪", u"▫", u"◆", u"◇", u"❖", u"✦",
                             u"★", u"☆", u"✓", u"✔", u"✘", u"➢", u"➤", u"➔", u"※", u"♠", u"♣", u"♥", u"♦"}) {
        tiles.append({QString(glyph), QString(glyph), {}, symbol.text() == glyph, true,
                      [&symbol, glyph] { symbol.setText(QString(glyph)); }});
    }
    gallery->addSection({}, tiles, 7, QSize(36, 32));
    layout.addWidget(gallery);
    QLabel preview;
    preview.setTextFormat(Qt::PlainText);
    preview.setStyleSheet(u"background:#f4f7fb; padding:8px; color:#263649;"_s);
    layout.addWidget(&preview);
    addButtons(dialog, layout);
    const auto update = [&](const QString &text) {
        preview.setText(u"%1  项目符号示例文本"_s.arg(text.trimmed()));
        for (auto *button : gallery->findChildren<QToolButton *>()) {
            button->setCheckable(true);
            button->setChecked(button->text() == text.trimmed());
        }
    };
    QObject::connect(&symbol, &QLineEdit::textChanged, &dialog, update);
    update(symbol.text());
    symbol.selectAll();
    symbol.setFocus();
    return dialog.exec() == QDialog::Accepted ? symbol.text().trimmed() : QString{};
}

using PickNumber = std::function<void(const NumberingLevel &)>;

void customNumber(QWidget &window, const PickNumber &pick)
{
    QDialog dialog(&window);
    dialog.setWindowTitle(u"定义新的编号格式"_s);
    QVBoxLayout layout(&dialog);
    QFormLayout form;
    layout.addLayout(&form);
    QComboBox format;
    addFormats(format);
    format.removeItem(format.count() - 1);
    format.removeItem(format.count() - 1);
    form.addRow(u"编号样式"_s, &format);
    QLineEdit pattern(u"%1."_s);
    form.addRow(u"编号格式（%1 表示编号）"_s, &pattern);
    QSpinBox start;
    start.setRange(1, 9999);
    form.addRow(u"起始编号"_s, &start);
    QObject::connect(&format, &QComboBox::currentIndexChanged, &dialog, [&] {
        for (const auto &preset : Presets) {
            if (preset.format == format.currentData().toString()) {
                pattern.setText(preset.pattern.toString());
                break;
            }
        }
    });
    QLabel preview;
    preview.setStyleSheet(u"background:#f4f7fb; padding:8px;"_s);
    layout.addWidget(&preview);
    const auto read = [&] {
        NumberingLevel level;
        level.format = format.currentData().toString();
        level.label = pattern.text();
        level.start = start.value();
        return level;
    };
    const auto update = [&] { preview.setPixmap(listPreview(numberRows(read())).pixmap(QSize(70, 60))); };
    QObject::connect(&format, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(&pattern, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(&start, &QSpinBox::valueChanged, &dialog, update);
    update();
    addButtons(dialog, layout);
    if (dialog.exec() == QDialog::Accepted)
        pick(read());
}

void customOutline(QWidget &window, PagedEditor &editor, bool named)
{
    QDialog dialog(&window);
    dialog.setWindowTitle(named ? u"定义新的列表样式"_s : u"定义新的多级列表"_s);
    QVBoxLayout layout(&dialog);
    QLineEdit name;
    if (named) {
        name.setPlaceholderText(u"列表样式名称"_s);
        layout.addWidget(&name);
    }
    const auto current = editor.activeList();
    const auto defaults = outlinePreset(u"decimal-dot");
    auto *grid = new QGridLayout;
    layout.addLayout(grid);
    grid->addWidget(new QLabel(u"级别"_s), 0, 0);
    grid->addWidget(new QLabel(u"编号样式"_s), 0, 1);
    grid->addWidget(new QLabel(u"编号格式（%1–%9 表示各级编号）"_s), 0, 2);
    grid->addWidget(new QLabel(u"起始编号"_s), 0, 3);
    grid->addWidget(new QLabel(u"链接标题"_s), 0, 4);
    std::array<QComboBox *, 9> formats;
    std::array<QLineEdit *, 9> patterns;
    std::array<QSpinBox *, 9> starts;
    std::array<QCheckBox *, 9> headings;
    for (int i = 0; i < 9; ++i) {
        const auto level = current.value(i, defaults.value(i));
        auto *format = formats[i] = new QComboBox;
        addFormats(*format);
        format->setCurrentIndex(qMax(0, format->findData(level.format)));
        auto *pattern = patterns[i] = new QLineEdit(level.label);
        auto *start = starts[i] = new QSpinBox;
        start->setRange(1, 9999);
        start->setValue(level.start);
        auto *heading = headings[i] = new QCheckBox;
        heading->setChecked(level.heading != 0);
        grid->addWidget(new QLabel(QString::number(i + 1)), i + 1, 0);
        grid->addWidget(format, i + 1, 1);
        grid->addWidget(pattern, i + 1, 2);
        grid->addWidget(start, i + 1, 3);
        grid->addWidget(heading, i + 1, 4);
    }
    addButtons(dialog, layout);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QHash<int, NumberingLevel> levels;
    for (int i = 0; i < 9; ++i) {
        auto item = current.value(i, defaults.value(i));
        item.format = formats.at(i)->currentData().toString();
        item.label = patterns.at(i)->text();
        item.start = starts.at(i)->value();
        item.heading = headings.at(i)->isChecked() ? i + 1 : 0;
        levels.insert(i, item);
    }
    editor.applyListLevels(std::move(levels), name.text().trimmed());
}

template <typename Value, typename Equivalent>
void remember(QList<Value> &recent, const Value &value, Equivalent equivalent)
{
    recent.removeIf([&](const Value &item) { return equivalent(item, value); });
    recent.prepend(value);
    if (recent.size() > 5)
        recent.removeLast();
}

QList<int> documentListIds(const Numbering &numbering)
{
    auto ids = numbering.lists.keys();
    std::sort(ids.begin(), ids.end());
    return ids;
}
}

void populateHomeLists(QWidget &window, PagedEditor &editor, QMenu &bullets, QMenu &numbering, QMenu &multilevel,
                       QAction &toggleBullets, QAction &toggleNumbering)
{
    auto recentBullets = std::make_shared<QList<QString>>(QList<QString>{u"●"_s});
    auto recentNumbers = std::make_shared<QList<NumberingLevel>>(QList<NumberingLevel>{{1, u"decimal"_s, u"%1."_s}});
    const auto pickBullet = [&editor, recentBullets](const QString &glyph) {
        remember(*recentBullets, glyph, std::equal_to<QString>{});
        editor.applyList(u"bullet"_s, glyph);
    };
    const PickNumber pickNumber = [&editor, recentNumbers](const NumberingLevel &level) {
        remember(*recentNumbers, level, sameNumbers);
        editor.applyList(level.format, level.label, false, level.start);
    };
    QObject::connect(&toggleBullets, &QAction::triggered, &editor, [&editor, recentBullets, pickBullet] {
        if (editor.isList(true))
            editor.assignList(0);
        else
            pickBullet(recentBullets->value(0));
    });
    QObject::connect(&toggleNumbering, &QAction::triggered, &editor, [&editor, recentNumbers, pickNumber] {
        if (editor.isList(false))
            editor.assignList(0);
        else
            pickNumber(recentNumbers->value(0));
    });
    const auto currentLevel = [&editor] {
        const auto format = editor.paragraphFormat();
        return editor.numbering().level({format.intProperty(DocumentBlock::NumberingId),
                                        format.intProperty(DocumentBlock::NumberingLevel)});
    };
    auto *bulletGallery = RibbonGallery::insertInto(bullets);
    QObject::connect(&bullets, &QMenu::aboutToShow, bulletGallery, [&editor, bulletGallery, recentBullets, pickBullet, currentLevel] {
        bulletGallery->clear();
        const auto *level = currentLevel();
        const auto active = level && level->format == u"bullet" ? bulletSymbol(*level) : QString{};
        const auto tile = [&](const QString &glyph, std::function<void()> choose) {
            return RibbonGallery::Tile{glyph, glyph, {}, glyph == active, true, std::move(choose)};
        };
        QList<RibbonGallery::Tile> recent, library, document;
        for (const auto &glyph : *recentBullets)
            recent.append(tile(glyph, [pickBullet, glyph] { pickBullet(glyph); }));
        library.append({u"取消项目符号"_s, u"无"_s, {}, active.isEmpty(), true, [&editor] { editor.assignList(0); }});
        for (const auto item : {u"●", u"○", u"■", u"◆", u"❖", u"✓", u"➢", u"✦"}) {
            const QString glyph(item);
            library.append(tile(glyph, [pickBullet, glyph] { pickBullet(glyph); }));
        }
        QStringList shown;
        for (int id : documentListIds(editor.numbering())) {
            const auto *def = editor.numbering().level({id, 0});
            if (!def || def->format != u"bullet")
                continue;
            const auto glyph = bulletSymbol(*def);
            if (shown.contains(glyph))
                continue;
            shown.append(glyph);
            document.append(tile(glyph, [&editor, recentBullets, glyph, id] {
                remember(*recentBullets, glyph, std::equal_to<QString>{});
                editor.assignList(id);
            }));
        }
        bulletGallery->addSection(u"最近使用过的项目符号"_s, recent, 5, QSize(36, 36));
        bulletGallery->addSection(u"项目符号库"_s, library, 5, QSize(36, 36));
        bulletGallery->addSection(u"文档项目符号"_s, document, 5, QSize(36, 36));
        bulletGallery->fitContents();
    });
    bullets.addSeparator();
    bullets.addAction(u"定义新项目符号…"_s, &editor, [&window, currentLevel, pickBullet, recentBullets] {
        const auto *level = currentLevel();
        const auto symbol = customBullet(window, level && level->format == u"bullet" ? bulletSymbol(*level) : recentBullets->first());
        if (!symbol.isEmpty())
            pickBullet(symbol);
    });

    auto *numberGallery = RibbonGallery::insertInto(numbering, 440);
    QObject::connect(&numbering, &QMenu::aboutToShow, numberGallery, [&editor, numberGallery, recentNumbers, pickNumber, currentLevel] {
        numberGallery->clear();
        const auto *level = currentLevel();
        const auto tile = [&](const QString &name, const NumberingLevel &sample, std::function<void()> choose) {
            const auto rows = numberRows(sample);
            QStringList labels;
            for (const auto &row : rows)
                labels.append(row.label);
            return RibbonGallery::Tile{name.isEmpty() ? labels.join(u"  "_s) : name, {}, listPreview(rows),
                                       level && sameNumbers(*level, sample), true, std::move(choose)};
        };
        QList<RibbonGallery::Tile> recent, library, document;
        for (const auto &sample : *recentNumbers)
            recent.append(tile({}, sample, [pickNumber, sample] { pickNumber(sample); }));
        library.append({u"取消编号"_s, u"无"_s, {}, !level || level->format == u"bullet" || level->format == u"none", true, [&editor] { editor.assignList(0); }});
        for (const auto &preset : Presets) {
            const NumberingLevel sample{1, preset.format.toString(), preset.pattern.toString()};
            library.append(tile(preset.example.toString(), sample, [pickNumber, sample] { pickNumber(sample); }));
        }
        QList<NumberingLevel> shown;
        for (int id : documentListIds(editor.numbering())) {
            const auto *def = editor.numbering().level({id, 0});
            if (!def || def->format == u"bullet" || def->format == u"none"
                || std::ranges::any_of(shown, [&](const auto &other) { return sameNumbers(*def, other); }))
                continue;
            const auto sample = *def;
            shown.append(sample);
            document.append(tile(editor.numbering().names.value(id), sample, [&editor, recentNumbers, sample, id] {
                remember(*recentNumbers, sample, sameNumbers);
                editor.assignList(id);
            }));
        }
        numberGallery->addSection(u"最近使用过的编号格式"_s, recent, 3, QSize(78, 72), QSize(70, 60));
        numberGallery->addSection(u"编号库"_s, library, 3, QSize(78, 72), QSize(70, 60));
        numberGallery->addSection(u"文档编号格式"_s, document, 3, QSize(78, 72), QSize(70, 60));
        numberGallery->fitContents();
    });
    numbering.addSeparator();
    numbering.addAction(u"定义新的编号格式…"_s, &editor, [&window, pickNumber] { customNumber(window, pickNumber); });

    auto *outlineGallery = RibbonGallery::insertInto(multilevel, 450);
    auto *promote = multilevel.addAction(u"提升一级"_s, &editor, [&editor] { editor.changeListDepth(-1); });
    auto *demote = multilevel.addAction(u"降低一级"_s, &editor, [&editor] { editor.changeListDepth(1); });
    QObject::connect(&multilevel, &QMenu::aboutToShow, outlineGallery, [&editor, outlineGallery, promote, demote] {
        outlineGallery->clear();
        constexpr std::pair<QStringView, QStringView> outlines[] = {
            {u"1  1.1  1.1.1", u"decimal-bare"}, {u"1.  1.1.  1.1.1.", u"decimal-dot"},
            {u"I.  A.  1.", u"roman-alpha-decimal"}, {u"条款标题", u"article-heading"},
            {u"数字标题", u"decimal-heading"}, {u"罗马数字标题", u"roman-heading"}, {u"章节标题", u"chapter-heading"},
        };
        const auto active = editor.activeList();
        const auto format = editor.paragraphFormat();
        const int id = format.intProperty(DocumentBlock::NumberingId);
        const int depth = format.intProperty(DocumentBlock::NumberingLevel);
        const auto card = [](QString label, const QHash<int, NumberingLevel> &set, bool selected, std::function<void()> choose) {
            return RibbonGallery::Tile{std::move(label), {}, listPreview(outlineRows(set)), selected, true, std::move(choose)};
        };
        QList<RibbonGallery::Tile> current, library, document, levels;
        if (!active.isEmpty())
            current.append(card(u"当前列表"_s, active, true, {}));
        library.append({u"取消列表"_s, u"无"_s, {}, active.isEmpty(), true, [&editor] { editor.assignList(0); }});
        for (const auto &[label, key] : outlines) {
            const auto set = outlinePreset(key);
            library.append(card(label.toString(), set, sameOutline(active, set),
                                [&editor, set] { editor.applyListLevels(set); }));
        }
        QHash<int, NumberingLevel> symbols;
        for (int i = 0; i < 9; ++i) {
            constexpr QStringView glyphs[] = {u"●", u"○", u"■"};
            symbols.insert(i, {1, u"bullet"_s, glyphs[i % 3].toString()});
        }
        library.append(card(u"多级项目符号"_s, symbols, sameOutline(active, symbols),
                            [&editor] { editor.applyList(u"bullet"_s, u"●"_s, true); }));
        for (int documentId : documentListIds(editor.numbering())) {
            const auto set = editor.numbering().lists.value(documentId);
            if (set.size() > 1) {
                const auto name = editor.numbering().names.value(documentId, u"列表 %1"_s.arg(documentId));
                document.append(card(name, set, id == documentId, [&editor, documentId] { editor.assignList(documentId); }));
            }
        }
        for (int i = 0; i < 9; ++i)
            levels.append({u"第 %1 级"_s.arg(i + 1), QString::number(i + 1), {}, !active.isEmpty() && i == depth,
                           active.contains(i), [&editor, i] { editor.setListDepth(i); }});
        outlineGallery->addSection(u"当前列表"_s, current, 3, QSize(78, 72), QSize(70, 60));
        outlineGallery->addSection(u"列表库"_s, library, 3, QSize(78, 72), QSize(70, 60));
        outlineGallery->addSection(u"文档多级列表"_s, document, 3, QSize(78, 72), QSize(70, 60));
        outlineGallery->addSection(u"更改列表级别"_s, levels, 9, QSize(24, 24), {}, 3);
        outlineGallery->fitContents();
        promote->setEnabled(!active.isEmpty());
        demote->setEnabled(active.contains(depth + 1));
    });
    multilevel.addSeparator();
    multilevel.addAction(u"定义新的多级列表…"_s, &editor, [&window, &editor] { customOutline(window, editor, false); });
    multilevel.addAction(u"定义新的列表样式…"_s, &editor, [&window, &editor] { customOutline(window, editor, true); });
}
