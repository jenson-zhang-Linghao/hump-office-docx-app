#pragma once

#include "ui/ribbon/HomeCommands.h"
#include "ui/review/ReviewCommands.h"
#include "ui/reference/ReferenceCommands.h"
#include "ui/ribbon/TableRibbon.h"
#include "ui/drawing/PictureMenus.h"
#include "ui/drawing/ShapeMenus.h"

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
        QAction *print;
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
        QMenu *cover;
        QAction *blankPage;
        QAction *pageBreak;
        QMenu *insertTable;
        QMenu *link;
        QMenu *comments;
        ReferenceCommands references;
        ReviewCommands review;
        QAction *header;
        QAction *footer;
        QMenu *pageNumber;
        QAction *insertPicture;
        QMenu *insertShape;
        QMenu *insertTextBox;
        QAction *headings;
        QAction *focusView;
        QAction *ruler;
        QAction *pageGrid;
        QAction *navigation;
        QAction *pageGuides;
        QAction *zoom;
        QAction *actualSize;
        QAction *fitPage;
        QAction *fitWidth;
        QAction *pictureSize;
        PictureMenus::Commands picture;
        PagedEditor *editor;
        ShapeMenus::Commands shape;
    };

    Ribbon(const Actions &actions, QComboBox *fonts, QComboBox *size, QWidget *parent);
    void setDocumentName(const QString &name);
    void setFontColor(QColor color);
    void showTableTools(bool visible, bool reveal = false);
    void showPictureTools(bool visible, bool shape, bool line, bool textBox);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QLabel *m_caption;
    QTabBar *m_tabs = nullptr;
    int m_pictureTab = -1;
    int m_tableTab = -1;
    QToolButton *m_pictureSize = nullptr;
    QList<QWidget *> m_rasterTools;
    QWidget *m_shapeTools = nullptr;
    QWidget *m_shapeTextTools = nullptr;
    QToolButton *m_shapeFill = nullptr;
    QToolButton *m_shapePreset = nullptr;
    QAction *m_fontColorAction;
    QColor m_fontColor;
};
