#include "ui/window/MainWindow.h"
#include "io/docx/DocxFile.h"
#include "editor/qt/DocumentBlock.h"
#include "ui/find/FindBar.h"
#include "editor/PagedEditor.h"
#include "editor/table/TableEditor.h"
#include "ui/ribbon/Ribbon.h"
#include "ui/print/PrintPreview.h"
#include "ui/review/ReviewPane.h"
#include "ui/ribbon/CoverMenu.h"
#include "ui/ribbon/TypographyMenus.h"
#include "ui/drawing/ShapeMenus.h"
#include "ui/drawing/SelectionPane.h"
#include "ui/ribbon/TableGrid.h"
#include "ui/statusbar/DocumentStatusBar.h"
#include "ui/view/DocumentRulers.h"
#include "ui/view/NavigationPane.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QComboBox>
#include <QLineEdit>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QtConcurrentRun>
#include <algorithm>
#include <tuple>

namespace {
using namespace Qt::StringLiterals;
const QString DocxFilter = u"Word 文档 (*.docx)"_s;
const QString OpenWordFilter = u"Word 文档 (*.docx *.doc);;Word 97–2003 文档 (*.doc);;Word 文档 (*.docx)"_s;
constexpr qreal FontSizes[] = {8, 9, 10, 10.5, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 32, 36, 48, 60, 72};
constexpr qreal PixelsPerPoint = 96.0 / 72.0;

struct AlignmentItem
{
    const char16_t *label;
    Qt::AlignmentFlag value;
    const char16_t *shortcut;
};

struct OpenDocument
{
    std::unique_ptr<DocxFile> file;
    QString error;
};

constexpr AlignmentItem Alignments[] = {
    {u"左对齐", Qt::AlignLeft, u"Ctrl+L"},
    {u"居中", Qt::AlignHCenter, u"Ctrl+E"},
    {u"右对齐", Qt::AlignRight, u"Ctrl+R"},
    {u"两端对齐", Qt::AlignJustify, u"Ctrl+J"},
};

}

