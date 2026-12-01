#include "ui/ribbon/Ribbon.h"
#include "ui/ribbon/RibbonScrollArea.h"

#include <QAction>
#include <QCheckBox>
#include <QSignalBlocker>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
using namespace Qt::StringLiterals;

enum class Button { Icon, Label, Large, Quick };

QIcon icon(const QPixmap &image)
{
    if (image.isNull())
        return {};
    QPixmap disabled(image.size());
    disabled.fill(Qt::transparent);
    {
        QPainter painter(&disabled);
        painter.setOpacity(0.35);
        painter.drawPixmap(0, 0, image);
    }
    QIcon result(image);
    result.addPixmap(disabled, QIcon::Disabled);
    return result;
}

QIcon icon(QStringView name)
{
    return icon(QPixmap(u":/ribbon/"_s + name + u".png"));
}

QToolButton *command(QBoxLayout *layout, QAction *action, QStringView artwork, Button kind = Button::Icon)
{
    auto *button = new QToolButton;
    if (!artwork.isEmpty())
        action->setIcon(icon(artwork));
    button->setDefaultAction(action);
    button->setAccessibleName(action->text());
    button->setFocusPolicy(Qt::TabFocus);
    if (kind == Button::Quick) {
        action->setIconVisibleInMenu(false);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(16, 16));
        button->setFixedSize(26, 22);
    } else if (kind == Button::Large) {
        button->setProperty("ribbonLarge", true);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIconSize(QSize(22, 22));
        button->setMinimumWidth(48);
        button->setFixedHeight(56);
    } else {
        button->setToolButtonStyle(kind == Button::Label ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(16, 16));
        button->setMinimumWidth(kind == Button::Label ? 62 : 24);
        button->setFixedHeight(kind == Button::Label ? 21 : 24);
    }
    if (!action->shortcut().isEmpty())
        button->setToolTip(u"%1 (%2)"_s.arg(action->text(), action->shortcut().toString(QKeySequence::NativeText)));
    layout->addWidget(button);
    return button;
}

struct Tool { QStringView label; QStringView artwork; };

QToolButton *dropdown(QBoxLayout *layout, QMenu *menu, Tool tool, Button kind = Button::Icon)
{
    auto *action = new QAction(tool.label.toString(), layout->parentWidget());
    action->setIcon(menu->icon());
    auto *button = command(layout, action, tool.artwork, kind);
    if (kind == Button::Icon)
        button->setMinimumWidth(31);
    button->setMenu(menu);
    button->setPopupMode(QToolButton::InstantPopup);
    button->setProperty("ribbonDrop", true);
    const auto *menuAction = menu->menuAction();
    action->setEnabled(menuAction->isEnabled());
    QObject::connect(menuAction, &QAction::changed, action, [menuAction, action] {
        action->setEnabled(menuAction->isEnabled());
    });
    return button;
}

void splitListButton(QBoxLayout *layout, QAction *primary, QMenu *menu, Tool arrow, QStringView artwork)
{
    command(layout, primary, artwork);
    auto *button = dropdown(layout, menu, arrow);
    button->setProperty("ribbonListArrow", true);
    button->setIconSize(QSize(10, 10));
    button->setFixedWidth(16);
}

QHBoxLayout *horizontal(QWidget *parent = nullptr)
{
    auto *layout = parent ? new QHBoxLayout(parent) : new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    return layout;
}

QVBoxLayout *stack(QBoxLayout *parent)
{
    auto *layout = new QVBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(1);
    parent->addLayout(layout);
    return layout;
}

QHBoxLayout *group(QHBoxLayout *page, const QString &name)
{
    auto *widget = new QWidget;
    widget->setObjectName(u"ribbonGroup"_s);
    widget->setAccessibleName(name);
    auto *tools = horizontal(widget);
    tools->setContentsMargins(7, 0, 8, 0);
    tools->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    page->addWidget(widget);
    return tools;
}

QHBoxLayout *page(QTabBar *tabs, QStackedWidget *pages, const QString &name)
{
    auto *scroll = new RibbonScrollArea;
    auto *panel = new QWidget;
    panel->setObjectName(u"ribbonPanel"_s);
    auto *layout = horizontal(panel);
    layout->setContentsMargins(8, 5, 8, 2);
    layout->setSpacing(0);
    scroll->setWidget(panel);
    pages->addWidget(scroll);
    tabs->addTab(name);
    return layout;
}

