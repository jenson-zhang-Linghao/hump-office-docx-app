#include "ui/ribbon/TableGrid.h"

#include <QEvent>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

TableGrid::TableGrid(QWidget *parent) : QWidget(parent), m_label(new QLabel)
{
    setObjectName(u"tableGrid"_s);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(5);
    layout->addWidget(m_label);
    auto *grid = new QGridLayout;
    grid->setSpacing(3);
    layout->addLayout(grid);
    for (int row = 0; row < Side; ++row) {
        for (int column = 0; column < Side; ++column) {
            auto *button = new QPushButton;
            button->setFixedSize(18, 18);
            button->setCheckable(true);
            button->setMouseTracking(true);
            button->setAccessibleName(u"%1 行 %2 列"_s.arg(row + 1).arg(column + 1));
            button->installEventFilter(this);
            connect(button, &QPushButton::clicked, this, [this, row, column] { emit sizeChosen(row + 1, column + 1); });
            grid->addWidget(button, row, column);
            m_cells.append(button);
        }
    }
    setStyleSheet(uR"(
        #tableGrid QPushButton { background: white; border: 1px solid #c6c6c6; border-radius: 2px; }
        #tableGrid QPushButton:checked { background: #cfe4f7; border-color: #819ebc; }
        #tableGrid QPushButton:focus { border-color: #2b579a; }
        #tableGrid QPushButton:disabled { background: #e6ebf2; }
    )"_s);
    reset();
}

void TableGrid::reset()
{
    highlight(0, 0);
}

void TableGrid::setColumnLimit(int columns)
{
    for (int index = 0; index < m_cells.size(); ++index)
        m_cells.at(index)->setEnabled(index % Side < columns);
    reset();
}

bool TableGrid::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::Enter || event->type() == QEvent::MouseMove || event->type() == QEvent::FocusIn) {
        const int index = int(m_cells.indexOf(qobject_cast<QPushButton *>(object)));
        if (index >= 0 && m_cells.at(index)->isEnabled())
            highlight(index / Side + 1, index % Side + 1);
    }
    return QWidget::eventFilter(object, event);
}

void TableGrid::highlight(int rows, int columns)
{
    m_label->setText(rows ? u"%1 行 × %2 列"_s.arg(rows).arg(columns) : u"插入表格"_s);
    for (int index = 0; index < m_cells.size(); ++index)
        m_cells.at(index)->setChecked(index / Side < rows && index % Side < columns);
}