MainWindow::MainWindow() : m_editor(new PagedEditor(this)), m_file(std::make_unique<DocxFile>())
{
    setObjectName(u"wordWindow"_s);
    setMinimumSize(760, 500);
    resize(1220, 800);
    setUnifiedTitleAndToolBarOnMac(false);
    auto *file = menuBar()->addMenu(u"文件"_s);
    auto *newFile = file->addAction(u"新建"_s, QKeySequence::New, this, &MainWindow::newDocument);
    auto *open = file->addAction(u"打开…"_s, QKeySequence::Open, this, &MainWindow::chooseDocument);
    auto *save = file->addAction(u"保存"_s, QKeySequence::Save, this, [this] { saveDocument(); });
    file->addAction(u"另存为…"_s, QKeySequence::SaveAs, this, [this] { saveDocument(true); });
    file->addSeparator();
    auto *print = file->addAction(u"打印…"_s, QKeySequence::Print, this, [this] {
        const auto title = m_path.isEmpty() ? u"未命名文档"_s : QFileInfo(m_path).completeBaseName();
        showPrintPreview(*m_editor, title, this);
    });
    print->setObjectName(u"printDocument"_s);
    file->addSeparator();
    file->addAction(u"关闭窗口"_s, QKeySequence::Close, this, &MainWindow::close);

    auto *edit = menuBar()->addMenu(u"编辑"_s);
    auto *selectionPane = new SelectionPane(*m_editor, this);
    addDockWidget(Qt::RightDockWidgetArea, selectionPane);
    selectionPane->hide();
    auto *selectionPaneAction = selectionPane->toggleViewAction();
    m_undo = edit->addAction(u"撤销"_s, QKeySequence::Undo, m_editor, &PagedEditor::undo);
    m_redo = edit->addAction(u"重做"_s, QKeySequence::Redo, m_editor, &PagedEditor::redo);
    edit->addSeparator();
    m_cut = edit->addAction(u"剪切"_s, QKeySequence::Cut, m_editor, &PagedEditor::cut);
    m_copy = edit->addAction(u"复制"_s, QKeySequence::Copy, m_editor, &PagedEditor::copy);
    m_paste = edit->addAction(u"粘贴"_s, QKeySequence::Paste, m_editor, &PagedEditor::paste);
    edit->addAction(u"全选"_s, QKeySequence::SelectAll, m_editor, &PagedEditor::selectAll);
    edit->addSeparator();
    auto *find = edit->addAction(u"查找…"_s, QKeySequence::Find, this, [this] { beginFind(false); });
#ifdef Q_OS_MACOS
    const QKeySequence replaceShortcut(u"Ctrl+Alt+F"_s);
#else
    const QKeySequence replaceShortcut(QKeySequence::Replace);
#endif
    auto *replace = edit->addAction(u"替换…"_s, replaceShortcut, this, [this] { beginFind(true); });
    edit->addAction(selectionPaneAction);

    auto *insert = menuBar()->addMenu(u"插入"_s);
    auto *cover = insert->addMenu(u"封面"_s);
    populateCoverMenu(*cover, *m_editor, false);
    m_cover = new QMenu(u"封面"_s, this);
    populateCoverMenu(*m_cover, *m_editor, true);
    connect(m_cover->menuAction(), &QAction::changed, cover, [this, cover] { cover->setEnabled(m_cover->isEnabled()); });
    m_blankPage = insert->addAction(u"空白页"_s, m_editor, &PagedEditor::insertBlankPage);
    m_pageBreak = insert->addAction(u"分页符"_s, QKeySequence(u"Ctrl+Return"_s), m_editor, &PagedEditor::insertPageBreak);
    m_insertTableDialog = insert->addAction(u"插入表格…"_s, this, &MainWindow::showInsertTableDialog);
    m_insertPicture = insert->addAction(u"图片"_s, this, &MainWindow::showInsertPictureDialog);
    m_link = insert->addMenu(u"链接"_s);
    m_link->addAction(u"设置链接…"_s, m_editor, &PagedEditor::editHyperlink);
    m_openLink = m_link->addAction(u"打开链接"_s, m_editor, &PagedEditor::followHyperlink);
    m_removeLink = m_link->addAction(u"取消链接"_s, m_editor, &PagedEditor::clearHyperlink);
    auto *comments = insert->addMenu(u"批注"_s);
    auto *commentPane = new ReviewPane(*m_editor, this);
    auto *newComment = comments->addAction(u"新建批注"_s, commentPane, &ReviewPane::beginDraft);
    auto *header = insert->addAction(u"页眉"_s, m_editor, [this] { m_editor->editPageBand(true); });
    auto *footer = insert->addAction(u"页脚"_s, m_editor, [this] { m_editor->editPageBand(false); });
    auto *pageNumber = insert->addMenu(u"页码"_s);
    pageNumber->addAction(u"页首居中"_s, m_editor, [this] { m_editor->insertPageNumber(true); });
    pageNumber->addAction(u"页尾居中"_s, m_editor, [this] { m_editor->insertPageNumber(false); });
    m_insertTextBox = insert->addMenu(u"文本框"_s);
    ShapeMenus::populateTextBoxMenu(*m_insertTextBox, *m_editor);
    m_insertShape = insert->addMenu(u"形状"_s);
    ShapeMenus::populateInsertMenu(*m_insertShape, *m_editor);
    // A grid embedded in the macOS menu bar is reparented to the native menu view.
    m_insertTable = new QMenu(u"表格"_s, this);
    auto *tableGrid = new TableGrid;
    auto *gridAction = new QWidgetAction(m_insertTable);
    gridAction->setDefaultWidget(tableGrid);
    m_insertTable->addAction(gridAction);
    m_insertTable->addAction(m_insertTableDialog);
    connect(m_insertTable, &QMenu::aboutToShow, tableGrid,
            [this, tableGrid] { tableGrid->setColumnLimit(m_editor->tableColumnLimit()); });
    connect(tableGrid, &TableGrid::sizeChosen, this, [this](int rows, int columns) {
        m_insertTable->close();
        m_editor->insertTable(rows, columns);
        m_editor->setFocus();
    });

    auto *format = menuBar()->addMenu(u"格式"_s);
    auto *fontMenu = format->addMenu(u"字体"_s);
    m_bold = fontMenu->addAction(u"加粗"_s, QKeySequence::Bold, this, [this](bool checked) {
        QTextCharFormat change;
        change.setFontWeight(checked ? QFont::Bold : QFont::Normal);
        m_editor->formatText(change);
    });
    m_italic = fontMenu->addAction(u"倾斜"_s, QKeySequence::Italic, this, [this](bool checked) {
        QTextCharFormat change;
        change.setFontItalic(checked);
        m_editor->formatText(change);
    });
    m_underline = fontMenu->addAction(u"下划线"_s, QKeySequence::Underline, this, [this](bool checked) {
        QTextCharFormat change;
        change.setFontUnderline(checked);
        m_editor->formatText(change);
    });
    fontMenu->addSeparator();
    m_strike = fontMenu->addAction(u"删除线"_s, this, [this](bool checked) {
        QTextCharFormat change;
        change.setFontStrikeOut(checked);
        m_editor->formatText(change);
    });
    m_superscript = fontMenu->addAction(u"上标"_s, this, [this](bool checked) {
        QTextCharFormat change;
        change.setVerticalAlignment(checked ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignNormal);
        m_editor->formatText(change);
    });
    m_subscript = fontMenu->addAction(u"下标"_s, this, [this](bool checked) {
        QTextCharFormat change;
        change.setVerticalAlignment(checked ? QTextCharFormat::AlignSubScript : QTextCharFormat::AlignNormal);
        m_editor->formatText(change);
    });
    auto *scriptGroup = new QActionGroup(this);
    scriptGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    scriptGroup->addAction(m_superscript);
    scriptGroup->addAction(m_subscript);
    m_fontColor = fontMenu->addAction(u"字体颜色…"_s, this, [this] {
        m_editor->finishComposition();
        const auto current = m_editor->characterFormat().foreground();
        const auto initial = current.style() == Qt::NoBrush ? m_editor->palette().color(QPalette::Text) : current.color();
        const auto color = QColorDialog::getColor(initial, this, u"字体颜色"_s);
        if (color.isValid()) {
            QTextCharFormat change;
            change.setForeground(color);
            m_editor->formatText(change);
        }
    });
    for (auto *action : {m_bold, m_italic, m_underline, m_strike, m_superscript, m_subscript})
        action->setCheckable(true);
    auto *paragraphMenu = format->addMenu(u"段落"_s);
    auto *alignmentGroup = new QActionGroup(this);
    for (const auto &item : Alignments) {
        auto *action = paragraphMenu->addAction(QString(item.label), QKeySequence(QString(item.shortcut)), this,
                                                [this, value = item.value] { m_editor->alignText(value); });
        action->setCheckable(true);
        alignmentGroup->addAction(action);
        m_alignments.append(action);
    }
    paragraphMenu->addSeparator();
    m_paragraphSettings = paragraphMenu->addAction(u"段落设置…"_s, this, &MainWindow::showParagraphSettings);

    auto *referencesMenu = menuBar()->addMenu(u"引用"_s);
    const auto references = createReferenceCommands(*referencesMenu, *m_editor);
    auto *reviewMenu = menuBar()->addMenu(u"审阅"_s);
    const auto review = createReviewCommands(*reviewMenu, *m_editor, *commentPane, *newComment);
    comments->addAction(review.showComments);

    auto *view = menuBar()->addMenu(u"视图"_s);
    auto *headings = view->addAction(u"大纲"_s, this, [this] {
        m_focusView->setChecked(false);
        m_navigation->showHeadings();
    });
    headings->setObjectName(u"viewHeadings"_s);
    m_focusView = view->addAction(u"专注"_s);
    m_focusView->setObjectName(u"viewFocus"_s);
    m_focusView->setCheckable(true);
    view->addSeparator();
    const auto displayOption = [view](const QString &name, const QString &label) {
        auto *action = view->addAction(label);
        action->setObjectName(name);
        action->setCheckable(true);
        return action;
    };
    auto *ruler = displayOption(u"viewRuler"_s, u"标尺"_s);
    auto *grid = displayOption(u"viewGrid"_s, u"网格线"_s);
    auto *navigation = displayOption(u"viewNavigation"_s, u"导航窗格"_s);
    connect(grid, &QAction::toggled, m_editor, &PagedEditor::setPageGridVisible);
    auto *pageGuides = displayOption(u"viewPageGuides"_s, u"显示页眉页脚边界"_s);
    pageGuides->setChecked(true);
    connect(pageGuides, &QAction::toggled, m_editor, &PagedEditor::setPageGuidesVisible);
    view->addSeparator();
    auto *zoomDialog = view->addAction(u"缩放"_s, this, [this] {
        bool accepted = false;
        const int percent = QInputDialog::getInt(this, u"缩放"_s, u"缩放比例（%）"_s,
                                                 m_editor->zoom(), PagedEditor::MinZoom, PagedEditor::MaxZoom, 1, &accepted);
        if (accepted)
            m_editor->setZoom(percent);
        m_editor->setFocus();
    });
    zoomDialog->setObjectName(u"viewZoom"_s);
    auto *actualSize = view->addAction(u"100%"_s, QKeySequence(u"Ctrl+0"_s), this, [this] { m_editor->setZoom(100); });
    auto *fitPage = view->addAction(u"单页"_s, m_editor, [this] { m_editor->fitPage(false); });
    auto *fitWidth = view->addAction(u"页宽"_s, m_editor, [this] { m_editor->fitPage(true); });
    actualSize->setObjectName(u"viewActualSize"_s);
    fitPage->setObjectName(u"viewFitPage"_s);
    fitWidth->setObjectName(u"viewFitWidth"_s);
    const auto syncZoom = [this, actualSize, fitPage, fitWidth] {
        const auto mode = m_editor->zoomMode();
        actualSize->setChecked(mode == PagedEditor::ZoomMode::Manual && m_editor->zoom() == 100);
        fitPage->setChecked(mode == PagedEditor::ZoomMode::Page);
        fitWidth->setChecked(mode == PagedEditor::ZoomMode::Width);
    };
    for (auto *action : {actualSize, fitPage, fitWidth}) {
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, syncZoom);
    }
    syncZoom();
    connect(m_editor, &PagedEditor::viewportChanged, this, syncZoom);
    connect(m_editor, &PagedEditor::zoomModeChanged, this, syncZoom);
    view->addAction(u"放大"_s, QKeySequence::ZoomIn, this, [this] { m_editor->setZoom(m_editor->zoom() + 10); });
    view->addAction(u"缩小"_s, QKeySequence::ZoomOut, this, [this] { m_editor->setZoom(m_editor->zoom() - 10); });