class FormatPainterClick final : public QObject
{
public:
    FormatPainterClick(QToolButton &button, QAction &continuous)
        : QObject(&button), m_button(button), m_continuous(continuous)
    {
        button.installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonDblClick
            && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            m_continuous.trigger();
            m_skipRelease = true;
            return true;
        }
        if (m_skipRelease && event->type() == QEvent::MouseButtonRelease) {
            m_skipRelease = false;
            m_button.setDown(false);
            return true;
        }
        return false;
    }

private:
    QToolButton &m_button;
    QAction &m_continuous;
    bool m_skipRelease = false;
};

void styleGallery(QHBoxLayout *layout, const HomeCommands &home)
{
    for (auto *action : home.styleCards) {
        auto *button = new QToolButton;
        button->setObjectName(u"ribbonStyleCard"_s);
        button->setDefaultAction(action);
        button->setAccessibleName(action->text());
        button->setFixedSize(75, 56);
        button->setIconSize(QSize(68, 30));
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        layout->addWidget(button);
    }
    auto *more = dropdown(layout, home.styles, {u"展开样式库", u"chevronDown"});
    more->setObjectName(u"ribbonStyleMore"_s);
    more->setFixedSize(20, 56);
}

void homePage(QHBoxLayout *layout, const Ribbon::Actions &a, QComboBox *fonts, QComboBox *size)
{
    auto *clipboard = group(layout, u"剪贴板"_s);
    command(clipboard, a.paste, u"paste", Button::Large);
    auto *clipStack = stack(clipboard);
    for (auto *button : {command(clipStack, a.cut, u"cut", Button::Label),
                         command(clipStack, a.copy, u"copy", Button::Label)})
        button->setFixedHeight(18);
    auto *painter = command(clipStack, a.home.painter, u"formatPainter", Button::Label);
    painter->setFixedHeight(18);
    new FormatPainterClick(*painter, *a.home.continuousPainter);

    auto *font = stack(group(layout, u"字体"_s));
    auto *fontTop = horizontal();
    font->addLayout(fontTop);
    fontTop->addWidget(fonts);
    fontTop->addWidget(size);
    command(fontTop, a.growFont, u"growFont");
    command(fontTop, a.shrinkFont, u"shrinkFont");
    dropdown(fontTop, a.home.letterCase, {u"更改大小写", u"changeCase"});
    command(fontTop, a.home.clearFormat, u"clearFormat");
    fontTop->addStretch();

    auto *fontBottom = horizontal();
    font->addLayout(fontBottom);
    command(fontBottom, a.bold, u"bold");
    command(fontBottom, a.italic, u"italic");
    command(fontBottom, a.underline, u"underline");
    command(fontBottom, a.strike, u"strike");
    command(fontBottom, a.subscript, u"subscript");
    command(fontBottom, a.superscript, u"superscript");
    dropdown(fontBottom, a.home.highlight, {u"突出显示", u"highlight"});
    auto *fontColor = command(fontBottom, a.fontColor, u"fontColor");
    fontColor->setAccessibleName(u"字体颜色"_s);
    fontColor->setMenu(a.home.fontPalette);
    fontColor->setPopupMode(QToolButton::InstantPopup);
    fontColor->setProperty("ribbonDrop", true);
    fontColor->setMinimumWidth(31);
    dropdown(fontBottom, a.home.textShading, {u"字符底纹", u"charShading"});
    command(fontBottom, a.home.enclosed, u"enclosedChar");
    fontBottom->addStretch();

    auto *paragraph = stack(group(layout, u"段落"_s));
    auto *paraTop = horizontal();
    paragraph->addLayout(paraTop);
    splitListButton(paraTop, a.home.toggleBullets, a.home.bullets, {u"项目符号库", u"chevronDown"}, u"bullet");
    splitListButton(paraTop, a.home.toggleNumbering, a.home.numbering, {u"编号库", u"chevronDown"}, u"numbering");
    dropdown(paraTop, a.home.multilevel, {u"多级列表", u"list"});
    command(paraTop, a.indentLess, u"indentLess");
    command(paraTop, a.indentMore, u"indentMore");
    dropdown(paraTop, a.firstLine, {u"首行和悬挂缩进", u"firstLine"});
    dropdown(paraTop, a.home.asian, {u"中文版式", u"asianLayout"});
    command(paraTop, a.home.sort, u"sort");
    command(paraTop, a.home.marks, u"showMarks");

    auto *paraBottom = horizontal();
    paragraph->addLayout(paraBottom);
    constexpr QStringView alignmentIcons[] = {u"alignLeft", u"alignCenter", u"alignRight", u"alignBoth"};
    for (qsizetype i = 0; i < a.alignments.size(); ++i)
        command(paraBottom, a.alignments.at(i), alignmentIcons[i]);
    dropdown(paraBottom, a.spacing, {u"行距和段距", u"spacing"});
    dropdown(paraBottom, a.home.paragraphShading, {u"底纹", u"paraShading"});
    dropdown(paraBottom, a.home.borders, {u"边框", u"border"});
    paraBottom->addStretch();

    styleGallery(group(layout, u"样式"_s), a.home);
    auto *edit = stack(group(layout, u"编辑"_s));
    a.find->setIconText(u"查找"_s);
    a.replace->setIconText(u"替换"_s);
    command(edit, a.find, u"find", Button::Label);
    command(edit, a.replace, u"replace", Button::Label);
    command(edit, a.selectionPane, u"selectionPane", Button::Label);
}

