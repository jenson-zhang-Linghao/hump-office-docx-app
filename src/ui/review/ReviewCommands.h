#pragma once

class QAction;
class QMenu;
class PagedEditor;
class ReviewPane;

struct ReviewCommands
{
    QAction *wordCount;
    QAction *newComment;
    QAction *deleteComment;
    QAction *previousComment;
    QAction *nextComment;
    QAction *showComments;
    QAction *track;
    QAction *previousRevision;
    QAction *nextRevision;
    QAction *accept;
    QAction *reject;
};

ReviewCommands createReviewCommands(QMenu &menu, PagedEditor &editor, ReviewPane &pane, QAction &newComment);