#ifdef Q_OS_WIN
    // Keep menu shortcuts available when the ribbon is the only visible toolbar.
    auto *windowMenuBar = menuBar();
    for (auto *action : windowMenuBar->findChildren<QAction *>()) {
        if (!action->shortcuts().isEmpty())
            addAction(action);
    }
    windowMenuBar->hide();
#endif

    auto *central = new QWidget(this);
    auto *workspace = new QVBoxLayout(central);
    workspace->setContentsMargins(0, 0, 0, 0);
    workspace->setSpacing(0);
    m_fonts = TypographyMenus::createFontMenu();
    const auto applyFont = [this](int index) {
        const auto family = m_fonts->itemData(index).toString();
        if (family.isEmpty())
            return;
        QTextCharFormat change;
        change.setFontFamilies({family});
        change.setProperty(DocumentBlock::EastAsianFont, family);
        change.setProperty(DocumentBlock::LatinFont, family);
        m_editor->formatText(change);
        m_editor->setFocus();
    };
    connect(m_fonts, &QComboBox::activated, this, applyFont);
    connect(m_fonts->lineEdit(), &QLineEdit::returnPressed, this, [this, applyFont] {
        const auto text = m_fonts->currentText().trimmed();
        if (text == m_fonts->itemText(m_fonts->currentIndex()))
            return;
        const int index = m_fonts->findData(text, Qt::UserRole, Qt::MatchFixedString);
        if (index >= 0) {
            applyFont(index);
        } else {
            const QSignalBlocker block(m_fonts);
            TypographyMenus::syncFont(*m_fonts, m_editor->characterFontFamily());
        }
    });

    m_size = TypographyMenus::createSizeMenu();
    for (const qreal size : FontSizes)
        m_size->addItem(QString::number(size), size);
    connect(m_size, &QComboBox::activated, this, [this](int index) {
        QTextCharFormat change;
        change.setFontPointSize(m_size->itemData(index).toDouble());
        m_editor->formatText(change);
        m_editor->setFocus();
    });
    const auto editorAction = [this](const QString &label, auto handler) {
        auto *action = new QAction(label, this);
        connect(action, &QAction::triggered, this, handler);
        return action;
    };
    auto *growFont = editorAction(u"增大字号"_s, [this] { changeFontSize(true); });
    auto *shrinkFont = editorAction(u"减小字号"_s, [this] { changeFontSize(false); });
    auto *indentLess = editorAction(u"减少缩进"_s, [this] { m_editor->changeParagraphIndent(-1); });
    auto *indentMore = editorAction(u"增加缩进"_s, [this] { m_editor->changeParagraphIndent(1); });

    auto *firstLine = new QMenu(this);
    for (const auto &[label, characters] : {std::pair{u"无首行缩进", 0},
                                           {u"首行 2 字", 200}, {u"悬挂 2 字", -200}}) {
        firstLine->addAction(QString(label), this, [this, characters] {
            QTextBlockFormat change;
            change.setTextIndent(0);
            change.setProperty(DocumentBlock::FirstLineChars, characters);
            m_editor->formatParagraph(change);
        });
    }
    auto *spacing = new QMenu(this);
    for (const auto &[label, percent] : {std::pair{u"1.0", 100}, {u"1.5", 150}, {u"2.0", 200}}) {
        spacing->addAction(QString(label), this, [this, percent] {
            QTextBlockFormat change;
            change.setLineHeight(percent, QTextBlockFormat::ProportionalHeight);
            m_editor->formatParagraph(change);
        });
    }
    spacing->addAction(u"固定 28 磅"_s, this, [this] {
        QTextBlockFormat change;
        change.setLineHeight(28 * PixelsPerPoint, QTextBlockFormat::FixedHeight);
        m_editor->formatParagraph(change);
    });
    spacing->addSeparator();
    for (const auto &[label, before, after] : {std::tuple{u"段距 0", 0, 0},
                                              {u"段前 6 磅", 6, 0}, {u"段后 6 磅", 0, 6},
                                              {u"段前段后 6 磅", 6, 6}}) {
        spacing->addAction(QString(label), this, [this, before, after] {
            QTextBlockFormat change;
            change.setTopMargin(before * PixelsPerPoint);
            change.setBottomMargin(after * PixelsPerPoint);
            m_editor->formatParagraph(change);
        });
    }
    spacing->addSeparator();
    spacing->addAction(m_paragraphSettings);
    m_ribbonFormatting = {growFont, shrinkFont, indentLess, indentMore, firstLine->menuAction(), spacing->menuAction()};

    auto *pictureSize = new QAction(u"图片大小"_s, this);
    connect(pictureSize, &QAction::triggered, m_editor, &PagedEditor::showPictureSizeDialog);


    const auto homeCommands = createHomeCommands(*this, *m_editor);
    m_ribbon = new Ribbon({
        .undo = m_undo, .redo = m_redo, .newFile = newFile, .open = open, .save = save, .print = print,
        .home = homeCommands,
        .table = createTableRibbon(*this, *m_editor, *homeCommands.sort),
        .paste = m_paste, .cut = m_cut, .copy = m_copy,
        .growFont = growFont, .shrinkFont = shrinkFont, .bold = m_bold, .italic = m_italic,
        .underline = m_underline, .strike = m_strike, .subscript = m_subscript, .superscript = m_superscript,
        .fontColor = m_fontColor, .indentLess = indentLess, .indentMore = indentMore,
        .firstLine = firstLine, .alignments = m_alignments, .spacing = spacing,
        .find = find, .replace = replace, .selectionPane = selectionPaneAction,
        .cover = m_cover, .blankPage = m_blankPage, .pageBreak = m_pageBreak, .insertTable = m_insertTable,
        .link = m_link, .comments = comments, .references = references, .review = review,
        .header = header, .footer = footer, .pageNumber = pageNumber,
        .insertPicture = m_insertPicture, .insertShape = m_insertShape, .insertTextBox = m_insertTextBox,
        .headings = headings, .focusView = m_focusView, .ruler = ruler, .pageGrid = grid, .navigation = navigation,
        .pageGuides = pageGuides, .zoom = zoomDialog, .actualSize = actualSize, .fitPage = fitPage, .fitWidth = fitWidth,
        .pictureSize = pictureSize, .picture = PictureMenus::create(*this, *m_editor), .editor = m_editor,
        .shape = ShapeMenus::create(*this, *m_editor),
    }, m_fonts, m_size, central);
    workspace->addWidget(m_ribbon);
    connect(m_editor, &PagedEditor::tableLayoutRequested, this, [this] {
        m_ribbon->showTableTools(m_editor->hasTableTarget(), true);
    });
    m_findBar = new FindBar(*m_editor, central);
    connect(m_editor, &PagedEditor::findRequested, this, &MainWindow::beginFind);
    connect(m_editor, &PagedEditor::paragraphSettingsRequested, this, &MainWindow::showParagraphSettings);
    workspace->addWidget(m_findBar);
    auto *splitter = new QSplitter(Qt::Horizontal, central);
    splitter->setObjectName(u"documentViewSplitter"_s);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(4);
    splitter->setStyleSheet(u"#documentViewSplitter::handle { background: #d5dfe9; }"_s);
    m_navigation = new NavigationPane(*m_editor, splitter);
    auto *rulers = new DocumentRulers(*m_editor, splitter);
    splitter->addWidget(m_navigation);
    splitter->addWidget(rulers);
    splitter->addWidget(commentPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    workspace->addWidget(splitter, 1);
    setCentralWidget(central);

    connect(navigation, &QAction::triggered, this, [this](bool open) {
        if (open)
            m_focusView->setChecked(false);
        m_navigation->setOpen(open);
        if (!open)
            m_editor->setFocus();
    });
    connect(m_navigation, &NavigationPane::openChanged, navigation, &QAction::setChecked);
    connect(ruler, &QAction::toggled, this, [this, rulers](bool show) {
        rulers->setRulersVisible(show && !m_focusView->isChecked());
    });

    m_documentStatus = new DocumentStatusBar(*m_editor, this);
    setStatusBar(m_documentStatus);
    connect(m_documentStatus, &DocumentStatusBar::easterEggRequested, this, [this] {
        auto *thanks = new QMessageBox(QMessageBox::Information, u"HumpWord · 彩蛋"_s,
            u"你找到了 HumpWord 的彩蛋！"_s, QMessageBox::Ok, this);
        thanks->setObjectName(u"humpWordThanks"_s);
        thanks->setTextFormat(Qt::PlainText);
        thanks->setInformativeText(
            u"感谢大家使用 HumpWord，也感谢每一位分享建议和反馈的朋友。\n\n"
            u"张劲涛（zhangjintao）\nQQ：770932122"_s);
        thanks->button(QMessageBox::Ok)->setText(u"确定"_s);
        thanks->setAttribute(Qt::WA_DeleteOnClose);
        thanks->open();
    });
    auto *exitFocus = new QPushButton(u"退出专注"_s, m_editor->viewport());
    exitFocus->setObjectName(u"exitFocusView"_s);
    exitFocus->setToolTip(u"退出专注（Esc）"_s);
    exitFocus->setStyleSheet(uR"(
        #exitFocusView { color: #245588; background: white; border: 1px solid #9eb8d5; border-radius: 5px; padding: 5px 10px; }
        #exitFocusView:hover { background: #edf5ff; }
    )"_s);
    exitFocus->adjustSize();
    exitFocus->hide();
    const auto placeExit = [this, exitFocus] {
        exitFocus->move(qMax(0, m_editor->viewport()->width() - exitFocus->width() - 14), 8);
    };
    connect(m_editor, &PagedEditor::viewGeometryChanged, exitFocus, placeExit);
    connect(exitFocus, &QPushButton::clicked, m_focusView, [this] { m_focusView->setChecked(false); });
    connect(m_focusView, &QAction::toggled, this,
        [this, rulers, ruler, selectionPane, commentPane, exitFocus, placeExit, restoreNavigation = false,
         restoreSelection = false, restoreFind = false, restoreComments = false](bool active) mutable {
            if (active) {
                restoreNavigation = m_navigation->isOpen();
                restoreSelection = !selectionPane->isHidden();
                restoreFind = !m_findBar->isHidden();
                restoreComments = commentPane->isOpen();
            }
            m_ribbon->setVisible(!active);
            m_documentStatus->setVisible(!active);
            m_findBar->setVisible(!active && restoreFind);
            m_navigation->setOpen(!active && restoreNavigation);
            selectionPane->setVisible(!active && restoreSelection);
            commentPane->setOpen(!active && restoreComments);
            rulers->setRulersVisible(!active && ruler->isChecked());
            exitFocus->setVisible(active);
            if (active) {
                placeExit();
                exitFocus->raise();
            }
            m_editor->setFocus();
        });

    setStyleSheet(uR"(
        QWidget#findBar { background: #f8fafc; border-bottom: 1px solid #d3dce8; }
        #findBar QLabel, #findBar QCheckBox { color: #233b5a; }
    )"_s);
    connect(m_editor, &PagedEditor::editorStateChanged, this, &MainWindow::updateState);
    connect(&m_editor->document(), &QTextDocument::modificationChanged, this, &MainWindow::updateState, Qt::QueuedConnection);
    connect(m_editor, &PagedEditor::editBlocked, this, [this] {
        statusBar()->showMessage(u"此处包含当前版本只能预览的内容。"_s, 3500);
    });
    connect(m_editor, &PagedEditor::referenceNotice, this, [this](const QString &text) {
        statusBar()->showMessage(text, 6500);
    });
    m_editor->load(*m_file);
    m_editor->setFocus();
}