void tablePage(QHBoxLayout *layout, const Ribbon::Actions &actions)
{
    const auto &a = actions.table;
    auto *structure = group(layout, u"选择与行列"_s);
    dropdown(structure, a.selection, {u"选择", {}}, Button::Large);
    dropdown(structure, a.deleteMenu, {u"删除", {}}, Button::Large);
    auto *insertion = stack(structure);
    for (int row = 0; row < 2; ++row) {
        auto *line = horizontal();
        insertion->addLayout(line);
        for (int col = 0; col < 2; ++col)
            command(line, a.insert.at(row * 2 + col), {}, Button::Label);
    }
    auto *cells = group(layout, u"单元格"_s);
    command(cells, a.merge, {}, Button::Large);
    command(cells, a.split, {}, Button::Large);
    auto *size = group(layout, u"尺寸"_s);
    dropdown(size, a.autoFit, {u"自动调整", {}}, Button::Large);
    auto *dimensions = stack(size);
    for (const auto &[label, field] : {std::pair{u"行高", a.height}, {u"列宽", a.width}}) {
        auto *line = horizontal();
        line->addWidget(new QLabel(QString(label)));
        line->addWidget(field);
        dimensions->addLayout(line);
    }
    auto *distribute = stack(size);
    command(distribute, a.distributeRows, {}, Button::Label);
    command(distribute, a.distributeColumns, {}, Button::Label);

    auto *align = group(layout, u"对齐与边框"_s);
    auto *grid = stack(align);
    for (int row = 0; row < 3; ++row) {
        auto *line = horizontal();
        line->setSpacing(2);
        grid->addLayout(line);
        for (int col = 0; col < 3; ++col) {
            auto *button = command(line, a.alignment.at(row * 3 + col), {});
            button->setFixedSize(23, 20);
            button->setIconSize(QSize(15, 15));
        }
    }
    dropdown(align, actions.home.borders, {u"边框", u"border"}, Button::Large);
    auto *more = group(layout, u"表格"_s);
    command(more, a.repeatHeader, {}, Button::Large);
    dropdown(more, a.more, {u"更多", {}}, Button::Large);
    layout->addStretch();
}

