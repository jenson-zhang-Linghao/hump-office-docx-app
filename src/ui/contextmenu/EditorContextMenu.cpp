#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "model/style/GalleryStyles.h"
#include "ui/contextmenu/ContextMenuAppearance.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMimeData>
#include <functional>

using namespace Qt::StringLiterals;

namespace {
using ContextMenuAppearance::icon;
using ContextMenuAppearance::Symbol;

QAction *command(QMenu &menu, const QIcon &artwork, QStringView title, bool enabled, auto run,
                 const QKeySequence &shortcut = {}, std::optional<bool> checked = {})
{
    auto *action = menu.addAction(artwork, title.toString(), &menu, run);
    action->setEnabled(enabled);
    if (!shortcut.isEmpty()) {
        action->setShortcut(shortcut);
        action->setShortcutVisibleInContextMenu(true);
    }
    if (checked) {
        action->setCheckable(true);
        action->setChecked(*checked);
    }
    return action;
}

QMenu &submenu(QMenu &menu, const QIcon &artwork, QStringView title, bool enabled = true)
{
    auto *child = menu.addMenu(artwork, title.toString());
    child->setEnabled(enabled);
    return *child;
}
}

void PagedEditor::contextMenuEvent(QContextMenuEvent *event)
{
    if (event->reason() == QContextMenuEvent::Mouse && !isOnPaper(event->pos())) {
        event->accept();
        return;
    }
    finishComposition();
    if (event->reason() == QContextMenuEvent::Mouse)
        selectForContextMenu(event->pos());

    QMenu menu(this);
    ContextMenuAppearance::style(menu);
    const bool picture = selectedPicture() != nullptr;
    const auto target = tableEditTarget();
    const bool previewTable = m_cursor.blockFormat().hasProperty(DocumentBlock::TableIndex);
    const bool textBox = isEditingTextBox();
    const bool selection = textBox ? textBoxHasSelection() : hasSelection();
    const bool removable = textBox ? selection : canCut();
    const auto *clipboard = QApplication::clipboard()->mimeData();
    command(menu, icon(u"cut"), u"剪切", removable, [this] { cut(); }, QKeySequence::Cut);
    command(menu, icon(u"copy"), u"复制", selection, [this] { copy(); }, QKeySequence::Copy);
    command(menu, icon(u"paste"), u"粘贴", canPaste() && clipboard && (clipboard->hasText() || (!textBox && clipboard->hasImage())),
            [this] { paste(); }, QKeySequence::Paste);
    if (picture || (!target.first && !previewTable)) {
        command(menu, icon(Symbol::Delete), u"删除", removable, [this] {
            if (m_shapeTextEdit) {
                m_shapeTextEdit->cursor().removeSelectedText();
                commitShapeText();
            } else {
                deleteText(QTextCursor::NextCharacter);
            }
        }, QKeySequence(Qt::Key_Delete));
    }
    if (!textBox)
        menu.addSeparator();
    if (picture && !textBox) {
        addPictureActions(menu);
    } else if (!textBox && target.first) {
        addTableContextActions(menu, *target.first, target.second);
    } else if (textBox || !previewTable) {
        if (textBox)
            menu.addSeparator();
        addTextContextActions(menu);
    }
    if (!menu.actions().constLast()->isSeparator())
        menu.addSeparator();
    command(menu, icon(u"selectionPane"), u"全选", true, [this] { selectAll(); }, QKeySequence::SelectAll);

    QPoint at = event->globalPos();
    if (event->reason() == QContextMenuEvent::Keyboard) {
        const auto rect = textBox ? shapeTextInputQuery(Qt::ImCursorRectangle).toRectF().translated(-viewport()->pos())
                                  : toViewport(m_layout.locateCursor(m_cursor.position()));
        const auto caret = rect.bottomLeft().toPoint();
        at = viewport()->mapToGlobal(viewport()->rect().contains(caret) ? caret : viewport()->rect().center());
    }
    event->accept();
    menu.exec(at);
}

