#include "editor/PagedEditor.h"
#include "layout/table/TableWidths.h"

#include <QPainter>
#include <numeric>
#include <utility>

namespace {

using Edge = DocumentLayout::TableResizeEdge;

constexpr qreal MinimumColumnWidth = 28;
constexpr qreal MinimumRowHeight = 21;
constexpr qreal MaximumRowHeight = 2112;

enum class ColumnMode { Move, Pair, Share };

ColumnMode columnMode(int column, qsizetype count, Qt::KeyboardModifiers modifiers)
{
    if (column + 1 < count) {
        if (modifiers.testFlag(Qt::ShiftModifier))
            return ColumnMode::Pair;
        if (modifiers & (Qt::ControlModifier | Qt::MetaModifier))
            return ColumnMode::Share;
    }
    return ColumnMode::Move;
}

qreal shrinkableWidth(qreal width)
{
    return qMax(0.0, width - MinimumColumnWidth);
}

qreal shrinkableWidth(const QList<qreal> &widths, int first, int end)
{
    qreal result = 0;
    for (int i = first; i < end; ++i)
        result += shrinkableWidth(widths.at(i));
    return result;
}

QRect lineArea(const QLineF &line)
{
    return QRectF(line.p1(), line.p2()).normalized().adjusted(-2, -2, 2, 2).toAlignedRect();
}

}

std::optional<DocumentLayout::TableResizeGuide> PagedEditor::tableResizeAt(QPointF point) const
{
    if (!viewport()->rect().contains(point.toPoint()) || tableHandleAt(point) >= 0)
        return {};
    const int page = pageAtViewportY(point.y());
    return m_layout.tableResizeGuideAt(page, (point - pageOrigin(page)) / scale(), 5 / scale());
}

bool PagedEditor::beginTableResize(QPointF point)
{
    auto guide = tableResizeAt(point);
    if (!guide)
        return false;
    QTextCursor cursor(&m_document);
    cursor.setPosition(guide->tablePosition);
    auto *table = cursor.currentTable();
    if (!table || table->firstPosition() != guide->tablePosition)
        return false;

    auto widths = m_layout.tableColumnWidths(guide->tablePosition);
    if (widths.size() != table->columns())
        return false;
    const qreal available = m_layout.tableWidthLimit(guide->tablePosition);
    const auto fitted = TableWidths::fit(*table, available);
    const qreal total = std::accumulate(widths.cbegin(), widths.cend(), 0.0);
    const qreal borderWidth = qMax(0.0, qFloor(fitted.content) - total);
    const qreal slack = qMax(0.0, qFloor(available) - 1 - fitted.left - fitted.right - borderWidth - total);
    const auto format = table->format();
    const qreal indent = format.alignment().testFlag(Qt::AlignRight) ? slack
        : format.alignment().testFlag(Qt::AlignHCenter) ? slack / 2 : qMax(0.0, format.leftMargin());
    if (guide->edge == Edge::Row && guide->rowHeight <= 0) {
        guide->rowHeight = m_layout.tableRowHeights(guide->tablePosition, guide->index, 1).value(0);
        if (guide->rowHeight <= 0)
            return false;
    }
    m_tableResize = TableResizeDrag{*guide, table, (point - pageOrigin(guide->page)) / scale(),
        std::move(widths), m_document.revision(), slack, borderWidth, indent};
    return true;
}

