#pragma once

#include "model/table/Table.h"
#include "editor/qt/DocumentAdapter.h"

#include <QTextDocument>
#include <QTextTable>
#include <QtMath>
#include <algorithm>

struct TableWidths
{
    qreal left;
    qreal right;
    qreal content;
    QList<QTextLength> columns;

    qreal widthOf(int column, int span) const
    {
        qreal width = 0;
        for (int i = column; i < column + span; ++i)
            width += columns.at(i).rawValue();
        return width;
    }

    static bool isCenteredFixed(const QTextTableFormat &format)
    {
        return format.alignment().testFlag(Qt::AlignHCenter) && format.hasProperty(TableAutoFitMode)
            && !format.boolProperty(TableAutoFitMode);
    }

    static int columnsThatFit(qreal width)
    {
        // Allow two frame margins, the rounded outer borders, and one pixel per column.
        return qMax(0, qFloor(width) - 5);
    }

    static TableWidths fit(const QTextTable &table, qreal width)
    {
        const int count = table.columns();
        qreal outerLeft = 0;
        qreal outerRight = 0;
        for (int row = 0; row < table.rows(); ++row) {
            outerLeft = qMax(outerLeft, table.cellAt(row, 0).format().toTableCellFormat().leftBorder());
            outerRight = qMax(outerRight, table.cellAt(row, count - 1).format().toTableCellFormat().rightBorder());
        }
        const bool preserveFixedGrid = !table.document()->rootFrame()->frameFormat()
            .boolProperty(DocumentAdapter::LegacyPunctuationMetrics);
        return fit(table.format(), count, width, outerLeft, outerRight, preserveFixedGrid);
    }

    static TableWidths fit(const Table &table, qreal width)
    {
        qreal outerLeft = 0;
        qreal outerRight = 0;
        for (const auto &row : table.rows) {
            for (const auto &cell : row.cells) {
                if (cell.column == 0)
                    outerLeft = qMax(outerLeft, cell.format.leftBorder());
                if (cell.column + cell.columnSpan == table.columns.size())
                    outerRight = qMax(outerRight, cell.format.rightBorder());
            }
        }
        return fit(table.format, int(table.columns.size()), width, outerLeft, outerRight);
    }

private:
    static TableWidths fit(const QTextTableFormat &format, int count, qreal width,
                           qreal outerLeft, qreal outerRight, bool preserveFixedGrid = true)
    {
        // Qt rounds frame margins and column borders to layout pixels.
        const qreal frameWidth = qMax(3, qFloor(width) - 1);
        const qreal left = 1 + qBound(0.0, format.leftMargin(), frameWidth - 3);
        const qreal right = 1 + qBound(0.0, format.rightMargin(), frameWidth - left - 2);
        const qreal available = frameWidth - left - right;
        const qreal requested = format.width().type() == QTextLength::VariableLength ? available
                                                                                   : format.width().value(available);
        const qreal content = qBound(1.0, requested, available);
        const auto preferred = format.columnWidthConstraints();
        QList<qreal> weights;
        qreal total = 0;
        for (int column = 0; column < count; ++column) {
            const auto constraint = preferred.value(column);
            const qreal weight = constraint.type() == QTextLength::VariableLength
                ? content / count : qMax(1.0, constraint.value(content));
            total += weight;
            weights.append(weight);
        }
        QList<QTextLength> columns;
        const int outerBorders = qCeil(outerLeft / 2) + qCeil(outerRight / 2);
        // Preserve the source grid when the centered fixed table and its borders fit.
        if (preserveFixedGrid && !weights.isEmpty() && isCenteredFixed(format)
            && format.width().type() == QTextLength::FixedLength
            && requested + outerBorders <= available && content * std::ranges::min(weights) >= total) {
            for (const auto weight : weights)
                columns.append(QTextLength(QTextLength::FixedLength, content * weight / total));
            return {left, right, content, std::move(columns)};
        }
        int remaining = qMax(count, qFloor(content) - outerBorders);
        for (int column = 0; column < count; ++column) {
            const int rest = count - column - 1;
            const int pixels = rest == 0 ? remaining
                : qBound(1, qRound(remaining * weights.at(column) / total), remaining - rest);
            columns.append(QTextLength(QTextLength::FixedLength, pixels));
            remaining -= pixels;
            total -= weights.at(column);
        }
        return {left, right, content, std::move(columns)};
    }
};
