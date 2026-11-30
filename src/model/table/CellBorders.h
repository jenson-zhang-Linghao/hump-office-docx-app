#pragma once

#include <QPen>
#include <QTextFormat>
#include <array>

namespace CellBorders {
constexpr int Edited = QTextFormat::UserProperty + 25;
constexpr int DiagonalDown = QTextFormat::UserProperty + 26;
constexpr int DiagonalUp = QTextFormat::UserProperty + 27;
inline constexpr QStringView Names[] = {u"top", u"right", u"bottom", u"left", u"tl2br", u"tr2bl"};

inline QPen pen(const QTextTableCellFormat &format, int edge)
{
    if (edge >= 4)
        return format.hasProperty(DiagonalDown + edge - 4)
            ? format.property(DiagonalDown + edge - 4).value<QPen>() : QPen(Qt::NoPen);
    constexpr auto widths = std::array{&QTextTableCellFormat::topBorder, &QTextTableCellFormat::rightBorder,
                                       &QTextTableCellFormat::bottomBorder, &QTextTableCellFormat::leftBorder};
    constexpr auto styles = std::array{&QTextTableCellFormat::topBorderStyle, &QTextTableCellFormat::rightBorderStyle,
                                       &QTextTableCellFormat::bottomBorderStyle, &QTextTableCellFormat::leftBorderStyle};
    constexpr auto brushes = std::array{&QTextTableCellFormat::topBorderBrush, &QTextTableCellFormat::rightBorderBrush,
                                       &QTextTableCellFormat::bottomBorderBrush, &QTextTableCellFormat::leftBorderBrush};
    const auto style = (format.*styles[edge])();
    const qreal width = (format.*widths[edge])();
    if (style == QTextFrameFormat::BorderStyle_None || width <= 0)
        return QPen(Qt::NoPen);
    return QPen((format.*brushes[edge])(), width, style == QTextFrameFormat::BorderStyle_Dashed ? Qt::DashLine
        : style == QTextFrameFormat::BorderStyle_Dotted ? Qt::DotLine : Qt::SolidLine);
}

inline void set(QTextTableCellFormat &format, int edge, const QPen &pen)
{
    if (edge >= 4) {
        format.setProperty(DiagonalDown + edge - 4, pen);
        return;
    }
    constexpr auto widths = std::array{&QTextTableCellFormat::setTopBorder, &QTextTableCellFormat::setRightBorder,
                                       &QTextTableCellFormat::setBottomBorder, &QTextTableCellFormat::setLeftBorder};
    constexpr auto styles = std::array{&QTextTableCellFormat::setTopBorderStyle, &QTextTableCellFormat::setRightBorderStyle,
                                       &QTextTableCellFormat::setBottomBorderStyle, &QTextTableCellFormat::setLeftBorderStyle};
    constexpr auto brushes = std::array{&QTextTableCellFormat::setTopBorderBrush, &QTextTableCellFormat::setRightBorderBrush,
                                       &QTextTableCellFormat::setBottomBorderBrush, &QTextTableCellFormat::setLeftBorderBrush};
    (format.*widths[edge])(pen.style() == Qt::NoPen ? 0 : pen.widthF());
    (format.*styles[edge])(pen.style() == Qt::NoPen ? QTextFrameFormat::BorderStyle_None
        : pen.style() == Qt::DashLine ? QTextFrameFormat::BorderStyle_Dashed
        : pen.style() == Qt::DotLine ? QTextFrameFormat::BorderStyle_Dotted : QTextFrameFormat::BorderStyle_Solid);
    (format.*brushes[edge])(pen.brush());
}
}
