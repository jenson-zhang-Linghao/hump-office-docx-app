#pragma once

#include "ui/ribbon/HomeCommands.h"
#include "ui/ribbon/TableRibbon.h"

#include <QColor>
#include <QWidget>

class QAction;
class QComboBox;
class QLabel;
class QMenu;
class QTabBar;
class QToolButton;

class Ribbon final : public QWidget
{
public:
    struct Actions
    {
        QAction *undo;
        QAction *redo;
        QAction *newFile;
        QAction *open;
        QAction *save;
        HomeCommands home;
        TableRibbonCommands table;
        QAction *paste;
        QAction *cut;
        QAction *copy;
        QAction *growFont;
        QAction *shrinkFont;
        QAction *bold;
        QAction *italic;
        QAction *underline;
        QAction *strike;
        QAction *subscript;
        QAction *superscript;
        QAction *fontColor;
        QAction *indentLess;
        QAction *indentMore;
        QMenu *firstLine;
        QList<QAction *> alignments;
        QMenu *spacing;
        QAction *find;
        QAction *replace;
        QAction *selectionPane;
        QAction *pageBreak;
        QMenu *insertTable;
        QAction *insertPicture;
        QMenu *insertShape;
        QAction *insertTextBox;
        QAction *zoom;
        QAction *actualSize;
        QAction *fitPage;
        QAction *fitWidth;
        QAction *pictureSize;
        QMenu *pictureRotation;
        QMenu *shapeFill;
        QMenu *shapeOutline;
    };

    Ribbon(const Actions &actions, QComboBox *fonts, QComboBox *size, QWidget *parent);
    void setDocumentName(const QString &name);
    void setFontColor(QColor color);
    void showTableTools(bool visible, bool reveal = false);
    void showPictureTools(bool visible, bool shape, bool line);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QLabel *m_caption;
    QTabBar *m_tabs = nullptr;
    int m_pictureTab = -1;
    int m_tableTab = -1;
    QToolButton *m_pictureSize = nullptr;
    QWidget *m_shapeTools = nullptr;
    QToolButton *m_shapeFill = nullptr;
    QAction *m_fontColorAction;
    QColor m_fontColor;
};
