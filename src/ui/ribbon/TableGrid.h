#pragma once

#include <QWidget>

class QLabel;
class QPushButton;

class TableGrid final : public QWidget
{
    Q_OBJECT

public:
    explicit TableGrid(QWidget *parent = nullptr);
    void reset();
    void setColumnLimit(int columns);

signals:
    void sizeChosen(int rows, int columns);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    static constexpr int Side = 8;
    QLabel *m_label;
    QList<QPushButton *> m_cells;

    void highlight(int rows, int columns);
};
