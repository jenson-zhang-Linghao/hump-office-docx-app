#include "ui/view/DocumentRulers.h"
#include "editor/PagedEditor.h"

#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QtMath>
#include <array>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {

constexpr qreal PixelsPerCm = 96 / 2.54;
constexpr qreal MinimumTextWidth = 0.5 * PixelsPerCm;
using Marker = PagedEditor::RulerIndent;
constexpr std::array Markers{Marker::First, Marker::Hanging, Marker::Left, Marker::Right};

QString markerName(Marker marker)
{
    switch (marker) {
    case Marker::First: return u"首行缩进"_s;
    case Marker::Hanging: return u"悬挂缩进"_s;
    case Marker::Left: return u"左缩进"_s;
    case Marker::Right: return u"右缩进"_s;
    }
    return {};
}

struct Indents
{
    qreal first;
    qreal left;
    qreal right;

    qreal position(Marker marker) const
    {
        if (marker == Marker::First)
            return first;
        return marker == Marker::Right ? right : left;
    }
};

class Ruler final : public QWidget
{
public:
    Ruler(PagedEditor &editor, Qt::Orientation orientation, QWidget *parent)
        : QWidget(parent), m_editor(editor), m_vertical(orientation == Qt::Vertical)
    {
        setObjectName(m_vertical ? u"verticalDocumentRuler"_s : u"horizontalDocumentRuler"_s);
        setAccessibleName(m_vertical ? u"垂直标尺，单位厘米"_s : u"水平标尺，单位厘米"_s);
        if (m_vertical) {
            setFixedWidth(26);
        } else {
            setFixedHeight(34);
            setMouseTracking(true);
            setFocusPolicy(Qt::ClickFocus);
        }
        connect(&editor, &PagedEditor::viewGeometryChanged, this, [this] {
            if (m_drag && !dragContextMatches())
                cancelDrag();
            update();
        });
        connect(&editor, &PagedEditor::editorStateChanged, this, [this] {
            if (m_drag && !dragContextMatches())
                cancelDrag();
            update();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(u"#e6ebf2"_s));
        const auto scale = m_editor.viewScale();
        if (m_vertical) {
            for (const auto &page : m_editor.visibleViewPages())
                paintScale(painter, page, scale);
        } else {
            const auto page = m_editor.viewPage(m_editor.viewportPage());
            paintScale(painter, page, scale);
            if (const auto indents = currentIndents(page))
                paintMarkers(painter, page, *indents);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        const auto page = m_editor.viewPage(m_editor.viewportPage());
        const auto indents = currentIndents(page);
        if (!indents)
            return;
        const auto marker = markerAt(event->position(), page, *indents);
        if (!marker)
            return;
        const qreal initial = indents->position(*marker);
        m_drag = Drag{*marker, event->position().x(), initial, initial, page, *indents, m_editor.Editor::cursor().block(),
                      m_editor.viewScale()};
        setFocus(Qt::MouseFocusReason);
        setCursor(Qt::SizeHorCursor);
        updateDrag(event->position().x());
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_drag) {
            updateDrag(event->position().x());
            return;
        }
        const auto page = m_editor.viewPage(m_editor.viewportPage());
        const auto indents = currentIndents(page);
        const auto marker = indents ? markerAt(event->position(), page, *indents) : std::nullopt;
        if (marker) {
            setCursor(Qt::SizeHorCursor);
            setToolTip(markerName(*marker));
        } else {
            unsetCursor();
            setToolTip({});
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_drag || event->button() != Qt::LeftButton)
            return;
        updateDrag(event->position().x());
        const auto drag = *m_drag;
        cancelDrag();
        if (!qFuzzyCompare(drag.initial + 1, drag.value + 1))
            m_editor.applyRulerIndent(drag.marker, drag.value, drag.page.body.width() / drag.scale);
        m_editor.setFocus(Qt::MouseFocusReason);
        event->accept();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (m_drag && event->key() == Qt::Key_Escape) {
            cancelDrag();
            m_editor.setFocus();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void hideEvent(QHideEvent *event) override
    {
        cancelDrag();
        QWidget::hideEvent(event);
    }

private:
    struct Drag
    {
        Marker marker;
        qreal grab;
        qreal initial;
        qreal value;
        PagedEditor::ViewPage page;
        Indents indents;
        QTextBlock block;
        qreal scale;
    };

    PagedEditor &m_editor;
    bool m_vertical;
    std::optional<Drag> m_drag;

    bool dragContextMatches() const
    {
        const auto page = m_editor.viewPage(m_editor.viewportPage());
        return m_drag->scale == m_editor.viewScale() && m_drag->block == m_editor.Editor::cursor().block()
            && page.body.left() == m_drag->page.body.left() && page.body.width() == m_drag->page.body.width()
            && m_editor.rulerParagraphFormat().has_value();
    }

    std::optional<Indents> currentIndents(const PagedEditor::ViewPage &page) const
    {
        if (page.body.isEmpty())
            return {};
        const auto activePage = m_editor.viewPage(m_editor.currentPage());
        if (activePage.body.left() != page.body.left() || activePage.body.width() != page.body.width())
            return {};
        const auto paragraph = m_editor.rulerParagraphFormat();
        if (!paragraph)
            return {};
        return Indents{paragraph->leftMargin() + paragraph->textIndent(), paragraph->leftMargin(),
                       page.body.width() / m_editor.viewScale() - paragraph->rightMargin()};
    }

    void paintScale(QPainter &painter, const PagedEditor::ViewPage &page, qreal scale) const
    {
        if (page.paper.isEmpty())
            return;
        const auto start = m_vertical ? page.paper.top() : page.paper.left();
        const auto end = m_vertical ? page.paper.bottom() : page.paper.right();
        const int breadth = m_vertical ? width() : height();
        const int length = m_vertical ? qMin(height(), m_editor.viewport()->height())
                                      : qMin(width(), m_editor.viewport()->width());
        if (end <= 0 || start >= length)
            return;
        const auto band = [&](qreal from, qreal to) {
            return m_vertical ? QRectF(0, from, breadth, to - from) : QRectF(from, 0, to - from, breadth);
        };
        painter.save();
        painter.setClipRect(band(0, length));
        painter.fillRect(band(start, end), QColor(u"#d9e2ed"_s));
        const auto zero = page.body.isEmpty() ? start : (m_vertical ? page.body.top() : page.body.left());
        if (!page.body.isEmpty()) {
            const auto limit = m_vertical ? page.body.bottom() : page.body.right();
            painter.fillRect(band(zero, limit), QColor(u"#fbfdff"_s));
        }
        const qreal cm = PixelsPerCm * scale;
        const int divisions = cm >= 26 ? 10 : cm >= 13 ? 2 : 1;
        const qreal step = cm / divisions;
        auto font = painter.font();
        font.setPixelSize(9);
        painter.setFont(font);
        const int first = qCeil((qMax(0.0, start) - zero) / step);
        const int last = qFloor((qMin(qreal(length), end) - zero) / step);
        for (int tick = first; tick <= last; ++tick) {
            const qreal point = qRound(zero + tick * step) + 0.5;
            const bool major = tick % divisions == 0;
            const qreal size = major ? 9 : (tick * 2) % divisions == 0 ? 6 : 3;
            painter.setPen(QColor(u"#657587"_s));
            if (m_vertical)
                painter.drawLine(QLineF(breadth - size, point, breadth, point));
            else
                painter.drawLine(QLineF(point, breadth - size, point, breadth));
            if (major && (cm >= 22 || (tick / divisions) % 2 == 0)) {
                painter.setPen(QColor(u"#34465b"_s));
                const auto label = QString::number(tick / divisions);
                if (m_vertical)
                    painter.drawText(QRectF(2, point - 6, breadth - 13, 12), Qt::AlignVCenter | Qt::AlignLeft, label);
                else
                    painter.drawText(QRectF(point - 13, 0, 26, 13), Qt::AlignCenter, label);
            }
        }
        painter.restore();
    }

    QPointF markerPoint(Marker marker, const PagedEditor::ViewPage &page, const Indents &indents) const
    {
        const qreal position = m_drag && m_drag->marker == marker ? m_drag->value : indents.position(marker);
        const qreal y = marker == Marker::First ? 14 : marker == Marker::Left ? 30 : 23;
        return {page.body.left() + position * m_editor.viewScale(), y};
    }

    std::optional<Marker> markerAt(QPointF point, const PagedEditor::ViewPage &page, const Indents &indents) const
    {
        for (const auto marker : Markers) {
            const auto delta = point - markerPoint(marker, page, indents);
            if (qAbs(delta.x()) <= 7 && qAbs(delta.y()) <= 4)
                return marker;
        }
        return {};
    }

    void paintMarkers(QPainter &painter, const PagedEditor::ViewPage &page, const Indents &indents) const
    {
        painter.save();
        painter.setClipRect(QRect(0, 0, m_editor.viewport()->width(), height()));
        painter.setRenderHint(QPainter::Antialiasing);
        for (const auto marker : Markers) {
            const auto point = markerPoint(marker, page, indents);
            painter.setPen(QColor(u"#3a6d9f"_s));
            painter.setBrush(m_drag && m_drag->marker == marker ? QColor(u"#85b7e7"_s) : QColor(u"#eef6ff"_s));
            if (marker == Marker::Left) {
                painter.drawRect(QRectF(point.x() - 5, point.y() - 3, 10, 5));
                continue;
            }
            const qreal tip = marker == Marker::First ? 3.5 : -3.5;
            painter.drawPolygon(QPolygonF{point + QPointF(-5, -tip), point + QPointF(5, -tip), point + QPointF(0, tip)});
        }
        painter.restore();
    }

    void updateDrag(qreal cursorX)
    {
        auto &drag = *m_drag;
        const qreal left = (drag.page.paper.left() - drag.page.body.left()) / drag.scale;
        const qreal right = (drag.page.paper.right() - drag.page.body.left()) / drag.scale;
        const qreal firstOffset = drag.indents.first - drag.indents.left;
        const qreal maxText = drag.indents.right - MinimumTextWidth;
        qreal min = left;
        qreal max = qMin(right, maxText);
        if (drag.marker == Marker::Right) {
            min = qMin(right, qMax(drag.indents.first, drag.indents.left) + MinimumTextWidth);
            max = right;
        } else if (drag.marker == Marker::Left) {
            min -= qMin(0.0, firstOffset);
            max = qMin(right, maxText - qMax(0.0, firstOffset));
        }
        const qreal delta = cursorX - drag.grab;
        const qreal bodyWidth = drag.page.body.width() / drag.scale;
        const qreal zero = drag.marker == Marker::Right ? bodyWidth : 0;
        const qreal step = PixelsPerCm / 10;
        const qreal snapped = zero + qRound((drag.initial + delta / drag.scale - zero) / step) * step;
        drag.value = qAbs(delta) < 2 ? drag.initial : qBound(qMin(min, max), snapped, max);
        const qreal x = drag.page.body.left() + drag.value * drag.scale;
        m_editor.setRulerGuide(x);
        const qreal indent = drag.marker == Marker::Right ? bodyWidth - drag.value : drag.value;
        QToolTip::showText(mapToGlobal(QPoint(qBound(0, qRound(x), width()), height())),
                           u"%1 cm"_s.arg(indent / PixelsPerCm, 0, 'f', 1), this);
        update();
    }

    void cancelDrag()
    {
        if (!m_drag)
            return;
        m_drag.reset();
        m_editor.setRulerGuide({});
        QToolTip::hideText();
        unsetCursor();
        update();
    }
};

}

DocumentRulers::DocumentRulers(PagedEditor &editor, QWidget *parent) : QWidget(parent)
{
    setObjectName(u"documentView"_s);
    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *corner = new QLabel(u"cm"_s, this);
    corner->setAlignment(Qt::AlignCenter);
    corner->setStyleSheet(u"background: #e6ebf2; color: #34465b; font-size: 10px;"_s);
    corner->setFixedSize(26, 34);
    m_corner = corner;
    m_horizontal = new Ruler(editor, Qt::Horizontal, this);
    m_vertical = new Ruler(editor, Qt::Vertical, this);
    layout->addWidget(m_corner, 0, 0);
    layout->addWidget(m_horizontal, 0, 1);
    layout->addWidget(m_vertical, 1, 0);
    layout->addWidget(&editor, 1, 1);
    layout->setRowStretch(1, 1);
    layout->setColumnStretch(1, 1);
    setRulersVisible(false);
}

void DocumentRulers::setRulersVisible(bool visible)
{
    m_horizontal->setVisible(visible);
    m_vertical->setVisible(visible);
    m_corner->setVisible(visible);
}