void insertPage(QHBoxLayout *layout, const Ribbon::Actions &a)
{
    auto *pages = group(layout, u"页面"_s);
    dropdown(pages, a.cover, {u"封面", u"coverPage"}, Button::Large);
    command(pages, a.blankPage, u"blankPage", Button::Large);
    command(pages, a.pageBreak, u"pageBreak", Button::Large);
    dropdown(group(layout, u"表格"_s), a.insertTable, {u"表格", u"table"}, Button::Large);
    auto *illustrations = group(layout, u"插图"_s);
    command(illustrations, a.insertPicture, u"picture", Button::Large);
    dropdown(illustrations, a.insertShape, {u"形状", {}}, Button::Large);
    dropdown(group(layout, u"链接"_s), a.link, {u"链接", u"link"}, Button::Large);
    dropdown(group(layout, u"批注"_s), a.comments, {u"批注", u"comment"}, Button::Large);
    auto *bands = group(layout, u"页眉和页脚"_s);
    command(bands, a.header, u"header", Button::Large);
    command(bands, a.footer, u"footer", Button::Large);
    dropdown(bands, a.pageNumber, {u"页码", u"pageNumber"}, Button::Large);
    dropdown(group(layout, u"文本"_s), a.insertTextBox, {u"文本框", u"textBox"}, Button::Large);
}

void referencesPage(QHBoxLayout *layout, const ReferenceCommands &a)
{
    auto *contents = group(layout, u"目录"_s);
    command(contents, a.contents, u"wordCount", Button::Large);
    auto *contentsStack = stack(contents);
    a.outline->setFixedHeight(24);
    contentsStack->addWidget(a.outline);
    command(contentsStack, a.updateContents, u"wordCount", Button::Label);

    auto *notes = group(layout, u"脚注与尾注"_s);
    command(notes, a.footnote, u"pageNumber", Button::Large);
    command(notes, a.endnote, u"footer", Button::Large);
    auto *noteStack = stack(notes);
    command(noteStack, a.nextFootnote, u"nextReview", Button::Label);
    command(noteStack, a.notes, u"comment", Button::Label);

    auto *citations = group(layout, u"引文与书目"_s);
    command(citations, a.citation, u"newComment", Button::Large);
    auto *citationStack = stack(citations);
    a.citationStyle->setFixedHeight(24);
    citationStack->addWidget(a.citationStyle);
    command(citationStack, a.bibliography, u"wordCount", Button::Label);

    auto *caption = group(layout, u"题注"_s);
    command(caption, a.caption, u"picture", Button::Large);
    auto *captionStack = stack(caption);
    command(captionStack, a.figures, u"table", Button::Label);
    command(captionStack, a.crossReference, u"link", Button::Label);
}

void reviewPage(QHBoxLayout *layout, const Ribbon::Actions &a)
{
    const auto &review = a.review;
    command(group(layout, u"校对"_s), review.wordCount, u"wordCount", Button::Large);
    auto *comments = group(layout, u"批注"_s);
    command(comments, review.newComment, u"newComment", Button::Large);
    command(comments, review.deleteComment, u"deleteComment", Button::Large);
    command(comments, review.previousComment, u"previousReview", Button::Large);
    command(comments, review.nextComment, u"nextReview", Button::Large);
    command(comments, review.showComments, u"comment", Button::Large);
    auto *revisions = group(layout, u"修订"_s);
    command(revisions, review.track, u"trackRevisions", Button::Large);
    command(revisions, review.previousRevision, u"previousReview", Button::Large);
    command(revisions, review.nextRevision, u"nextReview", Button::Large);
    command(revisions, review.accept, u"acceptReview", Button::Large);
    command(revisions, review.reject, u"rejectReview", Button::Large);
}

void viewPage(QHBoxLayout *layout, const Ribbon::Actions &a)
{
    auto *view = group(layout, u"视图"_s);
    command(view, a.headings, u"wordCount", Button::Large);
    command(view, a.focusView, u"selectionPane", Button::Large);
    auto *display = group(layout, u"显示"_s);
    const auto addDisplayOption = [](QVBoxLayout *column, QAction *action) {
        auto *check = new QCheckBox(action->text());
        check->setObjectName(action->objectName() + u"CheckBox");
        const auto sync = [action, check] {
            const QSignalBlocker blocker(check);
            check->setChecked(action->isChecked());
            check->setEnabled(action->isEnabled());
        };
        QObject::connect(check, &QCheckBox::clicked, action, &QAction::trigger);
        QObject::connect(action, &QAction::changed, check, sync);
        sync();
        column->addWidget(check);
    };
    auto *displayOptions = stack(display);
    for (auto *action : {a.ruler, a.pageGrid, a.navigation})
        addDisplayOption(displayOptions, action);
    auto *guides = stack(display);
    addDisplayOption(guides, a.pageGuides);
    guides->addStretch();
    auto *zoom = group(layout, u"缩放"_s);
    command(zoom, a.zoom, u"find", Button::Large);
    command(zoom, a.actualSize, u"pageNumber", Button::Large);
    command(zoom, a.fitPage, u"blankPage", Button::Large);
    command(zoom, a.fitWidth, u"alignObjects", Button::Large);
}

