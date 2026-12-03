#pragma once

#include <QtGlobal>
#include <functional>
#include <memory>

class QFont;
class QPaintDevice;
class QString;
class QTextCharFormat;
class QTextCursor;
class QTextDocument;
class QTextTable;
class QTextTableCell;
class QtTextGeometry;
class TableCellRenderer;
struct Table;
struct TableCell;

class TableLayout final
{
public:
    using CellWriter = std::function<void(QTextCursor &, const QTextTableCell &source, const QTextTableCell &target, qreal textWidth)>;

    explicit TableLayout(const QtTextGeometry &geometry) : m_geometry(geometry) {}

    // The preview result identifies the frame used for protected document positions.
    QTextTable *appendPreview(QTextCursor &cursor, const Table &preview, qreal width, qreal pageBodyHeight,
                              qreal sideMargin = 0);
    QTextTable *appendEditable(QTextCursor &cursor, const QTextTable &source, qreal width, qreal em,
                               const CellWriter &writeCell, qreal sideMargin = 0) const;
    static std::unique_ptr<QTextDocument> copyEditableCell(const QTextTableCell &cell,
                                                          const QTextDocument &document, qreal textWidth);
    static std::unique_ptr<QTextDocument> createCellDocument(const QTextDocument &parent, qreal textWidth);
    void updateEditableCellHeight(QTextTableCell target, const QTextTableCell &source,
                                  qreal textWidth, qreal tablePadding) const;
    qreal cellContentWidth(const QTextTable &table, const QTextTableCell &cell) const;
    static QTextCharFormat fitCellGlyphs(QTextCharFormat format, const QString &text, qreal width,
                                         const QFont &defaultFont, const QPaintDevice &device);

private:
    void appendPreviewCell(QTextCursor &cursor, const TableCell &cell, qreal width, qreal pageBodyHeight);
    std::unique_ptr<QTextDocument> measureCell(const TableCell &cell, const QTextDocument &document,
                                               qreal width, qreal pageBodyHeight) const;
    const QtTextGeometry &m_geometry;
    // The projected QTextDocument owns the renderer.
    TableCellRenderer *m_previewRenderer = nullptr;
};
