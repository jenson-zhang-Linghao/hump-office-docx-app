#include "ui/view/NavigationPane.h"
#include "editor/qt/DocumentBlock.h"

#include <QAbstractListModel>
#include <QCache>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QShortcut>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTextFrame>
#include <QVBoxLayout>
#include <algorithm>

using namespace Qt::StringLiterals;

class NavigationPane::PageList final : public QAbstractListModel
{
public:
    PageList(PagedEditor &editor, QObject *parent) : QAbstractListModel(parent), m_editor(editor) {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_count;
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid))
            return {};
        const int page = index.row() + 1;
        if (role == Qt::DisplayRole)
            return u"第 %1 页"_s.arg(page);
        if (role != Qt::DecorationRole)
            return {};
        if (const auto *preview = m_previews.object(page))
            return *preview;
        const auto dpi = m_editor.devicePixelRatioF();
        auto pixmap = QPixmap::fromImage(m_editor.pageThumbnail(page, QSize(144, 94) * dpi));
        pixmap.setDevicePixelRatio(dpi);
        QIcon icon(pixmap);
        m_previews.insert(page, new QIcon(icon));
        return icon;
    }

    void refresh(int count)
    {
        m_previews.clear();
        if (count == m_count) {
            if (count > 0)
                emit dataChanged(index(0), index(count - 1), {Qt::DecorationRole});
            return;
        }
        beginResetModel();
        m_count = count;
        endResetModel();
    }

private:
    PagedEditor &m_editor;
    int m_count = 0;
    mutable QCache<int, QIcon> m_previews{48};
};

class NavigationPane::ResultList final : public QAbstractListModel
{
public:
    ResultList(PagedEditor &editor, QObject *parent) : QAbstractListModel(parent), m_editor(editor) {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_matches.size());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if ((role != Qt::DisplayRole && role != Qt::ToolTipRole) || !checkIndex(index, CheckIndexOption::IndexIsValid))
            return {};
        const auto match = m_matches.at(index.row());
        const auto block = m_editor.document().findBlock(match.start);
        if (!block.isValid())
            return {};
        const auto text = block.text();
        const auto offset = match.start - block.position();
        const auto from = qMax(0, offset - 12);
        const auto to = qMin(int(text.size()), qMax(offset + 28, match.end - block.position()));
        const auto context = (from > 0 ? u"…" : u"") + text.mid(from, to - from).simplified()
            + (to < text.size() ? u"…" : u"");
        return u"第 %1 页  %2"_s.arg(m_editor.pageForPosition(match.start)).arg(context);
    }

    void setMatches(QList<PagedEditor::TextMatch> matches)
    {
        beginResetModel();
        m_matches = std::move(matches);
        endResetModel();
    }

    PagedEditor::TextMatch matchAt(int row) const { return m_matches.at(row); }

private:
    PagedEditor &m_editor;
    QList<PagedEditor::TextMatch> m_matches;
};

