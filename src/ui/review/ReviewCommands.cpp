#include "ui/review/ReviewCommands.h"
#include "ui/review/ReviewPane.h"
#include "editor/PagedEditor.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QTimer>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

void showWordCount(QWidget &window, PagedEditor &editor)
{
    editor.finishComposition();
    const auto stats = editor.documentStatistics();
    QDialog dialog(&window);
    dialog.setObjectName(u"reviewWordCountDialog"_s);
    dialog.setWindowTitle(u"字数统计"_s);
    dialog.setMinimumWidth(295);
    auto *rows = new QFormLayout(&dialog);
    rows->addRow(new QLabel(u"统计正文、表格和文本框"_s, &dialog));
    const QLocale locale(QLocale::Chinese, QLocale::China);
    const auto add = [&](const QString &name, const QString &label, qsizetype count) {
        auto *value = new QLabel(locale.toString(count), &dialog);
        value->setObjectName(name);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        rows->addRow(label, value);
    };
    add(u"reviewStatsPages"_s, u"页数"_s, editor.pageCount());
    add(u"reviewStatsWords"_s, u"字数"_s, stats.words);
    add(u"reviewStatsCharacters"_s, u"字符数（不含空白）"_s, stats.characters);
    add(u"reviewStatsCharactersWithSpaces"_s, u"字符数（含空白）"_s, stats.charactersWithSpaces);
    add(u"reviewStatsParagraphs"_s, u"段落数"_s, stats.paragraphs);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    buttons->button(QDialogButtonBox::Close)->setText(u"关闭"_s);
    rows->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

}

ReviewCommands createReviewCommands(QMenu &menu, PagedEditor &editor, ReviewPane &pane, QAction &newComment)
{
    const auto action = [&](const QString &name, const QString &label, auto handler) {
        auto *command = menu.addAction(label, &editor, handler);
        command->setObjectName(name);
        return command;
    };
    auto *wordCount = action(u"reviewWordCount"_s, u"字数统计"_s, [&editor] { showWordCount(*editor.window(), editor); });
    menu.addSeparator();
    menu.addAction(&newComment);
    newComment.setObjectName(u"reviewNewComment"_s);
    const auto syncNewComment = [&editor, &pane, &newComment] {
        newComment.setEnabled(pane.hasDraft() || editor.canComment());
    };
    QObject::connect(&editor, &PagedEditor::editorStateChanged, &newComment, syncNewComment);
    QObject::connect(&pane, &ReviewPane::draftChanged, &newComment, syncNewComment);
    syncNewComment();
    auto *remove = action(u"reviewDeleteComment"_s, u"删除批注"_s, [&editor] { editor.deleteCurrentComment(); });
    const auto moveComment = [&editor, &pane](int direction) {
        pane.setOpen(true);
        editor.navigateComment(direction);
    };
    auto *previous = action(u"reviewPreviousComment"_s, u"上一条批注"_s, [moveComment] { moveComment(-1); });
    auto *next = action(u"reviewNextComment"_s, u"下一条批注"_s, [moveComment] { moveComment(1); });
    auto *show = action(u"reviewShowComments"_s, u"显示批注"_s, [&pane](bool checked) { pane.setOpen(checked); });
    show->setCheckable(true);
    QObject::connect(&editor, &PagedEditor::commentAdded, &pane, [&pane] { pane.setOpen(true); });
    QObject::connect(&pane, &ReviewPane::openChanged, show, &QAction::setChecked);
    menu.addSeparator();
    auto *track = action(u"reviewTrackRevisions"_s, u"修订"_s, [&editor](bool enabled) {
        editor.setTrackingRevisions(enabled);
        editor.setFocus();
    });
    track->setCheckable(true);
    auto *previousRevision = action(u"reviewPreviousRevision"_s, u"上一条修订"_s, [&editor] { editor.navigateRevision(-1); });
    auto *nextRevision = action(u"reviewNextRevision"_s, u"下一条修订"_s, [&editor] { editor.navigateRevision(1); });
    auto *accept = action(u"reviewAcceptRevision"_s, u"接受修订"_s, [&editor] { editor.resolveRevision(true); });
    auto *reject = action(u"reviewRejectRevision"_s, u"拒绝修订"_s, [&editor] { editor.resolveRevision(false); });
    const auto sync = [&editor, &pane, remove, previous, next, show, track, previousRevision, nextRevision, accept, reject] {
        const auto notes = editor.reviewComments();
        const bool anchored = std::ranges::any_of(notes, [](const auto &entry) { return entry.start >= 0; });
        previous->setEnabled(anchored);
        next->setEnabled(anchored);
        show->setEnabled(pane.isOpen() || pane.hasDraft() || !notes.isEmpty());
        remove->setEnabled(editor.currentComment() >= 0);
        track->setChecked(editor.trackingRevisions());
        const bool hasRevisions = editor.hasTextRevisions();
        const bool canResolve = hasRevisions && editor.canResolveRevision();
        previousRevision->setEnabled(hasRevisions);
        nextRevision->setEnabled(hasRevisions);
        accept->setEnabled(canResolve);
        reject->setEnabled(canResolve);
    };
    auto *refresh = new QTimer(&menu);
    refresh->setSingleShot(true);
    QObject::connect(refresh, &QTimer::timeout, &menu, sync);
    QObject::connect(&editor.document(), &QTextDocument::contentsChanged, refresh, [refresh] { refresh->start(100); });
    QObject::connect(&editor, &PagedEditor::editorStateChanged, refresh, [refresh] {
        if (!refresh->isActive())
            refresh->start(0);
    });
    QObject::connect(&editor, &PagedEditor::documentLoaded, &menu, sync);
    QObject::connect(&pane, &ReviewPane::draftChanged, &menu, sync);
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, sync);
    for (auto *command : {track, show, remove, previous, next, previousRevision, nextRevision, accept, reject})
        QObject::connect(command, &QAction::triggered, &menu, sync);
    sync();
    return {wordCount, &newComment, remove, previous, next, show, track, previousRevision, nextRevision, accept, reject};
}
