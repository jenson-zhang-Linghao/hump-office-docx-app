#include "ui/statusbar/DocumentStatusBar.h"
#include "editor/PagedEditor.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <algorithm>
#include <array>
#include <iterator>

using namespace Qt::StringLiterals;

namespace {

constexpr std::array ZoomLevels{PagedEditor::MinZoom, 50, 75, 100, 125, 150, PagedEditor::MaxZoom};
constexpr int EasterEggClicks = 5;
constexpr int EasterEggClickTimeoutMs = 1000;

QToolButton *zoomButton(QWidget *parent, const QString &name, const QString &text, const QString &label)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(name);
    button->setText(text);
    button->setAccessibleName(label);
    button->setToolTip(label);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::TabFocus);
    return button;
}

}

DocumentStatusBar::DocumentStatusBar(PagedEditor &editor, QWidget *parent)
    : QStatusBar(parent), m_editor(editor)
{
    setObjectName(u"documentStatusBar"_s);
    setAccessibleName(u"文档状态"_s);
    setSizeGripEnabled(false);
    setMinimumHeight(32);

    auto *details = new QWidget(this);
    auto *detailsLayout = new QHBoxLayout(details);
    detailsLayout->setContentsMargins(6, 0, 0, 0);
    detailsLayout->setSpacing(16);
    m_page = new QLabel(details);
    m_page->setObjectName(u"statusPage"_s);
    m_page->installEventFilter(this);
    auto *separator = new QWidget(details);
    separator->setObjectName(u"statusSeparator"_s);
    separator->setFixedSize(1, 16);
    m_characters = new QLabel(details);
    m_characters->setObjectName(u"statusCharacters"_s);
    m_characters->setToolTip(u"正文、表格和文本框中不含空白的字符数"_s);
    detailsLayout->addWidget(m_page);
    detailsLayout->addWidget(separator);
    detailsLayout->addWidget(m_characters);
    addWidget(details);

    m_notice = new QLabel(this);
    m_notice->setObjectName(u"statusNotice"_s);
    m_notice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    addWidget(m_notice, 1);

    auto *zoomGroup = new QWidget(this);
    zoomGroup->setAccessibleName(u"文档缩放"_s);
    auto *zoomLayout = new QHBoxLayout(zoomGroup);
    zoomLayout->setContentsMargins(0, 0, 6, 0);
    zoomLayout->setSpacing(4);
    m_zoomOut = zoomButton(zoomGroup, u"statusZoomOut"_s, u"−"_s, u"缩小"_s);
    m_zoomIn = zoomButton(zoomGroup, u"statusZoomIn"_s, u"+"_s, u"放大"_s);
    m_zoomReset = zoomButton(zoomGroup, u"statusZoomReset"_s, {}, u"恢复 100% 缩放"_s);
    m_zoom = new QSlider(Qt::Horizontal, zoomGroup);
    m_zoom->setObjectName(u"statusZoom"_s);
    m_zoom->setAccessibleName(u"缩放比例"_s);
    m_zoom->setRange(PagedEditor::MinZoom, PagedEditor::MaxZoom);
    m_zoom->setFixedWidth(128);
    m_zoom->setCursor(Qt::PointingHandCursor);
    zoomLayout->addWidget(m_zoomOut);
    zoomLayout->addWidget(m_zoom);
    zoomLayout->addWidget(m_zoomIn);
    zoomLayout->addWidget(m_zoomReset);
    addPermanentWidget(zoomGroup);

    setStyleSheet(uR"(
        #documentStatusBar { background: #f7f9fc; color: #3c4858; border-top: 1px solid #d5dce4; }
        #documentStatusBar::item { border: none; }
        #documentStatusBar QLabel { color: #3c4858; font-size: 12px; }
        #statusSeparator { background: #d5dce4; }
        #documentStatusBar QToolButton {
            min-width: 24px; min-height: 24px; padding: 0;
            color: #3c4858; background: transparent; border: 1px solid transparent;
            border-radius: 4px; font-size: 12px;
        }
        #documentStatusBar QToolButton:hover:enabled { background: #e5edf8; }
        #documentStatusBar QToolButton:focus { border-color: #285f9b; }
        #documentStatusBar QToolButton:disabled { color: #9aa5b1; }
        #documentStatusBar QToolButton#statusZoomReset { min-width: 43px; }
        #statusZoom::groove:horizontal { height: 4px; background: #d5dce4; border-radius: 2px; }
        #statusZoom::sub-page:horizontal { background: #285f9b; border-radius: 2px; }
        #statusZoom::handle:horizontal {
            background: #285f9b; border: 1px solid #285f9b; width: 10px;
            margin: -4px 0; border-radius: 6px;
        }
        #statusZoom::handle:horizontal:focus { border-color: #113754; }
    )"_s);

    connect(m_zoomOut, &QToolButton::clicked, this, [this] {
        const auto current = std::lower_bound(ZoomLevels.begin(), ZoomLevels.end(), m_editor.zoom());
        if (current != ZoomLevels.begin())
            applyZoom(*std::prev(current));
    });
    connect(m_zoomIn, &QToolButton::clicked, this, [this] {
        const auto next = std::upper_bound(ZoomLevels.begin(), ZoomLevels.end(), m_editor.zoom());
        if (next != ZoomLevels.end())
            applyZoom(*next);
    });
    connect(m_zoomReset, &QToolButton::clicked, this, [this] { applyZoom(100); });
    m_zoomTimer.setInterval(16);
    m_zoomTimer.setSingleShot(true);
    connect(m_zoom, &QSlider::valueChanged, this, [this] {
        if (!m_zoomTimer.isActive())
            m_zoomTimer.start();
    });
    connect(&m_zoomTimer, &QTimer::timeout, this, [this] { applyZoom(m_zoom->value()); });
    connect(&m_editor, &PagedEditor::viewportChanged, this, &DocumentStatusBar::syncView);

    m_countTimer.setInterval(150);
    m_countTimer.setSingleShot(true);
    connect(&m_editor.document(), &QTextDocument::contentsChanged, this, [this] { m_countTimer.start(); });
    connect(&m_countTimer, &QTimer::timeout, this, &DocumentStatusBar::syncCount);
    connect(&m_editor, &PagedEditor::documentLoaded, this, &DocumentStatusBar::syncCount);
    syncView(m_editor.viewportPage(), m_editor.pageCount(), m_editor.zoom());
    syncCount();
}

