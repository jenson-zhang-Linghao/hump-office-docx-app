#include "ui/ribbon/TypographyMenus.h"
#include "ui/ribbon/FontFamilyNames.h"

#include <QCollator>
#include <QComboBox>
#include <QFontDatabase>
#include <QHash>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QProxyStyle>
#include <QScreen>
#include <QStyleFactory>
#include <QStyledItemDelegate>
#include <algorithm>

namespace {

using namespace Qt::StringLiterals;

constexpr int FontMenuWidth = 220;
constexpr int SizeMenuWidth = 66;
constexpr int LabelChromeWidth = 35;
constexpr int FontPreviewWidth = 58;
constexpr int DocumentFont = Qt::UserRole + 1;

class TypographyMenuStyle final : public QProxyStyle
{
public:
    explicit TypographyMenuStyle(QWidget *owner)
        : QProxyStyle(QStyleFactory::create(u"Fusion"_s))
    {
        setParent(owner);
    }

    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                  QStyleHintReturn *result) const override
    {
        if (hint == SH_ComboBox_Popup)
            return 0;
        return QProxyStyle::styleHint(hint, option, widget, result);
    }
};

class TypographyMenuItem final : public QStyledItemDelegate
{
public:
    TypographyMenuItem(QListView *view, bool fontPreview) : QStyledItemDelegate(view), m_fontPreview(fontPreview) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto name = index.data().toString();
        const QFontMetrics metrics(option.font);
        return {metrics.horizontalAdvance(name) + 24 + (m_fontPreview ? FontPreviewWidth : 0),
                qMax(m_fontPreview ? 29 : 26, metrics.height() + 10)};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        const auto row = option.rect.adjusted(3, 1, -3, -1);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        if (selected || option.state.testFlag(QStyle::State_MouseOver)) {
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(selected ? QColor(u"#e1edfc"_s) : QColor(u"#f0f4f9"_s));
            painter->drawRoundedRect(row, 4, 4);
        }

        QRect text = row.adjusted(8, 0, -8, 0);
        painter->setFont(option.font);
        painter->setPen(QColor(selected ? u"#1d4f89"_s : u"#253248"_s));
        const auto name = index.data().toString();
        if (m_fontPreview) {
            const QRect preview(text.right() - FontPreviewWidth + 12, text.top(), FontPreviewWidth - 11, text.height());
            text.setRight(preview.left() - 12);
            auto sampleFont = option.font;
            sampleFont.setFamily(index.data(Qt::UserRole).toString());
            painter->setFont(sampleFont);
            painter->setPen(QColor(u"#5e718d"_s));
            const auto sample = FontFamilyNames::containsHan(name) ? u"中文"_s : u"Aa"_s;
            painter->drawText(preview, Qt::AlignVCenter | Qt::AlignRight | Qt::TextSingleLine, sample);
            painter->setFont(option.font);
            painter->setPen(QColor(selected ? u"#1d4f89"_s : u"#253248"_s));
        }
        const QFontMetrics metrics(option.font);
        painter->drawText(text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                          metrics.elidedText(name, Qt::ElideRight, text.width()));
        painter->restore();
    }

private:
    bool m_fontPreview;
};

class TypographyMenu final : public QComboBox
{
public:
    explicit TypographyMenu(bool fontPreview) : m_fontPreview(fontPreview)
    {
        setObjectName(u"ribbonTypographyMenu"_s);
        setStyle(new TypographyMenuStyle(this));
        setFixedSize(fontPreview ? FontMenuWidth : SizeMenuWidth, 28);
        setMaxVisibleItems(fontPreview ? 12 : 19);
        auto *list = new QListView;
        list->setObjectName(u"typographyChoices"_s);
        list->setMouseTracking(true);
        list->setUniformItemSizes(true);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setView(list);
        setItemDelegate(new TypographyMenuItem(list, fontPreview));

        setStyleSheet(uR"(
            QComboBox#ribbonTypographyMenu {
                background: #ffffff;
                border: 1px solid #bbc9d9;
                border-radius: 4px;
                color: #253248;
                /* The drop-down subcontrol already reserves room for the arrow. */
                padding: 0 0 0 9px;
            }
            QComboBox#ribbonTypographyMenu:hover { border-color: #7c9dc3; }
            QComboBox#ribbonTypographyMenu:focus, QComboBox#ribbonTypographyMenu:on { border-color: #376daa; }
            QComboBox#ribbonTypographyMenu:disabled { background: #f2f4f7; border-color: #d4dce6; color: #778394; }
            QComboBox#ribbonTypographyMenu::drop-down {
                subcontrol-origin: padding;
                subcontrol-position: top right;
                width: 22px;
                border: 0;
            }
            QComboBox#ribbonTypographyMenu::down-arrow {
                image: url(:/ribbon/chevronDown.png);
                width: 12px;
                height: 12px;
            }
            QComboBox#ribbonTypographyMenu QLineEdit {
                background: transparent;
                border: 0;
                padding: 0;
                color: #253248;
                selection-background-color: #d7e7fb;
                selection-color: #193e70;
            }
            QListView#typographyChoices {
                background: #ffffff;
                border: 1px solid #bcc9da;
                border-radius: 4px;
                padding: 3px 0;
                outline: none;
            }
            QListView#typographyChoices QScrollBar:vertical {
                background: #f1f5f9;
                width: 9px;
                margin: 3px 1px;
            }
            QListView#typographyChoices QScrollBar::handle:vertical {
                background: #a9b9cd;
                border-radius: 3px;
                min-height: 22px;
            }
            QListView#typographyChoices QScrollBar::add-line:vertical,
            QListView#typographyChoices QScrollBar::sub-line:vertical { height: 0; }
            QListView#typographyChoices QScrollBar::add-page:vertical,
            QListView#typographyChoices QScrollBar::sub-page:vertical { background: none; }
        )"_s);
    }

    void showPopup() override
    {
        constexpr int inset = 6;
        const auto usable = screen()->availableGeometry().adjusted(inset, inset, -inset, -inset);
        if (!usable.isValid()) {
            QComboBox::showPopup();
            return;
        }
        const QFontMetrics label(view()->font());
        int contentWidth = 0;
        for (int i = 0; i < count(); ++i)
            contentWidth = qMax(contentWidth, label.horizontalAdvance(itemText(i)));
        const int minimum = m_fontPreview ? 330 : 86;
        const int extras = m_fontPreview ? FontPreviewWidth + 34 : 34;
        const int width = qMin(usable.width(), qMax(minimum, contentWidth + extras));

        QComboBox::showPopup();
        auto *popup = view()->window();
        if (!view()->isVisible() || popup == window())
            return;
        const auto labelTop = mapToGlobal(QPoint(0, 0));
        const int below = labelTop.y() + height() + 3;
        const int above = labelTop.y() - 3;
        const int roomBelow = qMax(0, usable.bottom() + 1 - below);
        const int roomAbove = qMax(0, above - usable.top());
        const bool opensBelow = popup->height() <= roomBelow || roomBelow >= roomAbove;
        int height = qMin(popup->height(), opensBelow ? roomBelow : roomAbove);
        const int chrome = popup->height() - view()->viewport()->height();
        const int rowHeight = view()->sizeHintForRow(0);
        if (rowHeight > 0 && height >= chrome + rowHeight)
            height = chrome + ((height - chrome) / rowHeight) * rowHeight;
        const int left = qBound(usable.left(), labelTop.x(), usable.right() - width + 1);
        popup->setGeometry(left, opensBelow ? below : above - height, width, height);
        const auto current = model()->index(currentIndex(), modelColumn(), rootModelIndex());
        if (current.isValid())
            view()->scrollTo(current, QAbstractItemView::PositionAtCenter);
    }