void divider(QHBoxLayout *layout)
{
    auto *line = new QWidget;
    line->setObjectName(u"ribbonDivider"_s);
    line->setFixedSize(1, 14);
    layout->addSpacing(4);
    layout->addWidget(line);
    layout->addSpacing(4);
}
}

Ribbon::Ribbon(const Actions &actions, QComboBox *fonts, QComboBox *size, QWidget *parent)
    : QWidget(parent), m_caption(new QLabel), m_fontColorAction(actions.fontColor)
{
    setObjectName(u"ribbon"_s);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *bar = new QWidget;
    bar->setObjectName(u"ribbonTitleBar"_s);
    bar->setFixedHeight(28);
    auto *title = horizontal(bar);
    title->setContentsMargins(12, 0, 12, 0);
    auto *tabs = m_tabs = new QTabBar;
    tabs->setObjectName(u"ribbonTabs"_s);
    tabs->setAccessibleName(u"文档工具"_s);
    tabs->setExpanding(false);
    tabs->setDrawBase(false);
    tabs->setUsesScrollButtons(false);
    tabs->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    title->addWidget(tabs, 0, Qt::AlignBottom);
    title->addStretch();
    command(title, actions.undo, u"undo", Button::Quick);
    command(title, actions.redo, u"redo", Button::Quick);
    divider(title);
    command(title, actions.newFile, u"fileNew", Button::Quick);
    command(title, actions.open, u"fileOpen", Button::Quick);
    command(title, actions.save, u"fileSave", Button::Quick);
    divider(title);
    command(title, actions.print, u"print", Button::Quick);
    title->addSpacing(12);
    m_caption->setObjectName(u"ribbonCaption"_s);
    m_caption->setFixedWidth(120);
    title->addWidget(m_caption);
    outer->addWidget(bar);

    auto *pages = new QStackedWidget;
    pages->setObjectName(u"ribbonPages"_s);
    pages->setFixedHeight(73);
    const QList<QHBoxLayout *> panels{
        page(tabs, pages, u"开始"_s), page(tabs, pages, u"插入"_s),
        page(tabs, pages, u"引用"_s), page(tabs, pages, u"审阅"_s), page(tabs, pages, u"视图"_s)
    };
    homePage(panels.at(0), actions, fonts, size);
    insertPage(panels.at(1), actions);
    referencesPage(panels.at(2), actions.references);
    reviewPage(panels.at(3), actions);
    viewPage(panels.at(4), actions);
    for (auto *panel : panels)
        panel->addStretch();
    m_tableTab = tabs->count();
    tablePage(page(tabs, pages, u"表格布局"_s), actions);
    tabs->setTabVisible(m_tableTab, false);
    m_pictureTab = tabs->count();
    auto *pictureTools = page(tabs, pages, u"图片工具"_s);
    const auto &picture = actions.picture;
    auto *adjustment = group(pictureTools, u"调整"_s);
    m_rasterTools.append(adjustment->parentWidget());
    dropdown(adjustment, picture.correction, {u"更正", {}}, Button::Large);
    dropdown(adjustment, picture.color, {u"颜色", {}}, Button::Large);
    dropdown(adjustment, picture.transparency, {u"透明度", {}}, Button::Large);
    dropdown(adjustment, picture.more, {u"更多", {}}, Button::Large);

    auto *styles = group(pictureTools, u"图片样式"_s);
    m_rasterTools.append(styles->parentWidget());
    for (auto *action : picture.styles) {
        auto *swatch = command(styles, action, {}, Button::Icon);
        swatch->setObjectName(u"ribbonPictureStyle"_s);
        swatch->setFixedSize(43, 52);
        swatch->setIconSize(QSize(40, 32));
    }
    auto *styleMenus = stack(styles);
    dropdown(styleMenus, picture.border, {u"边框", {}}, Button::Label);
    dropdown(styleMenus, picture.effects, {u"效果", {}}, Button::Label);

    auto *shapeTools = group(pictureTools, u"形状样式"_s);
    m_shapeTools = shapeTools->parentWidget();
    auto *presets = stack(shapeTools);
    m_shapePreset = dropdown(presets, actions.shape.preset, {u"更改形状", {}}, Button::Label);
    dropdown(presets, actions.shape.styles, {u"形状样式", {}}, Button::Label);
    auto *paint = stack(shapeTools);
    m_shapeFill = dropdown(paint, actions.shape.fill, {u"形状填充", {}}, Button::Label);
    dropdown(paint, actions.shape.outline, {u"形状轮廓", {}}, Button::Label);

    auto *textTools = group(pictureTools, u"文本"_s);
    m_shapeTextTools = textTools->parentWidget();
    command(textTools, actions.shape.text, u"textBox", Button::Large);
    auto *textLayout = stack(textTools);
    dropdown(textLayout, actions.shape.direction, {u"文字方向", {}}, Button::Label);
    dropdown(textLayout, actions.shape.alignment, {u"对齐文本", {}}, Button::Label);
    m_shapeTools->hide();
    m_shapeTextTools->hide();

    auto *arrangement = group(pictureTools, u"排列"_s);
    dropdown(arrangement, picture.position, {u"位置", {}}, Button::Large);
    dropdown(arrangement, picture.wrap, {u"环绕文字", {}}, Button::Large);
    dropdown(arrangement, picture.arrange, {u"排列", {}}, Button::Large);
    command(arrangement, actions.selectionPane, u"selectionPane", Button::Large);

    auto *sizeTools = group(pictureTools, u"大小"_s);
    m_rasterTools.append(dropdown(sizeTools, picture.crop, {u"裁剪", {}}, Button::Large));
    sizeTools->addWidget(PictureMenus::sizeFields(*actions.editor));
    m_pictureSize = command(sizeTools, actions.pictureSize, u"picture", Button::Large);
    pictureTools->addStretch();
    tabs->setTabVisible(m_pictureTab, false);
    connect(tabs, &QTabBar::currentChanged, pages, &QStackedWidget::setCurrentIndex);
    connect(tabs, &QTabBar::currentChanged, this, [refresh = actions.references.refresh](int index) {
        if (index == 2)
            refresh();
    });
    outer->addWidget(pages);

    setStyleSheet(uR"(
        #ribbon { background: #f3f3f3; font-size: 12px; }
        #ribbonTitleBar { background: #2b579a; }
        #ribbonCaption { color: #e9eff9; font-size: 11px; }
        #ribbonDivider { background: rgba(255, 255, 255, 90); }
        #ribbonTabs::tab { height: 24px; padding: 0 12px; border: none; color: #d6e3f5; background: transparent; }
        #ribbonTabs::tab:hover { background: #426ca8; }
        #ribbonTabs::tab:selected { color: #2b579a; background: #f3f3f3; border-top-left-radius: 4px; border-top-right-radius: 4px; }
        #ribbonPages { border-bottom: 1px solid #c6c6c6; }
        #ribbonPanel, #ribbonScroll { background: #f3f3f3; }
        #ribbonGroup { border-right: 1px solid #d4d4d4; }
        #ribbon QToolButton { background: transparent; border: 1px solid transparent; color: #222222; padding: 0 3px; }
        #ribbon QToolButton[ribbonLarge="true"] { font-size: 11px; padding: 2px 3px; }
        #ribbon QToolButton[ribbonDrop="true"] { padding-right: 9px; }
        #ribbon QToolButton::menu-indicator { subcontrol-origin: padding; subcontrol-position: right center; width: 8px; }
        #ribbon QToolButton[ribbonListArrow="true"], #ribbon #ribbonStyleMore { padding: 0; }
        #ribbon QToolButton[ribbonListArrow="true"]::menu-indicator, #ribbon #ribbonStyleMore::menu-indicator { image: none; width: 0; }
        #ribbon QToolButton:hover, #ribbon QToolButton:pressed { border-color: #c6c6c6; background: #e6e6e6; }
        #ribbon QToolButton:focus { border-color: #819ebc; }
        #ribbon QToolButton:checked { border-color: #a8c7e8; background: #cfe4f7; }
        #ribbon QToolButton:disabled, #ribbon QCheckBox:disabled { color: #868686; }
        #ribbonTitleBar QToolButton:hover { border-color: transparent; background: #426ca8; }
        #ribbonTitleBar QToolButton:pressed { background: #224982; }
        #ribbon #ribbonStyleCard, #ribbon #ribbonStyleMore { border: 1px solid #c9cfd6; border-radius: 4px; background: #ffffff; font-size: 11px; }
        #ribbon #ribbonPictureStyle {
            border: 1px solid #c9cfd6; border-radius: 3px; background: #fff; padding: 0;
        }
        #ribbon #ribbonPictureStyle:hover, #ribbon #ribbonPictureStyle:checked {
            background: #e2f1ff; border-color: #8bb6dc;
        }
        #ribbon QComboBox { background: white; border: 1px solid #c6c6c6; color: #222222; padding-left: 5px; }
        #ribbon QComboBox:disabled { background: #f5f5f5; color: #868686; }
        #ribbon QToolButton[ribbonScrollArrow="true"] {
            background: #f7f9fc;
            border: 1px solid #cad4df;
            border-radius: 3px;
            padding: 0;
        }
        #ribbon QToolButton[ribbonScrollArrow="true"]:hover,
        #ribbon QToolButton[ribbonScrollArrow="true"]:pressed {
            background: #e1ebf8;
            border-color: #9cb2cd;
        }
    )"_s);
}

