#include "ui/ribbon/RibbonGallery.h"

#include <QApplication>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

using namespace Qt::StringLiterals;

RibbonGallery::RibbonGallery(QWidget *parent)
    : QWidget(parent), m_sections(new QVBoxLayout(this))
{
    setObjectName(u"ribbonGallery"_s);
    m_sections->setContentsMargins(10, 7, 10, 7);
    m_sections->setSpacing(7);
    m_sections->setAlignment(Qt::AlignTop);
    setStyleSheet(uR"(
        #ribbonGallery { background: #ffffff; }
        #ribbonGallery QLabel[gallerySection="true"] { color: #626b76; font-size: 11px; }
        #ribbonGallery QToolButton[galleryTile="true"] {
            border: 1px solid #d4dbe3; border-radius: 3px;
            background: #ffffff; color: #243247; padding: 0;
        }
        #ribbonGallery QToolButton[galleryTile="true"]:hover {
            border-color: #9abce0; background: #eff6fc;
        }
        #ribbonGallery QToolButton[galleryTile="true"]:checked {
            border: 2px solid #2b579a; background: #e7f1fb;
        }
        #ribbonGallery QToolButton[galleryTile="true"]:focus { border: 2px solid #2b579a; }
        #ribbonGallery QToolButton[galleryTile="true"]:disabled { color: #a0a7b0; background: #f5f6f7; }
    )"_s);
}

RibbonGallery *RibbonGallery::insertInto(QMenu &menu, int maxHeight)
{
    auto *gallery = new RibbonGallery;
    gallery->m_menu = &menu;
    gallery->m_maxHeight = maxHeight;
    auto *scroll = gallery->m_scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setWidget(gallery);
    auto *action = new QWidgetAction(&menu);
    action->setDefaultWidget(scroll);
    menu.addAction(action);
    menu.installEventFilter(gallery);
    return gallery;
}

void RibbonGallery::clear()
{
    while (auto *row = m_sections->takeAt(0)) {
        delete row->widget();
        delete row;
    }
}

void RibbonGallery::addSection(const QString &title, const QList<Tile> &tiles, int columns, QSize cell, QSize iconSize, int gap)
{
    if (tiles.isEmpty())
        return;
    auto *section = new QWidget(this);
    auto *layout = new QVBoxLayout(section);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    if (!title.isEmpty()) {
        auto *label = new QLabel(title, section);
        label->setProperty("gallerySection", true);
        layout->addWidget(label);
        section->setAccessibleName(title);
    }
    auto *gridHost = new QWidget(section);
    auto *grid = new QGridLayout(gridHost);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(gap);
    grid->setAlignment(Qt::AlignLeft);
    gridHost->setMinimumWidth(columns * cell.width() + (columns - 1) * gap);
    for (qsizetype i = 0; i < tiles.size(); ++i) {
        const auto &tile = tiles.at(i);
        auto *button = new QToolButton(gridHost);
        button->setProperty("galleryTile", true);
        button->setAccessibleName(tile.name);
        button->setToolTip(tile.name);
        button->setText(tile.text);
        button->setIcon(tile.icon);
        if (iconSize.isValid())
            button->setIconSize(iconSize);
        button->setToolButtonStyle(tile.icon.isNull() ? Qt::ToolButtonTextOnly
            : tile.text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextUnderIcon);
        if (tile.icon.isNull() && tile.text.size() <= 2 && cell.width() > 30) {
            auto font = button->font();
            font.setPixelSize(17);
            button->setFont(font);
        }
        button->setFixedSize(cell);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setCheckable(tile.selected);
        button->setChecked(tile.selected);
        button->setEnabled(tile.enabled);
        button->installEventFilter(this);
        connect(button, &QToolButton::clicked, this, [this, choose = tile.choose] {
            if (!choose)
                return;
            if (m_menu)
                m_menu->close();
            choose();
        });
        grid->addWidget(button, int(i) / columns, int(i) % columns);
    }
    layout->addWidget(gridHost);
    m_sections->addWidget(section);
}

void RibbonGallery::fitContents()
{
    if (!m_scroll)
        return;
    m_sections->activate();
    const auto natural = sizeHint();
    const auto *screen = m_menu->parentWidget() ? m_menu->parentWidget()->screen() : m_menu->screen();
    const int limit = screen ? qMin(m_maxHeight, screen->availableGeometry().height() * 2 / 3) : m_maxHeight;
    const int scrollbar = natural.height() > limit ? m_scroll->verticalScrollBar()->sizeHint().width() : 0;
    m_scroll->setFixedSize(natural.width() + scrollbar, qMin(natural.height(), limit));
    m_scroll->verticalScrollBar()->setValue(0);
}

bool RibbonGallery::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() != QEvent::KeyPress)
        return QWidget::eventFilter(object, event);
    const auto *key = static_cast<QKeyEvent *>(event);
    if (object == m_menu && key->key() == Qt::Key_Tab && !isAncestorOf(QApplication::focusWidget())) {
        for (auto *tile : findChildren<QToolButton *>()) {
            if (tile->isEnabled()) {
                tile->setFocus(Qt::TabFocusReason);
                m_scroll->ensureWidgetVisible(tile);
                return true;
            }
        }
    }
    auto *button = qobject_cast<QToolButton *>(object);
    if (!button)
        return QWidget::eventFilter(object, event);
    if (key->key() == Qt::Key_Escape && m_menu) {
        m_menu->close();
        return true;
    }
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
        button->click();
        return true;
    }
    int dr = 0, dc = 0;
    switch (key->key()) {
    case Qt::Key_Left: dc = -1; break;
    case Qt::Key_Right: dc = 1; break;
    case Qt::Key_Up: dr = -1; break;
    case Qt::Key_Down: dr = 1; break;
    default: return QWidget::eventFilter(object, event);
    }
    auto *grid = qobject_cast<QGridLayout *>(button->parentWidget()->layout());
    int row = 0, column = 0, rowSpan = 0, columnSpan = 0;
    grid->getItemPosition(grid->indexOf(button), &row, &column, &rowSpan, &columnSpan);
    while (true) {
        row += dr;
        column += dc;
        if (row < 0 || row >= grid->rowCount() || column < 0 || column >= grid->columnCount())
            break;
        auto *item = grid->itemAtPosition(row, column);
        if (item && item->widget() && item->widget()->isEnabled()) {
            item->widget()->setFocus(Qt::TabFocusReason);
            if (m_scroll)
                m_scroll->ensureWidgetVisible(item->widget());
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}
