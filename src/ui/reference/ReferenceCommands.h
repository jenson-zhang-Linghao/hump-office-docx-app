#pragma once

#include <functional>

class QAction;
class QComboBox;
class QMenu;
class PagedEditor;

struct ReferenceCommands
{
    QAction *contents;
    QComboBox *outline;
    QAction *updateContents;
    QAction *footnote;
    QAction *endnote;
    QAction *nextFootnote;
    QAction *notes;
    QAction *citation;
    QComboBox *citationStyle;
    QAction *bibliography;
    QAction *caption;
    QAction *figures;
    QAction *crossReference;
    std::function<void()> refresh;
};

ReferenceCommands createReferenceCommands(QMenu &menu, PagedEditor &editor);