void Ribbon::showTableTools(bool visible, bool reveal)
{
    const bool wasVisible = m_tabs->isTabVisible(m_tableTab);
    if (!visible && m_tabs->currentIndex() == m_tableTab)
        m_tabs->setCurrentIndex(0);
    if (visible != wasVisible)
        m_tabs->setTabVisible(m_tableTab, visible);
    if (visible && reveal)
        m_tabs->setCurrentIndex(m_tableTab);
}

void Ribbon::showPictureTools(bool visible, bool shape, bool line, bool textBox)
{
    for (auto *tool : m_rasterTools)
        tool->setVisible(visible && !shape);
    m_shapeTools->setVisible(visible && shape);
    m_shapeTextTools->setVisible(visible && shape && !line);
    m_shapeFill->setVisible(!line);
    m_shapePreset->setVisible(!line);
    const auto title = textBox ? u"文本框工具"_s : shape ? u"形状工具"_s : u"图片工具"_s;
    const auto size = textBox ? u"文本框大小"_s : shape ? u"形状大小"_s : u"图片大小"_s;
    m_tabs->setTabText(m_pictureTab, title);
    m_pictureSize->defaultAction()->setText(size);
    m_pictureSize->setAccessibleName(size);
    if (m_tabs->isTabVisible(m_pictureTab) == visible)
        return;
    if (m_tabs->currentIndex() == m_pictureTab && !visible)
        m_tabs->setCurrentIndex(0);
    m_tabs->setTabVisible(m_pictureTab, visible);
    if (visible)
        m_tabs->setCurrentIndex(m_pictureTab);
}

void Ribbon::setDocumentName(const QString &name)
{
    m_caption->setText(m_caption->fontMetrics().elidedText(name, Qt::ElideMiddle, m_caption->width()));
    m_caption->setToolTip(name);
}

void Ribbon::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int occupied = m_caption->parentWidget()->layout()->minimumSize().width() - m_caption->width();
    m_caption->setFixedWidth(qBound(45, event->size().width() - occupied, 120));
    setDocumentName(m_caption->toolTip());
}

void Ribbon::setFontColor(QColor color)
{
    if (!color.isValid())
        color = QColor(17, 17, 17);
    if (m_fontColor == color)
        return;
    m_fontColor = color;
    QPixmap image(u":/ribbon/fontColor.png"_s);
    if (image.isNull())
        return;
    {
        QPainter painter(&image);
        painter.fillRect(QRect(13, 53, 38, 6), color);
    }
    m_fontColorAction->setIcon(icon(image));
}