NavigationPane::NavigationPane(PagedEditor &editor, QWidget *parent) : QWidget(parent), m_editor(editor)
{
    setObjectName(u"navigationPane"_s);
    setAccessibleName(u"导航窗格"_s);
    setMinimumWidth(188);
    setMaximumWidth(460);
    auto *body = new QVBoxLayout(this);
    body->setContentsMargins(10, 8, 10, 6);
    body->setSpacing(6);
    auto *title = new QHBoxLayout;
    title->addWidget(new QLabel(u"导航"_s, this), 1);
    auto *close = new QPushButton(u"×"_s, this);
    close->setObjectName(u"closeNavigationPane"_s);
    close->setAccessibleName(u"关闭导航窗格"_s);
    close->setToolTip(u"关闭导航窗格"_s);
    close->setFixedWidth(26);
    title->addWidget(close);
    body->addLayout(title);

    m_query = new QLineEdit(this);
    m_query->setObjectName(u"navigationSearch"_s);
    m_query->setAccessibleName(u"搜索文档"_s);
    m_query->setPlaceholderText(u"搜索文档"_s);
    m_query->setClearButtonEnabled(true);
    body->addWidget(m_query);

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(u"navigationTabs"_s);
    m_tabs->setDocumentMode(true);
    body->addWidget(m_tabs, 1);
    auto *headings = new QWidget(m_tabs);
    auto *headingLayout = new QVBoxLayout(headings);
    headingLayout->setContentsMargins(0, 4, 0, 0);
    m_outline = new QTreeWidget(headings);
    m_outline->setObjectName(u"navigationHeadings"_s);
    m_outline->setAccessibleName(u"文档标题"_s);
    m_outline->setHeaderHidden(true);
    m_outline->setUniformRowHeights(true);
    m_outline->setIndentation(16);
    headingLayout->addWidget(m_outline, 1);
    m_outlineEmpty = new QLabel(u"应用「标题」样式后，标题会显示在这里。"_s, headings);
    m_outlineEmpty->setAlignment(Qt::AlignTop);
    m_outlineEmpty->setWordWrap(true);
    headingLayout->addWidget(m_outlineEmpty, 1);
    m_tabs->addTab(headings, u"标题"_s);

    auto *pages = new QWidget(m_tabs);
    auto *pageLayout = new QVBoxLayout(pages);
    pageLayout->setContentsMargins(0, 4, 0, 0);
    auto *jump = new QHBoxLayout;
    jump->addWidget(new QLabel(u"页码"_s, pages));
    m_pageInput = new QSpinBox(pages);
    m_pageInput->setObjectName(u"navigationPageNumber"_s);
    m_pageInput->setAccessibleName(u"跳转页码"_s);
    m_pageInput->setRange(1, 1);
    jump->addWidget(m_pageInput, 1);
    auto *go = new QPushButton(u"跳转"_s, pages);
    go->setObjectName(u"navigationJump"_s);
    jump->addWidget(go);
    pageLayout->addLayout(jump);
    m_pages = new QListView(pages);
    m_pages->setObjectName(u"navigationPages"_s);
    m_pages->setAccessibleName(u"页面缩略图"_s);
    m_pages->setViewMode(QListView::IconMode);
    m_pages->setMovement(QListView::Static);
    m_pages->setFlow(QListView::TopToBottom);
    m_pages->setWrapping(false);
    m_pages->setUniformItemSizes(true);
    m_pages->setIconSize({144, 94});
    m_pages->setGridSize({164, 116});
    m_pages->setResizeMode(QListView::Adjust);
    m_pages->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_pageModel = new PageList(editor, m_pages);
    m_pages->setModel(m_pageModel);
    pageLayout->addWidget(m_pages, 1);
    m_tabs->addTab(pages, u"页面"_s);

    auto *results = new QWidget(m_tabs);
    auto *resultLayout = new QVBoxLayout(results);
    resultLayout->setContentsMargins(0, 4, 0, 0);
    auto *steps = new QHBoxLayout;
    m_resultCount = new QLabel(results);
    m_resultCount->setObjectName(u"navigationResultCount"_s);
    steps->addWidget(m_resultCount, 1);
    m_previous = new QPushButton(u"↑"_s, results);
    m_previous->setAccessibleName(u"上一处结果"_s);
    m_previous->setToolTip(u"上一处结果"_s);
    m_next = new QPushButton(u"↓"_s, results);
    m_next->setAccessibleName(u"下一处结果"_s);
    m_next->setToolTip(u"下一处结果"_s);
    for (auto *step : {m_previous, m_next}) {
        step->setFixedWidth(26);
        steps->addWidget(step);
    }
    resultLayout->addLayout(steps);
    m_results = new QListView(results);
    m_results->setObjectName(u"navigationResults"_s);
    m_results->setAccessibleName(u"搜索结果"_s);
    m_results->setUniformItemSizes(true);
    m_resultModel = new ResultList(editor, m_results);
    m_results->setModel(m_resultModel);
    resultLayout->addWidget(m_results, 1);
    m_tabs->addTab(results, u"结果"_s);

    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(uR"(
        #navigationPane { background: #f7f9fc; color: #24384e; }
        #navigationPane QLineEdit { min-height: 25px; padding: 1px 5px; }
        #navigationPane QTreeView, #navigationPane QListView { background: #f7f9fc; border: 0; }
        #navigationPane QTreeView::item { min-height: 23px; }
        #navigationPane QAbstractItemView { selection-background-color: #dceafa; selection-color: #17385e; }
        #navigationPane QTabBar::tab { min-width: 40px; padding: 5px 8px; color: #34465b; }
        #navigationPane QTabBar::tab:selected { color: #1d609d; border-bottom: 2px solid #2f79bb; }
    )"_s);

    connect(close, &QPushButton::clicked, this, [this] {
        setOpen(false);
        m_editor.setFocus();
    });
    const auto jumpPage = [this] {
        m_pageInput->interpretText();
        m_editor.jumpToPage(m_pageInput->value());
    };
    connect(go, &QPushButton::clicked, this, jumpPage);
    auto *pageEnter = new QShortcut(m_pageInput);
    pageEnter->setKeys({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
    pageEnter->setContext(Qt::WidgetWithChildrenShortcut);
    connect(pageEnter, &QShortcut::activated, this, jumpPage);
    const auto openPage = [this](const QModelIndex &at) { m_editor.jumpToPage(at.row() + 1); };
    connect(m_pages, &QListView::clicked, this, openPage);
    connect(m_pages, &QListView::activated, this, openPage);
    const auto openHeading = [this](QTreeWidgetItem *item) {
        const int index = item->data(0, Qt::UserRole).toInt();
        if (const auto &block = m_headings.at(index).first; block.isValid()) {
            m_editor.jumpToText(block.position());
            m_editor.setFocus();
        }
    };
    connect(m_outline, &QTreeWidget::itemClicked, this, openHeading);
    connect(m_outline, &QTreeWidget::itemActivated, this, openHeading);

    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(150);
    connect(&m_searchTimer, &QTimer::timeout, this, &NavigationPane::search);
    connect(m_query, &QLineEdit::textChanged, this, [this](const QString &query) {
        m_searchTimer.start();
        m_tabs->setCurrentIndex(query.isEmpty() ? m_browseTab : Results);
    });
    connect(m_query, &QLineEdit::returnPressed, this, [this] {
        if (m_searchTimer.isActive())
            search();
        selectResult(m_result + 1);
    });
    connect(m_results, &QListView::clicked, this, [this](const QModelIndex &at) { selectResult(at.row()); });
    connect(m_results, &QListView::activated, this, [this](const QModelIndex &at) { selectResult(at.row()); });
    connect(m_previous, &QPushButton::clicked, this, [this] { selectResult(m_result < 0 ? -1 : m_result - 1); });
    connect(m_next, &QPushButton::clicked, this, [this] { selectResult(m_result + 1); });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int tab) {
        if (tab != Results)
            m_browseTab = Tab(tab);
        if (isOpen()) {
            refresh();
            updatePosition();
        }
    });
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(160);
    connect(&m_refreshTimer, &QTimer::timeout, this, &NavigationPane::refresh);
    connect(&editor.document(), &QTextDocument::contentsChanged, this, [this] {
        m_dirty = true;
        if (isOpen())
            m_refreshTimer.start();
    });
    connect(&editor, &PagedEditor::documentLoaded, this, &NavigationPane::resetDocument);
    connect(&editor, &PagedEditor::viewportChanged, this, [this](int, int total, int) {
        if (!isOpen())
            return;
        if (m_pageModel->rowCount() != total)
            m_pageModel->refresh(total);
        updatePosition();
    });
    connect(&editor, &PagedEditor::viewGeometryChanged, this, &NavigationPane::updatePosition);
    search();
    hide();
}