bool DocumentStatusBar::eventFilter(QObject *watched, QEvent *event)
{
    // 张劲涛（zhangjintao）的致谢彩蛋藏在页码上。
    if (watched == m_page && event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && m_page->rect().contains(mouse->position().toPoint())) {
            if (!m_pageClickTime.isValid() || m_pageClickTime.elapsed() > EasterEggClickTimeoutMs)
                m_pageClickCount = 0;
            m_pageClickTime.start();
            if (++m_pageClickCount == EasterEggClicks) {
                m_pageClickCount = 0;
                emit easterEggRequested();
                return true;
            }
        }
    }
    return QStatusBar::eventFilter(watched, event);
}

void DocumentStatusBar::setNotice(const QString &text)
{
    m_notice->setText(text);
    m_notice->setToolTip(text);
}

void DocumentStatusBar::applyZoom(int zoom)
{
    m_zoomTimer.stop();
    m_editor.setZoom(zoom);
    syncView(m_editor.viewportPage(), m_editor.pageCount(), m_editor.zoom());
}

void DocumentStatusBar::syncView(int page, int totalPages, int zoom)
{
    const auto label = u"第 %1 页 / 共 %2 页"_s.arg(page).arg(totalPages);
    if (m_page->text() != label)
        m_page->setText(label);
    if (!m_zoomTimer.isActive() && m_zoom->value() != zoom) {
        const QSignalBlocker block(m_zoom);
        m_zoom->setValue(zoom);
    }
    m_zoomReset->setText(u"%1%"_s.arg(zoom));
    m_zoomOut->setEnabled(zoom > PagedEditor::MinZoom);
    m_zoomIn->setEnabled(zoom < PagedEditor::MaxZoom);
}

void DocumentStatusBar::syncCount()
{
    m_countTimer.stop();
    const QLocale chinese(QLocale::Chinese, QLocale::China);
    m_characters->setText(u"%1 个字符"_s.arg(chinese.toString(m_editor.characterCount())));
}