MainWindow::~MainWindow() = default;

void MainWindow::beginFind(bool replace)
{
    m_focusView->setChecked(false);
    if (replace) {
        m_findBar->begin(true);
        return;
    }
    m_findBar->hide();
    m_editor->finishComposition();
    const auto text = m_editor->selectedText();
    const bool singleLine = m_editor->canEdit() && !text.contains(QChar::ParagraphSeparator)
        && !text.contains(QChar::LineSeparator);
    m_navigation->beginSearch(singleLine ? text : QString());
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && m_focusView->isChecked()) {
        m_focusView->setChecked(false);
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::newDocument()
{
    if (!confirmCloseDocument())
        return;
    ++m_openRequest;
    statusBar()->clearMessage();
    m_path.clear();
    m_importNeedsSaveAs = false;
    m_file = std::make_unique<DocxFile>();
    m_editor->load(*m_file);
    m_editor->setFocus();
}

void MainWindow::chooseDocument()
{
    const auto directory = m_path.isEmpty() ? QString() : QFileInfo(m_path).absolutePath();
    const auto path = QFileDialog::getOpenFileName(this, u"打开 Word 文档"_s, directory, OpenWordFilter);
    if (!path.isEmpty())
        openPath(path);
}

void MainWindow::openPath(const QString &path)
{
    if (!confirmCloseDocument())
        return;
    const auto request = ++m_openRequest;
    const auto absolutePath = QFileInfo(path).absoluteFilePath();
    const int bodyRevision = m_editor->document().revision();
    const int bandRevision = m_file->bandRevision();
    const int reviewRevision = m_file->reviewRevision();
    statusBar()->showMessage(u"正在打开 %1…"_s.arg(QFileInfo(absolutePath).fileName()));
    auto *watcher = new QFutureWatcher<std::shared_ptr<OpenDocument>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, request, absolutePath, bodyRevision, bandRevision, reviewRevision] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (request != m_openRequest)
            return;
        statusBar()->clearMessage();
        if (!result->file) {
            QMessageBox::warning(this, u"无法打开文档"_s, result->error);
            return;
        }
        if ((bodyRevision != m_editor->document().revision() || bandRevision != m_file->bandRevision()
             || reviewRevision != m_file->reviewRevision())
            && !confirmCloseDocument())
            return;
        if (request != m_openRequest)
            return;
        m_file = std::move(result->file);
        m_path = absolutePath;
        m_importNeedsSaveAs = m_file->isLegacyImport() || absolutePath.endsWith(u".doc", Qt::CaseInsensitive);
        m_editor->load(*m_file);
        m_editor->setFocus();
        if (m_file->isLegacyImport())
            statusBar()->showMessage(u"已导入 Word 97–2003 文档，保存时将创建 DOCX 文件。"_s, 5500);
    });
    watcher->setFuture(QtConcurrent::run([absolutePath] {
        auto result = std::make_shared<OpenDocument>();
        result->file = std::make_unique<DocxFile>();
        if (!result->file->open(absolutePath, result->error))
            result->file.reset();
        return result;
    }));
}

