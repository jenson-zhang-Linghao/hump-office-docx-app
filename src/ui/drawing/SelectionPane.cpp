#include "ui/drawing/SelectionPane.h"
#include "editor/PagedEditor.h"

#include <QHBoxLayout>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

SelectionPane::SelectionPane(PagedEditor &editor, QWidget *parent)
    : QDockWidget(u"选择窗格"_s, parent), m_editor(editor)
{
    setObjectName(u"drawingSelectionPane"_s);
    setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    setMinimumWidth(220);
    auto *body = new QWidget;
    auto *layout = new QVBoxLayout(body);
    m_items = new QListWidget;
    m_items->setAccessibleName(u"绘图对象"_s);
    layout->addWidget(m_items);
    auto *buttons = new QHBoxLayout;
    m_raise = new QPushButton(u"上移一层"_s);
    m_lower = new QPushButton(u"下移一层"_s);
    buttons->addWidget(m_raise);
    buttons->addWidget(m_lower);
    layout->addLayout(buttons);
    setWidget(body);
    connect(m_items, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        m_editor.selectDrawingFromPane(item->data(Qt::UserRole).toInt());
    });
    connect(m_items, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        m_editor.selectDrawingFromPane(item->data(Qt::UserRole).toInt());
    });
    connect(m_items, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        m_editor.setDrawingHidden(item->data(Qt::UserRole).toInt(), item->checkState() == Qt::Unchecked);
    });
    const auto move = [this](int direction) {
        if (const auto *item = m_items->currentItem())
            m_editor.moveDrawingLayer(item->data(Qt::UserRole).toInt(), direction);
    };
    connect(m_raise, &QPushButton::clicked, this, [move] { move(-1); });
    connect(m_lower, &QPushButton::clicked, this, [move] { move(1); });
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible)
            refresh();
    });
    connect(&editor, &PagedEditor::editorStateChanged, this, &SelectionPane::refresh, Qt::QueuedConnection);
}

void SelectionPane::refresh()
{
    if (!isVisible())
        return;
    const QSignalBlocker update(m_items);
    const auto entries = m_editor.drawingEntries();
    m_items->clear();
    int active = -1;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const auto &entry = entries.at(i);
        const auto &drawing = *entry.drawing;
        const QString title = drawing.name.isEmpty()
            ? u"%1 %2"_s.arg(drawing.shape ? u"形状"_s : u"图片"_s).arg(i + 1) : drawing.name;
        auto *item = new QListWidgetItem(title, m_items);
        item->setData(Qt::UserRole, entry.position);
        item->setToolTip(title);
        if (!entry.editable)
            item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
        else
            item->setCheckState(drawing.hidden ? Qt::Unchecked : Qt::Checked);
        if (entry.selected && active < 0)
            active = int(i);
    }
    m_items->setCurrentRow(active);
    const auto canOrder = [&](int index) {
        return active >= 0 && index >= 0 && index < entries.size() && entries.at(index).editable
            && entries.at(index).drawing->anchor && entries.at(active).drawing->anchor
            && entries.at(index).drawing->anchor->behind == entries.at(active).drawing->anchor->behind;
    };
    m_raise->setEnabled(canOrder(active) && canOrder(active - 1));
    m_lower->setEnabled(canOrder(active) && canOrder(active + 1));
}