void PagedEditor::addTextContextActions(QMenu &menu)
{
    const bool writable = canFormat();
    const auto current = characterFormat();
    const auto paragraph = paragraphFormat();
    auto &font = submenu(menu, icon(Symbol::Font), u"字体", writable);
    const auto toggle = [&](QStringView name, QStringView artwork, bool currentValue,
                            const auto &format, const QKeySequence &shortcut = {}) {
        command(font, icon(artwork), name, writable, [this, format, currentValue] {
            QTextCharFormat change;
            std::invoke(format, change, !currentValue);
            formatText(change);
        }, shortcut, currentValue);
    };
    toggle(u"加粗", u"bold", current.fontWeight() >= QFont::Bold,
           [](auto &format, bool on) { format.setFontWeight(on ? QFont::Bold : QFont::Normal); }, QKeySequence::Bold);
    toggle(u"倾斜", u"italic", current.fontItalic(), &QTextCharFormat::setFontItalic, QKeySequence::Italic);
    toggle(u"下划线", u"underline", current.fontUnderline(), &QTextCharFormat::setFontUnderline, QKeySequence::Underline);
    toggle(u"删除线", u"strike", current.fontStrikeOut(), &QTextCharFormat::setFontStrikeOut);
    toggle(u"上标", u"superscript", current.verticalAlignment() == QTextCharFormat::AlignSuperScript,
           [](auto &format, bool on) { format.setVerticalAlignment(on ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignNormal); });
    toggle(u"下标", u"subscript", current.verticalAlignment() == QTextCharFormat::AlignSubScript,
           [](auto &format, bool on) { format.setVerticalAlignment(on ? QTextCharFormat::AlignSubScript : QTextCharFormat::AlignNormal); });
    font.addSeparator();
    command(font, icon(u"clearFormat"), u"清除格式", writable, [this] { clearFormatting(); });

    auto &layout = submenu(menu, icon(u"alignLeft"), u"段落", writable);
    const struct { QStringView label, art; Qt::AlignmentFlag alignment; } alignments[] = {
        {u"左对齐", u"alignLeft", Qt::AlignLeft}, {u"居中", u"alignCenter", Qt::AlignHCenter},
        {u"右对齐", u"alignRight", Qt::AlignRight}, {u"两端对齐", u"alignBoth", Qt::AlignJustify},
    };
    for (const auto &entry : alignments)
        command(layout, icon(entry.art), entry.label, writable, [this, alignment = entry.alignment] { alignText(alignment); },
                {}, paragraph.alignment().testFlag(entry.alignment));
    const auto levels = activeList();
    const int depth = paragraph.intProperty(DocumentBlock::NumberingLevel);
    layout.addSeparator();
    command(layout, icon(u"indentMore"), u"增加缩进", writable && (levels.isEmpty() || levels.contains(depth + 1)),
            [this] { changeParagraphIndent(1); });
    command(layout, icon(u"indentLess"), u"减少缩进", writable && (paragraph.leftMargin() > 0 || !levels.isEmpty()),
            [this] { changeParagraphIndent(-1); });
    layout.addSeparator();
    for (const auto &[label, value] : {std::pair{u"单倍行距", 100}, {u"1.5 倍行距", 150}, {u"2 倍行距", 200}}) {
        const auto type = paragraph.lineHeightType();
        const bool currentSpacing = (type == QTextBlockFormat::SingleHeight && value == 100)
            || (type == QTextBlockFormat::ProportionalHeight && qFuzzyCompare(paragraph.lineHeight(), qreal(value)));
        command(layout, icon(u"spacing"), label, writable, [this, value] {
            QTextBlockFormat change;
            change.setLineHeight(value, QTextBlockFormat::ProportionalHeight);
            formatParagraph(change);
        }, {}, currentSpacing);
    }
    layout.addSeparator();
    const auto style = paragraph.stringProperty(DocumentBlock::ParagraphStyle);
    for (const auto &preset : GalleryStyles) {
        if (preset.id != u"Normal" && preset.heading == 0)
            continue;
        const bool active = style == preset.id || (preset.id == u"Normal" ? style.isEmpty() : paragraph.headingLevel() == preset.heading);
        command(layout, {}, preset.label, writable, [this, preset] { applyGalleryStyle(preset); }, {}, active);
    }
    command(layout, icon(u"firstLine"), u"段落设置…", writable, [this] { emit paragraphSettingsRequested(); });

    if (isEditingTextBox())
        return;
    auto &lists = submenu(menu, icon(u"list"), u"编号", writable);
    const auto *list = numbering().level({paragraph.intProperty(DocumentBlock::NumberingId), depth});
    command(lists, icon(u"bullet"), u"项目符号", writable, [this] {
        if (isList(true)) assignList(0); else applyList(u"bullet"_s, u"●"_s);
    }, {}, list && list->format == u"bullet");
    command(lists, icon(u"numbering"), u"编号列表", writable, [this] {
        if (isList(false)) assignList(0); else applyList(u"decimal"_s);
    }, {}, list && list->format != u"bullet" && list->format != u"none");
    command(lists, icon(u"list"), u"套用大纲", writable, [this] { applyList(u"decimal"_s, {}, true); });
    command(lists, icon(u"indentLess"), u"提升一级", list && depth > 0, [this] { changeListDepth(-1); });
    command(lists, icon(u"indentMore"), u"降低一级", list && levels.contains(depth + 1), [this] { changeListDepth(1); });
    command(lists, icon(u"clearFormat"), u"取消编号", list != nullptr, [this] { assignList(0); });

    menu.addSeparator();
    command(menu, icon(u"link"), u"超链接…", !hyperlinkRange().isNull(), [this] { editHyperlink(); });
    command(menu, icon(u"link"), u"打开链接", hasHyperlink(), [this] { followHyperlink(); });
    command(menu, icon(u"link"), u"取消超链接", !hyperlinkTarget().isEmpty(), [this] { clearHyperlink(); });
    menu.addSeparator();
    command(menu, icon(u"find"), u"查找", true, [this] { emit findRequested(false); }, QKeySequence::Find);
    command(menu, icon(u"replace"), u"替换", true, [this] { emit findRequested(true); }, QKeySequence(Qt::CTRL | Qt::Key_H));
}