void PagedEditor::updateTableResize(QPointF point, Qt::KeyboardModifiers modifiers)
{
    auto &drag = *m_tableResize;
    const auto before = lineArea(tableResizeLine());
    if (!drag.table || m_document.revision() != drag.revision || drag.guide.page >= m_layout.pages().size()) {
        m_tableResize.reset();
        viewport()->update(before);
        return;
    }
    const auto movement = (point - pageOrigin(drag.guide.page)) / scale() - drag.press;
    const int index = drag.guide.index;
    if (drag.guide.edge == Edge::Row) {
        const auto height = drag.guide.rowHeight;
        drag.delta = qBound(qMin(0.0, MinimumRowHeight - height), qreal(qRound(movement.y())),
                           qMax(0.0, MaximumRowHeight - height));
    } else if (drag.guide.edge == Edge::Left) {
        drag.delta = qBound(-drag.indent, qreal(qRound(movement.x())), shrinkableWidth(drag.widths.first()));
    } else {
        const auto mode = columnMode(index, drag.widths.size(), modifiers);
        const qreal rightRoom = mode == ColumnMode::Pair ? shrinkableWidth(drag.widths.at(index + 1))
            : shrinkableWidth(drag.widths, index + 1, int(drag.widths.size()));
        const qreal grow = rightRoom + (mode == ColumnMode::Move ? drag.widthGrowth : 0);
        drag.delta = qBound(-shrinkableWidth(drag.widths.at(index)), qreal(qRound(movement.x())), grow);
    }
    viewport()->update(before.united(lineArea(tableResizeLine())));
}

void PagedEditor::finishTableResize(QPointF point, Qt::KeyboardModifiers modifiers)
{
    updateTableResize(point, modifiers);
    const auto preview = lineArea(tableResizeLine());
    auto drag = std::exchange(m_tableResize, {});
    viewport()->update(preview);
    if (!drag)
        return;
    const auto movement = point - (pageOrigin(drag->guide.page) + drag->press * scale());
    if (movement.manhattanLength() < 3) {
        if (modifiers.testFlag(Qt::ShiftModifier)) {
            selectTextAt(point, true);
        } else if (const int picture = pictureAt(point); picture >= 0) {
            selectPicture(picture);
            cursorChanged(false);
        } else {
            selectTextAt(point, false);
        }
        return;
    }
    if (qAbs(drag->delta) < 0.5)
        return;

    auto widths = drag->widths;
    std::optional<qreal> indent;
    const int index = drag->guide.index;
    if (drag->guide.edge == Edge::Left) {
        indent = drag->indent + drag->delta;
        widths.first() -= drag->delta;
    } else if (drag->guide.edge == Edge::Column) {
        widths[index] += drag->delta;
        const auto mode = columnMode(index, widths.size(), modifiers);
        if (mode == ColumnMode::Pair) {
            widths[index + 1] -= drag->delta;
        } else if (mode == ColumnMode::Share) {
            const auto room = shrinkableWidth(drag->widths, index + 1, int(widths.size()));
            for (int i = index + 1; i < widths.size(); ++i) {
                const auto fraction = room > 0 ? shrinkableWidth(drag->widths.at(i)) / room
                    : 1.0 / (widths.size() - index - 1);
                widths[i] -= drag->delta * fraction;
            }
        } else {
            // Use the space to the right of the table first, then shrink columns from the far edge.
            qreal remaining = drag->delta - drag->widthGrowth;
            for (int i = int(widths.size()) - 1; i > index && remaining > 0; --i) {
                const qreal taken = qMin(remaining, shrinkableWidth(widths.at(i)));
                widths[i] -= taken;
                remaining -= taken;
            }
        }
    }
    commitTableResize(*drag, widths, indent);
}

QLineF PagedEditor::tableResizeLine() const
{
    if (!m_tableResize || m_tableResize->guide.page >= m_layout.pages().size())
        return {};
    const auto &drag = *m_tableResize;
    const auto origin = pageOrigin(drag.guide.page);
    const auto delta = drag.guide.edge == Edge::Row ? QPointF(0, drag.delta) : QPointF(drag.delta, 0);
    return QLineF(origin + (drag.guide.line.p1() + delta) * scale(),
                  origin + (drag.guide.line.p2() + delta) * scale());
}

void PagedEditor::drawTableResize(QPainter &painter) const
{
    if (!m_tableResize || qFuzzyIsNull(m_tableResize->delta))
        return;
    painter.save();
    painter.setPen(QPen(QColor(43, 87, 154), 1, Qt::DashLine));
    painter.drawLine(tableResizeLine());
    painter.restore();
}