QSize NavigationPane::sizeHint() const
{
    return {264, 480};
}

bool NavigationPane::isOpen() const
{
    return !isHidden();
}

void NavigationPane::setOpen(bool open)
{
    if (open == isOpen())
        return;
    setVisible(open);
    if (open) {
        refresh();
        updatePosition();
    } else {
        m_refreshTimer.stop();
        m_searchTimer.stop();
        m_pageModel->refresh(0);
        m_dirty = true;
    }
    emit openChanged(open);
}

void NavigationPane::showHeadings()
{
    m_tabs->setCurrentIndex(Headings);
    setOpen(true);
}

void NavigationPane::beginSearch(const QString &selection)
{
    setOpen(true);
    if (!selection.isEmpty())
        m_query->setText(selection);
    m_tabs->setCurrentIndex(Results);
    m_query->setFocus(Qt::ShortcutFocusReason);
    m_query->selectAll();
}

void NavigationPane::refresh()
{
    if (!isOpen() || !m_dirty)
        return;
    m_dirty = false;
    rebuildHeadings();
    m_pageModel->refresh(m_editor.pageCount());
    if (!m_query->text().isEmpty() && !m_searchTimer.isActive())
        search();
    updatePosition();
}

void NavigationPane::rebuildHeadings()
{
    QSet<int> collapsed;
    for (const auto &[block, item] : m_headings) {
        if (block.isValid() && item->childCount() && !item->isExpanded())
            collapsed.insert(block.position());
    }
    m_headings.clear();
    m_outline->clear();
    QList<QPair<int, QTreeWidgetItem *>> levels;
    const auto *root = m_editor.document().rootFrame();
    for (auto entry = root->begin(); entry != root->end(); ++entry) {
        const auto block = entry.currentBlock();
        if (!block.isValid() || DocumentBlock::isProtected(block))
            continue;
        const auto level = Reference::outlineLevel(block.blockFormat());
        if (level < 1 || level > 9)
            continue;
        auto title = block.text();
        title.remove(QChar::ObjectReplacementCharacter);
        title = title.simplified();
        if (title.isEmpty())
            continue;
        while (!levels.isEmpty() && levels.last().first >= level)
            levels.removeLast();
        auto *item = levels.isEmpty() ? new QTreeWidgetItem(m_outline) : new QTreeWidgetItem(levels.last().second);
        item->setText(0, title);
        item->setToolTip(0, title);
        item->setData(0, Qt::UserRole, int(m_headings.size()));
        m_headings.append({block, item});
        levels.append({level, item});
    }
    for (const auto &[block, item] : m_headings)
        item->setExpanded(!collapsed.contains(block.position()));
    m_outline->setVisible(!m_headings.isEmpty());
    m_outlineEmpty->setVisible(m_headings.isEmpty());
}