void PagedEditor::addTableContextActions(QMenu &menu, QTextTable &table, QRect cells)
{
    auto &insert = submenu(menu, icon(u"table"), u"插入");
    auto &remove = submenu(menu, icon(Symbol::Delete), u"删除");
    const auto item = [&](QMenu &parent, QStringView title, Symbol symbol, TableEdit edit) {
        command(parent, icon(symbol), title, TableEditor::canChange(table, cells, edit), [this, edit] { editTable(edit); });
    };
    item(insert, u"在上方插入行", Symbol::Row, TableEdit::RowAbove);
    item(insert, u"在下方插入行", Symbol::Row, TableEdit::RowBelow);
    insert.addSeparator();
    item(insert, u"在左侧插入列", Symbol::Column, TableEdit::ColumnLeft);
    item(insert, u"在右侧插入列", Symbol::Column, TableEdit::ColumnRight);
    item(remove, u"删除行", Symbol::Row, TableEdit::DeleteRows);
    item(remove, u"删除列", Symbol::Column, TableEdit::DeleteColumns);
    remove.addSeparator();
    command(remove, icon(Symbol::Delete), u"删除表格", true, [this] { deleteTable(); });
    item(menu, u"合并单元格", Symbol::Merge, TableEdit::Merge);
    item(menu, u"拆分单元格", Symbol::Split, TableEdit::Split);
}

