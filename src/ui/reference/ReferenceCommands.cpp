#include "ui/reference/ReferenceCommands.h"
#include "editor/PagedEditor.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

QDialogButtonBox *formButtons(QDialog &dialog, QFormLayout &form)
{
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(u"插入"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form.addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return buttons;
}

void addNote(PagedEditor &editor, NoteKind kind)
{
    editor.finishComposition();
    if (!editor.canInsertReference())
        return;
    bool accepted = false;
    const auto title = kind == NoteKind::Footnote ? u"插入脚注"_s : u"插入尾注"_s;
    const auto text = QInputDialog::getMultiLineText(&editor, title, u"备注内容"_s, {}, &accepted);
    if (accepted && !text.trimmed().isEmpty())
        editor.insertNote(kind, text);
    editor.setFocus();
}

void showNotes(PagedEditor &editor)
{
    const auto notes = editor.referenceNotes();
    if (notes.isEmpty())
        return;
    QDialog dialog(&editor);
    dialog.setObjectName(u"referenceNotesDialog"_s);
    dialog.setWindowTitle(u"脚注与尾注"_s);
    dialog.resize(480, 295);
    auto *form = new QFormLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->setObjectName(u"referenceNotesList"_s);
    list->setWordWrap(true);
    for (const auto &note : notes) {
        const auto type = note.kind == NoteKind::Footnote ? u"脚注"_s : u"尾注"_s;
        list->addItem(u"%1 %2   %3"_s.arg(type, note.label, note.text));
    }
    form->addRow(list);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto *reveal = buttons->addButton(u"跳转"_s, QDialogButtonBox::AcceptRole);
    buttons->button(QDialogButtonBox::Close)->setText(u"关闭"_s);
    form->addRow(buttons);
    QObject::connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
    QObject::connect(reveal, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    list->setCurrentRow(0);
    if (dialog.exec() == QDialog::Accepted && list->currentRow() >= 0)
        editor.revealNote(notes.at(list->currentRow()));
    editor.setFocus();
}

void addCaption(PagedEditor &editor)
{
    editor.finishComposition();
    QDialog dialog(&editor);
    dialog.setObjectName(u"referenceCaptionDialog"_s);
    dialog.setWindowTitle(u"插入题注"_s);
    auto *form = new QFormLayout(&dialog);
    auto *label = new QComboBox(&dialog);
    label->setObjectName(u"referenceCaptionKind"_s);
    label->addItem(u"图"_s, int(CaptionKind::Figure));
    label->addItem(u"表"_s, int(CaptionKind::Table));
    label->setCurrentIndex(label->findData(int(editor.captionContext())));
    auto *text = new QLineEdit(&dialog);
    text->setObjectName(u"referenceCaptionText"_s);
    text->setMinimumWidth(245);
    form->addRow(u"标签"_s, label);
    form->addRow(u"题注文字"_s, text);
    auto *insert = formButtons(dialog, *form)->button(QDialogButtonBox::Ok);
    insert->setEnabled(false);
    QObject::connect(text, &QLineEdit::textChanged, insert, [insert](const QString &value) {
        insert->setEnabled(!value.trimmed().isEmpty());
    });
    text->setFocus();
    if (dialog.exec() == QDialog::Accepted)
        editor.insertCaption(CaptionKind(label->currentData().toInt()), text->text());
    editor.setFocus();
}

void addCitation(PagedEditor &editor)
{
    editor.finishComposition();
    if (!editor.canInsertReference())
        return;
    QDialog dialog(&editor);
    dialog.setObjectName(u"referenceCitationDialog"_s);
    dialog.setWindowTitle(u"插入引文"_s);
    auto *form = new QFormLayout(&dialog);
    const auto sources = editor.citationSources();
    auto *selection = new QComboBox(&dialog);
    selection->setObjectName(u"referenceCitationSource"_s);
    for (const auto &source : sources) {
        QStringList label{source.author, source.title, source.year};
        label.removeAll(QString());
        selection->addItem(label.join(u" · "_s), source.tag);
    }
    selection->addItem(u"新建来源"_s, QString());
    selection->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    selection->setMinimumContentsLength(25);
    form->addRow(u"来源"_s, selection);

    auto *details = new QWidget(&dialog);
    auto *fields = new QFormLayout(details);
    fields->setContentsMargins(0, 0, 0, 0);
    auto *type = new QComboBox(details);
    type->setObjectName(u"referenceCitationType"_s);
    type->addItem(u"图书"_s, u"Book"_s);
    type->addItem(u"期刊文章"_s, u"JournalArticle"_s);
    type->addItem(u"网页"_s, u"InternetSite"_s);
    fields->addRow(u"来源类型"_s, type);
    const auto field = [&](const QString &label, const QString &name) {
        auto *edit = new QLineEdit(details);
        edit->setObjectName(name);
        fields->addRow(label, edit);
        return edit;
    };
    auto *title = field(u"题名"_s, u"referenceCitationTitle"_s);
    auto *author = field(u"作者"_s, u"referenceCitationAuthor"_s);
    author->setPlaceholderText(u"多位作者以分号隔开"_s);
    auto *year = field(u"年份"_s, u"referenceCitationYear"_s);
    auto *container = field(u"出版单位、期刊或网站"_s, u"referenceCitationContainer"_s);
    auto *url = field(u"网址或 DOI"_s, u"referenceCitationUrl"_s);
    form->addRow(details);
    auto *insert = formButtons(dialog, *form)->button(QDialogButtonBox::Ok);
    const auto update = [selection, details, title, insert] {
        const bool creating = selection->currentData().toString().isEmpty();
        details->setVisible(creating);
        insert->setEnabled(!creating || !title->text().trimmed().isEmpty());
    };
    QObject::connect(selection, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(title, &QLineEdit::textChanged, &dialog, update);
    update();
    (sources.isEmpty() ? static_cast<QWidget *>(title) : selection)->setFocus();
    if (dialog.exec() == QDialog::Accepted) {
        editor.insertCitation({selection->currentData().toString(), type->currentData().toString(), author->text().trimmed(),
                               title->text().trimmed(), year->text().trimmed(), container->text().trimmed(), url->text().trimmed()});
    }
    editor.setFocus();
}

void addCrossReference(PagedEditor &editor)
{
    editor.finishComposition();
    const auto targets = editor.referenceTargets();
    if (targets.isEmpty())
        return;
    QDialog dialog(&editor);
    dialog.setObjectName(u"crossReferenceDialog"_s);
    dialog.setWindowTitle(u"交叉引用"_s);
    auto *form = new QFormLayout(&dialog);
    auto *target = new QComboBox(&dialog);
    target->setObjectName(u"referenceCrossTarget"_s);
    target->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    target->setMinimumContentsLength(24);
    const auto block = editor.Editor::cursor().block();
    for (qsizetype i = 0; i < targets.size(); ++i)
        if (targets.at(i).block != block)
            target->addItem(targets.at(i).text, int(i));
    auto *type = new QComboBox(&dialog);
    type->setObjectName(u"referenceCrossKind"_s);
    type->addItem(u"标题、书签或题注文字"_s, false);
    type->addItem(u"页码"_s, true);
    form->addRow(u"引用目标"_s, target);
    form->addRow(u"引用内容"_s, type);
    auto *insert = formButtons(dialog, *form)->button(QDialogButtonBox::Ok);
    insert->setEnabled(target->count() > 0);
    if (dialog.exec() == QDialog::Accepted && target->currentIndex() >= 0)
        editor.insertCrossReference(targets.at(target->currentData().toInt()).block, type->currentData().toBool());
    editor.setFocus();
}

}

ReferenceCommands createReferenceCommands(QMenu &menu, PagedEditor &editor)
{
    const auto action = [&](const QString &name, const QString &label, auto callback) {
        auto *item = menu.addAction(label, &editor, callback);
        item->setObjectName(name);
        return item;
    };
    auto *contents = action(u"referenceContents"_s, u"目录"_s, [&editor] { editor.insertContents(); editor.setFocus(); });
    auto *update = action(u"referenceUpdateContents"_s, u"更新目录"_s, [&editor] { editor.insertContents(); editor.setFocus(); });
    auto *outline = new QComboBox(&menu);
    outline->setObjectName(u"referenceOutlineLevel"_s);
    outline->setAccessibleName(u"目录级别"_s);
    outline->addItem(u"正文级"_s, 0);
    for (int i = 1; i <= 9; ++i)
        outline->addItem(u"级别 %1"_s.arg(i), i);
    QObject::connect(outline, &QComboBox::activated, &editor, [&editor, outline](int index) {
        editor.setOutlineLevel(outline->itemData(index).toInt());
        editor.setFocus();
    });
    menu.addSeparator();
    auto *footnote = action(u"referenceFootnote"_s, u"插入脚注"_s, [&editor] { addNote(editor, NoteKind::Footnote); });
    auto *endnote = action(u"referenceEndnote"_s, u"插入尾注"_s, [&editor] { addNote(editor, NoteKind::Endnote); });
    auto *next = action(u"referenceNextFootnote"_s, u"下一条脚注"_s, [&editor] { editor.nextFootnote(); editor.setFocus(); });
    auto *notes = action(u"referenceShowNotes"_s, u"显示备注"_s, [&editor] { showNotes(editor); });
    menu.addSeparator();
    auto *citation = action(u"referenceCitation"_s, u"插入引文"_s, [&editor] { addCitation(editor); });
    auto *bibliography = action(u"referenceBibliography"_s, u"插入书目"_s, [&editor] { editor.insertBibliography(); editor.setFocus(); });
    auto *style = new QComboBox(&menu);
    style->setObjectName(u"referenceCitationStyle"_s);
    style->setAccessibleName(u"引文样式"_s);
    style->addItem(u"APA"_s, int(CitationStyle::APA));
    style->addItem(u"MLA"_s, int(CitationStyle::MLA));
    QObject::connect(style, &QComboBox::activated, &editor, [&editor, style](int index) {
        editor.setCitationStyle(CitationStyle(style->itemData(index).toInt()));
        editor.setFocus();
    });
    menu.addSeparator();
    auto *caption = action(u"referenceCaption"_s, u"插入题注"_s, [&editor] { addCaption(editor); });
    auto *figures = action(u"referenceFigures"_s, u"插入图表目录"_s, [&editor] { editor.insertFigureList(); editor.setFocus(); });
    auto *cross = action(u"referenceCrossReference"_s, u"交叉引用"_s, [&editor] { addCrossReference(editor); });

    const auto sync = [&editor, outline, update, footnote, endnote, next, notes, citation, style, bibliography, figures, cross] {
        const QSignalBlocker blockOutline(outline);
        outline->setEnabled(editor.canSetOutline());
        outline->setCurrentIndex(outline->findData(editor.outlineLevel()));
        const QSignalBlocker blockStyle(style);
        style->setCurrentIndex(style->findData(int(editor.citationStyle())));
        update->setEnabled(editor.hasReferenceGroup(Reference::Group::Contents));
        const auto references = editor.referenceNotes();
        notes->setEnabled(!references.isEmpty());
        next->setEnabled(std::ranges::any_of(references, [](const auto &note) { return note.kind == NoteKind::Footnote; }));
        const auto insert = editor.canInsertReference();
        footnote->setEnabled(insert);
        endnote->setEnabled(insert);
        citation->setEnabled(insert);
        bibliography->setEnabled(editor.hasCitedSources());
        bibliography->setText(editor.hasReferenceGroup(Reference::Group::Bibliography) ? u"更新书目"_s : u"插入书目"_s);
        figures->setEnabled(editor.hasCaptions());
        cross->setEnabled(insert && !editor.referenceTargets().isEmpty());
    };
    auto *refresh = new QTimer(&menu);
    refresh->setSingleShot(true);
    QObject::connect(refresh, &QTimer::timeout, &menu, sync);
    QObject::connect(&editor.document(), &QTextDocument::contentsChanged, refresh, [refresh, outline] {
        if (outline->isVisible())
            refresh->start(100);
    });
    QObject::connect(&editor, &PagedEditor::editorStateChanged, refresh, [refresh, outline] {
        if (outline->isVisible() && !refresh->isActive())
            refresh->start(0);
    });
    QObject::connect(&editor, &PagedEditor::documentLoaded, &menu, [outline, sync] {
        if (outline->isVisible())
            sync();
    });
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, sync);
    sync();
    return {contents, outline, update, footnote, endnote, next, notes, citation, style, bibliography, caption, figures, cross, sync};
}