void NavigationPane::updatePosition()
{
    if (!isOpen())
        return;
    const int page = m_editor.viewportPage();
    m_pageInput->setMaximum(m_editor.pageCount());
    if (!m_pageInput->hasFocus())
        m_pageInput->setValue(page);
    if (m_tabs->currentIndex() == Pages && page != m_pages->currentIndex().row() + 1) {
        const auto at = m_pageModel->index(page - 1);
        m_pages->setCurrentIndex(at);
        m_pages->scrollTo(at, QAbstractItemView::EnsureVisible);
    }
    if (m_tabs->currentIndex() != Headings || m_dirty || m_headings.isEmpty())
        return;
    const auto heading = std::upper_bound(m_headings.cbegin(), m_headings.cend(), 36.0,
        [this](qreal y, const auto &entry) { return !entry.first.isValid() || y < m_editor.viewYForPosition(entry.first.position()); });
    auto *item = heading == m_headings.cbegin() ? nullptr : std::prev(heading)->second;
    for (auto *ancestor = item ? item->parent() : nullptr; ancestor; ancestor = ancestor->parent()) {
        if (!ancestor->isExpanded())
            item = ancestor;
    }
    if (m_outline->currentItem() != item)
        m_outline->setCurrentItem(item);
}

void NavigationPane::search()
{
    m_searchTimer.stop();
    m_result = -1;
    m_resultRevision = m_editor.document().revision();
    m_resultModel->setMatches(m_editor.navigationMatches(m_query->text()));
    const auto count = m_resultModel->rowCount();
    m_previous->setEnabled(count > 0);
    m_next->setEnabled(count > 0);
    m_resultCount->setText(m_query->text().isEmpty() ? u"输入要查找的文字"_s :
                           count == 0 ? u"未找到结果"_s : u"%1 处结果"_s.arg(count));
}

void NavigationPane::selectResult(int row)
{
    if (m_resultRevision != m_editor.document().revision() || m_searchTimer.isActive())
        search();
    const int count = m_resultModel->rowCount();
    if (!count)
        return;
    m_result = (row % count + count) % count;
    const auto match = m_resultModel->matchAt(m_result);
    m_results->setCurrentIndex(m_resultModel->index(m_result));
    m_results->scrollTo(m_results->currentIndex(), QAbstractItemView::EnsureVisible);
    m_resultCount->setText(u"第 %1 处 / 共 %2 处"_s.arg(m_result + 1).arg(count));
    m_editor.jumpToText(match.start, match.end);
}

void NavigationPane::resetDocument()
{
    m_searchTimer.stop();
    m_refreshTimer.stop();
    m_headings.clear();
    m_outline->clear();
    {
        const QSignalBlocker reset(m_query);
        m_query->clear();
    }
    m_dirty = true;
    m_tabs->setCurrentIndex(m_browseTab);
    m_pageModel->refresh(0);
    search();
    refresh();
}
