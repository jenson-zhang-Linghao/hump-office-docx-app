#pragma once

#include <QImage>
#include <QTextFormat>

// QTextDocument's layout rescales some fixed lengths from Qt's default DPI to
// the paint device DPI. Convert those fields at the layout boundary only.
class QtTextGeometry final
{
public:
    explicit QtTextGeometry(const QPaintDevice &device)
        : m_factor(qreal(QImage(1, 1, QImage::Format_RGB32).logicalDpiY()) / device.logicalDpiY())
    {
    }

    bool needsConversion() const { return m_factor != 1; }
    qreal length(qreal value) const { return value * m_factor; }
    qreal documentLength(qreal value) const { return value / m_factor; }

    QTextBlockFormat paragraph(QTextBlockFormat format) const
    {
        if (!needsConversion())
            return format;
        scaleProperties(format, {QTextFormat::BlockTopMargin, QTextFormat::BlockBottomMargin});
        const auto rule = format.lineHeightType();
        if (rule == QTextBlockFormat::FixedHeight || rule == QTextBlockFormat::MinimumHeight)
            format.setLineHeight(length(format.lineHeight()), rule);
        auto tabs = format.tabPositions();
        for (auto &tab : tabs)
            tab.position = length(tab.position);
        if (!tabs.isEmpty())
            format.setTabPositions(tabs);
        return format;
    }

    QTextTableFormat table(QTextTableFormat format) const
    {
        if (!needsConversion())
            return format;
        scaleProperties(format, {QTextFormat::FrameMargin, QTextFormat::FrameLeftMargin, QTextFormat::FrameRightMargin,
                                 QTextFormat::FrameTopMargin, QTextFormat::FrameBottomMargin, QTextFormat::FramePadding,
                                 QTextFormat::FrameBorder, QTextFormat::TableCellPadding, QTextFormat::TableCellSpacing});
        if (format.width().type() == QTextLength::FixedLength)
            format.setWidth(length(format.width().rawValue()));
        auto columns = format.columnWidthConstraints();
        for (auto &column : columns) {
            if (column.type() == QTextLength::FixedLength)
                column = QTextLength(QTextLength::FixedLength, length(column.rawValue()));
        }
        format.setColumnWidthConstraints(columns);
        return format;
    }

    QTextTableCellFormat cell(QTextTableCellFormat format) const
    {
        if (!needsConversion())
            return format;
        scaleProperties(format, {QTextFormat::TableCellLeftPadding, QTextFormat::TableCellRightPadding,
                                 QTextFormat::TableCellTopPadding, QTextFormat::TableCellBottomPadding,
                                 QTextFormat::TableCellLeftBorder, QTextFormat::TableCellRightBorder,
                                 QTextFormat::TableCellTopBorder, QTextFormat::TableCellBottomBorder});
        return format;
    }

private:
    void scaleProperties(QTextFormat &format, std::initializer_list<int> properties) const
    {
        for (int property : properties) {
            if (format.hasProperty(property))
                format.setProperty(property, length(format.doubleProperty(property)));
        }
    }

    qreal m_factor;
};
