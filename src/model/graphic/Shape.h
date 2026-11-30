#pragma once

#include "model/block/Paragraph.h"

#include <QColor>
#include <QMarginsF>
#include <QString>
#include <QStringView>
#include <array>
#include <optional>

enum class ShapePreset {
    Rectangle, RoundedRectangle, Ellipse, Triangle, Diamond, Parallelogram, Trapezoid,
    Pentagon, Hexagon, Octagon, Line, RightArrow, LeftArrow, UpArrow, DownArrow,
    Chevron, Plus, Star, Callout
};

inline constexpr std::array ShapePresetNames{
    u"rect", u"roundRect", u"ellipse", u"triangle", u"diamond", u"parallelogram", u"trapezoid",
    u"pentagon", u"hexagon", u"octagon", u"line", u"rightArrow", u"leftArrow", u"upArrow", u"downArrow",
    u"chevron", u"plus", u"star5", u"wedgeRectCallout"
};

enum class TextBoxDirection { Horizontal, Vertical };

struct ShapeText
{
    QList<Paragraph> paragraphs{Paragraph{}};
    QMarginsF insets{9.6, 4.8, 9.6, 4.8}; // Logical pixels at 96 dpi.
    Qt::Alignment verticalAlignment = Qt::AlignTop;
    bool editable = true;
    TextBoxDirection direction = TextBoxDirection::Horizontal;

    bool operator==(const ShapeText &) const = default;
    QString plainText() const;
    void setPlainText(const QString &text);
};

struct GraphicShape
{
    ShapePreset preset = ShapePreset::Rectangle;
    QColor fill{0x5b, 0x9b, 0xd5};
    QColor outline{0x1f, 0x4e, 0x79};
    qreal outlineWidth = 1.5;
    std::optional<ShapeText> text;
    bool textBox = false;

    bool operator==(const GraphicShape &) const = default;
};