private:
    bool m_fontPreview;
};

void fitFontLabel(QComboBox &menu)
{
    const QString name = menu.currentText();
    menu.setToolTip(name);
    const int labelWidth = menu.fontMetrics().horizontalAdvance(name) + LabelChromeWidth;
    const int controlWidth = qBound(FontMenuWidth, labelWidth, 340);
    if (menu.width() != controlWidth)
        menu.setFixedWidth(controlWidth);
    if (auto *line = menu.lineEdit(); line && !line->hasFocus() && !line->hasSelectedText())
        line->setCursorPosition(0);
}
}

namespace TypographyMenus {

QComboBox *createFontMenu()
{
    auto *menu = new TypographyMenu(true);
    menu->setAccessibleName(u"字体"_s);
    menu->setEditable(true);
    menu->setInsertPolicy(QComboBox::NoInsert);

    struct FontItem
    {
        QString family;
        QString label;
        bool chinese;
    };
    QList<FontItem> items;
    QHash<QString, int> labelCounts;
    for (const auto &family : QFontDatabase::families()) {
        if (QFontDatabase::isPrivateFamily(family) || family.startsWith(u'.'))
            continue;
        const auto label = FontFamilyNames::displayName(family);
        items.append({family, label, FontFamilyNames::containsHan(label)});
        ++labelCounts[label];
    }
    QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
    std::ranges::stable_sort(items, [&](const FontItem &a, const FontItem &b) {
        if (a.chinese != b.chinese)
            return a.chinese;
        return collator.compare(a.label, b.label) < 0;
    });
    for (const auto &item : items) {
        const auto label = item.label != item.family && labelCounts.value(item.label) > 1
            ? u"%1（%2）"_s.arg(item.label, item.family) : item.label;
        menu->addItem(label, item.family);
    }
    QObject::connect(menu, &QComboBox::currentTextChanged, menu, [menu] { fitFontLabel(*menu); });
    fitFontLabel(*menu);
    return menu;
}

QComboBox *createSizeMenu()
{
    auto *menu = new TypographyMenu(false);
    menu->setAccessibleName(u"字号"_s);
    menu->setToolTip(u"字号（磅）"_s);
    return menu;
}

void syncFont(QComboBox &menu, const QString &family)
{
    const int previousDocumentFont = menu.findData(true, DocumentFont);
    if (previousDocumentFont >= 0 && menu.itemData(previousDocumentFont).toString() != family)
        menu.removeItem(previousDocumentFont);

    int index = menu.findData(family, Qt::UserRole, Qt::MatchFixedString);
    if (index < 0 && !family.isEmpty()) {
        menu.addItem(FontFamilyNames::displayName(family), family);
        index = menu.count() - 1;
        menu.setItemData(index, true, DocumentFont);
    }
    menu.setCurrentIndex(index);
    if (menu.currentText() != menu.itemText(index))
        menu.setEditText(menu.itemText(index));
    fitFontLabel(menu);
}

void syncSize(QComboBox &menu, qreal size)
{
    int index = menu.findData(size);
    if (index < 0) {
        menu.addItem(QString::number(size), size);
        index = menu.count() - 1;
    }
    menu.setCurrentIndex(index);
    const int labelWidth = menu.fontMetrics().horizontalAdvance(menu.currentText()) + LabelChromeWidth;
    const int width = qMax(SizeMenuWidth, labelWidth);
    if (menu.width() != width)
        menu.setFixedWidth(width);
}

}