bool MainWindow::saveDocument(bool choosePath)
{
    m_editor->finishComposition();
    auto path = m_path;
    if (choosePath || path.isEmpty() || m_importNeedsSaveAs) {
        if (m_importNeedsSaveAs) {
            const QFileInfo source(path);
            const auto suffix = source.suffix().compare(u"docx", Qt::CaseInsensitive) == 0 ? u"（导入）.docx"_s : u".docx"_s;
            path = source.absolutePath() + u'/' + source.completeBaseName() + suffix;
        }
        path = QFileDialog::getSaveFileName(this, u"保存 Word 文档"_s, path.isEmpty() ? u"未命名.docx"_s : path, DocxFilter,
                                            nullptr, QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty())
            return false;
        if (path.endsWith(u".doc", Qt::CaseInsensitive))
            path.chop(4);
        if (!path.endsWith(u".docx", Qt::CaseInsensitive))
            path += u".docx";
        if (QFileInfo::exists(path)
            && QMessageBox::question(this, u"替换已有文档"_s, u"是否替换 %1？"_s.arg(QFileInfo(path).fileName()),
                                     QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Save)
            return false;
    }
    QString error;
    if (!m_file->save(path, m_editor->document(), error)) {
        QMessageBox::warning(this, u"无法保存文档"_s, error);
        return false;
    }
    m_path = path;
    m_importNeedsSaveAs = false;
    m_file->markBandsSaved();
    m_file->markReviewSaved();
    m_editor->document().setModified(false);
    updateState();
    statusBar()->showMessage(u"已保存"_s, 2000);
    return true;
}

bool MainWindow::confirmCloseDocument()
{
    m_editor->finishComposition();
    if (!m_editor->document().isModified() && !m_file->hasBandChanges() && !m_file->hasReviewChanges())
        return true;
    const auto choice = QMessageBox::warning(this, u"保存更改"_s, u"是否保存当前文档的更改？"_s,
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                              QMessageBox::Save);
    return choice == QMessageBox::Discard || (choice == QMessageBox::Save && saveDocument());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    const bool close = confirmCloseDocument();
    if (close)
        ++m_openRequest;
    event->setAccepted(close);
}

void MainWindow::changeFontSize(bool increase)
{
    const qreal current = m_editor->characterFormat().font().resolve(m_editor->document().defaultFont()).pointSizeF();
    const auto first = std::begin(FontSizes);
    const auto end = std::end(FontSizes);
    const auto next = increase ? std::upper_bound(first, end, current) : std::lower_bound(first, end, current);
    if ((increase && next == end) || (!increase && next == first))
        return;
    QTextCharFormat change;
    change.setFontPointSize(increase ? *next : *std::prev(next));
    m_editor->formatText(change);
}

void MainWindow::showInsertPictureDialog()
{
    auto picture = PictureMenus::chooseImage(*this, u"插入图片"_s);
    if (!picture.image.isNull())
        m_editor->insertPicture(std::move(picture.image), picture.name, true);
    m_editor->setFocus();
}

void MainWindow::showInsertTableDialog()
{
    const int columnLimit = m_editor->tableColumnLimit();
    if (!columnLimit)
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(u"插入表格"_s);
    auto *form = new QFormLayout(&dialog);
    auto *rows = new QSpinBox;
    rows->setRange(1, TableEditor::MaxRows);
    rows->setValue(2);
    form->addRow(u"行数"_s, rows);
    auto *columns = new QSpinBox;
    columns->setRange(1, columnLimit);
    columns->setValue(2);
    form->addRow(u"列数"_s, columns);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(u"确定"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    rows->setFocus();
    rows->selectAll();
    if (dialog.exec() == QDialog::Accepted) {
        rows->interpretText();
        columns->interpretText();
        m_editor->insertTable(rows->value(), columns->value());
    }
    m_editor->setFocus();
}

void MainWindow::showParagraphSettings()
{
    m_editor->finishComposition();
    const auto current = m_editor->paragraphFormat();

    QDialog dialog(this);
    dialog.setWindowTitle(u"段落设置"_s);
    auto *form = new QFormLayout(&dialog);
    const auto spinBox = [](double value, double min, double max, const QString &suffix) {
        auto *field = new QDoubleSpinBox;
        field->setRange(min, max);
        field->setSuffix(suffix);
        field->setValue(value);
        return field;
    };
    using MarginSetter = void (QTextBlockFormat::*)(qreal);
    struct MarginField { QDoubleSpinBox *field; double initial; MarginSetter set; };
    QList<MarginField> margins;
    const auto addMargin = [&](const QString &label, double pixels, double min, MarginSetter set) {
        auto *field = spinBox(pixels / PixelsPerPoint, min, 720, u" 磅"_s);
        form->addRow(label, field);
        margins.append({field, field->value(), set});
    };
    addMargin(u"左缩进"_s, current.leftMargin(), -360, &QTextBlockFormat::setLeftMargin);
    addMargin(u"右缩进"_s, current.rightMargin(), -360, &QTextBlockFormat::setRightMargin);
    addMargin(u"段前间距"_s, current.topMargin(), 0, &QTextBlockFormat::setTopMargin);
    addMargin(u"段后间距"_s, current.bottomMargin(), 0, &QTextBlockFormat::setBottomMargin);

    const auto addValueRow = [&](const QString &label, QDoubleSpinBox *field, QComboBox *choices) {
        auto *row = new QHBoxLayout;
        row->addWidget(field);
        row->addWidget(choices);
        form->addRow(label, row);
    };
    const int characters = current.intProperty(DocumentBlock::FirstLineChars);
    auto *indent = spinBox(characters ? characters / 100.0 : current.textIndent() / PixelsPerPoint, -720, 720, {});
    auto *indentUnit = new QComboBox;
    indentUnit->addItems({u"磅"_s, u"字符"_s});
    indentUnit->setCurrentIndex(characters ? 1 : 0);
    const double initialIndent = indent->value();
    const int initialUnit = indentUnit->currentIndex();
    const auto updateIndentRange = [=](int unit) { indent->setRange(unit ? -100 : -720, unit ? 100 : 720); };
    updateIndentRange(initialUnit);
    connect(indentUnit, &QComboBox::currentIndexChanged, &dialog, updateIndentRange);
    addValueRow(u"首行缩进（负值为悬挂）"_s, indent, indentUnit);

    auto *lineMode = new QComboBox;
    lineMode->addItem(u"倍数"_s, QTextBlockFormat::ProportionalHeight);
    lineMode->addItem(u"固定值（磅）"_s, QTextBlockFormat::FixedHeight);
    lineMode->addItem(u"最小值（磅）"_s, QTextBlockFormat::MinimumHeight);
    const int initialMode = qMax(0, lineMode->findData(current.lineHeightType()));
    lineMode->setCurrentIndex(initialMode);
    const double height = current.lineHeight();
    auto *line = spinBox(initialMode ? height / PixelsPerPoint : (height > 0 ? height / 100 : 1),
                         initialMode ? 0.05 : 0.1, initialMode ? 720 : 60, {});
    const double initialLine = line->value();
    connect(lineMode, &QComboBox::currentIndexChanged, &dialog, [=](int mode) {
        line->setRange(mode ? 0.05 : 0.1, mode ? 720 : 60);
        line->setValue(mode == initialMode ? initialLine : mode ? 12 : 1);
    });
    addValueRow(u"行距"_s, line, lineMode);

    auto *letters = new QCheckBox(u"自动调整中文与西文字母间距"_s);
    auto *numbers = new QCheckBox(u"自动调整中文与数字间距"_s);
    const auto autoSpacing = [&current](int key) { return !current.hasProperty(key) || current.boolProperty(key); };
    letters->setChecked(autoSpacing(DocumentBlock::AutoSpaceLetters));
    numbers->setChecked(autoSpacing(DocumentBlock::AutoSpaceNumbers));
    form->addRow(letters);
    form->addRow(numbers);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(u"确定"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return;

    QTextBlockFormat change;
    for (const auto &margin : margins) {
        if (margin.field->value() != margin.initial)
            (change.*margin.set)(margin.field->value() * PixelsPerPoint);
    }
    const bool indentInCharacters = indentUnit->currentIndex() == 1;
    if (indentUnit->currentIndex() != initialUnit || indent->value() != initialIndent) {
        change.setProperty(DocumentBlock::FirstLineChars, indentInCharacters ? qRound(indent->value() * 100) : 0);
        change.setTextIndent(indentInCharacters ? 0 : indent->value() * PixelsPerPoint);
    }
    if (lineMode->currentIndex() != initialMode || line->value() != initialLine)
        change.setLineHeight(line->value() * (lineMode->currentIndex() ? PixelsPerPoint : 100), lineMode->currentData().toInt());
    for (const auto &[box, key] : {std::pair{letters, DocumentBlock::AutoSpaceLetters},
                                   {numbers, DocumentBlock::AutoSpaceNumbers}}) {
        if (box->isChecked() != autoSpacing(key))
            change.setProperty(key, box->isChecked());
    }
    if (!change.properties().isEmpty())
        m_editor->formatParagraph(change);
    m_editor->setFocus();
}

void MainWindow::updateState()
{
    auto &document = m_editor->document();
    const auto name = m_path.isEmpty() ? u"未命名"_s : QFileInfo(m_path).fileName();
    setWindowTitle(name + u"[*] · HumpWord"_s);
    setWindowModified(document.isModified() || m_file->hasBandChanges() || m_file->hasReviewChanges());
    setWindowFilePath(m_path);
    m_ribbon->setDocumentName(m_path.isEmpty() ? u"空文档"_s : name);
    auto notice = m_file->previewNotice();
    if (m_editor->trackingRevisions())
        notice = notice.isEmpty() ? u"修订中"_s : u"修订中   "_s + notice;
    m_documentStatus->setNotice(notice);

    const bool canEdit = m_editor->canEdit();
    const bool canFormat = m_editor->canFormat();
    const auto format = m_editor->characterFormat();
    const auto foreground = format.foreground();
    m_ribbon->setFontColor(foreground.style() == Qt::NoBrush ? QColor() : foreground.color());
    m_undo->setEnabled(document.isUndoAvailable());
    m_redo->setEnabled(document.isRedoAvailable());
    const bool boxEditing = m_editor->isEditingTextBox();
    m_copy->setEnabled(boxEditing ? m_editor->textBoxHasSelection() : m_editor->hasSelection());
    m_cut->setEnabled(boxEditing ? m_editor->textBoxHasSelection() : m_editor->canCut());
    m_paste->setEnabled(m_editor->canPaste());
    m_insertPicture->setEnabled(m_editor->canPaste());
    m_insertTextBox->setEnabled(m_editor->canPaste());
    m_insertShape->setEnabled(m_editor->canPaste());
    m_ribbon->showTableTools(m_editor->hasTableTarget());
    const auto shape = m_editor->selectedShape();
    m_ribbon->showPictureTools(m_editor->canTransformPicture(), shape.has_value(),
                               shape && shape->preset == ShapePreset::Line, shape && shape->textBox);
    const bool canInsertBodyBlock = canEdit && !boxEditing && !m_editor->isInTable();
    m_cover->setEnabled(m_editor->canInsertCover());
    m_blankPage->setEnabled(canInsertBodyBlock);
    m_pageBreak->setEnabled(canInsertBodyBlock);
    m_link->setEnabled(m_editor->canLink());
    const bool linked = m_editor->hasHyperlink();
    m_openLink->setEnabled(linked);
    m_removeLink->setEnabled(linked);
    const bool canInsertTable = m_editor->tableColumnLimit() > 0;
    m_insertTableDialog->setEnabled(canInsertTable);
    m_insertTable->menuAction()->setEnabled(canInsertTable);
    m_paragraphSettings->setEnabled(canFormat);
    for (auto *action : m_ribbonFormatting)
        action->setEnabled(canFormat);
    m_bold->setChecked(format.fontWeight() >= QFont::Bold);
    m_italic->setChecked(format.fontItalic());
    m_underline->setChecked(format.fontUnderline());
    m_strike->setChecked(format.fontStrikeOut());
    m_superscript->setChecked(format.verticalAlignment() == QTextCharFormat::AlignSuperScript);
    m_subscript->setChecked(format.verticalAlignment() == QTextCharFormat::AlignSubScript);
    for (auto *action : {m_bold, m_italic, m_underline, m_strike, m_superscript, m_subscript, m_fontColor})
        action->setEnabled(canFormat);
    for (qsizetype i = 0; i < m_alignments.size(); ++i) {
        m_alignments.at(i)->setEnabled(canFormat);
        m_alignments.at(i)->setChecked(m_editor->alignment().testFlag(Alignments[i].value));
    }
    const QSignalBlocker blockFonts(m_fonts);
    const QSignalBlocker blockSize(m_size);
    m_fonts->setEnabled(canFormat);
    m_size->setEnabled(canFormat);
    TypographyMenus::syncFont(*m_fonts, m_editor->characterFontFamily());
    const qreal size = format.fontPointSize() > 0 ? format.fontPointSize() : document.defaultFont().pointSizeF();
    TypographyMenus::syncSize(*m_size, size);
}
