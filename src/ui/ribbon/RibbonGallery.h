#pragma once

#include <QIcon>
#include <QWidget>
#include <functional>

class QMenu;
class QScrollArea;
class QVBoxLayout;

class RibbonGallery final : public QWidget
{
public:
    struct Tile
    {
        QString name;
        QString text;
        QIcon icon;
        bool selected = false;
        bool enabled = true;
        std::function<void()> choose;
    };

    explicit RibbonGallery(QWidget *parent = nullptr);
    static RibbonGallery *insertInto(QMenu &menu, int maxHeight = 410);

    void clear();
    void addSection(const QString &title, const QList<Tile> &tiles, int columns, QSize cell,
                    QSize iconSize = {}, int gap = 6);
    void fitContents();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    QVBoxLayout *m_sections;
    QMenu *m_menu = nullptr;
    QScrollArea *m_scroll = nullptr;
    int m_maxHeight = 0;
};
