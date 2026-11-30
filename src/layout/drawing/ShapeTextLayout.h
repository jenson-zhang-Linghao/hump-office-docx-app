#pragma once

#include "model/graphic/Shape.h"

#include <QFont>
#include <QRectF>
#include <QTextLayout>
#include <QTransform>
#include <memory>
#include <vector>

class QPainter;

class ShapeTextLayout
{
public:
    struct Selection
    {
        int start;
        int end;
        int caret = -1;
        int preeditStart = -1;
        int preeditLength = 0;
    };

    ShapeTextLayout(ShapePreset preset, const ShapeText &text, const QRectF &frame, const QFont &font);
    QRectF caretRect(int position) const;
    int positionAt(QPointF point) const;
    int lineEdge(int position, bool end) const;
    int moveAcrossLines(int position, int direction) const;
    void paint(QPainter &painter, QColor color, const Selection *selection = nullptr) const;
    static QFont font();
    static QColor foreground(const GraphicShape &shape);
    static QTransform drawingTransform(const QRectF &frame, qreal rotation, bool horizontalFlip, bool verticalFlip);

private:
    struct Line
    {
        int start;
        int end;
        qreal top;
        qreal height;
        QTextLine text;
        QList<int> clusters;
        QList<qreal> offsets;
    };

    const Line &lineAt(int position) const;
    qreal inlinePosition(const Line &line, int position) const;
    int positionOnLine(const Line &line, qreal x) const;
    const QTextCharFormat &formatAt(int position) const;
    void appendHorizontal(const Paragraph &paragraph, int offset, const QFont &font);
    void appendVertical(const Paragraph &paragraph, int start, int end, qreal advance);

    QString m_text;
    QRectF m_clip;
    QTransform m_origin;
    QFont m_font;
    bool m_vertical;
    qreal m_width;
    qreal m_height;
    qreal m_extent = 0;
    QList<Line> m_lines;
    QList<QTextLayout::FormatRange> m_formats;
    QList<QPair<QRectF, QBrush>> m_backgrounds;
    std::vector<std::pair<int, std::unique_ptr<QTextLayout>>> m_paragraphs;
};
