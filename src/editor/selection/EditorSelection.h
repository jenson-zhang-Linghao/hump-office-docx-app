#pragma once

#include <QPointer>
#include <QRect>
#include <QTextCursor>

class QTextTable;

class EditorSelection final
{
public:
    struct CellRange
    {
        const QTextTable *table = nullptr;
        QRect cells;
    };

    explicit EditorSelection(QTextCursor &cursor) : m_cursor(cursor) {}

    void extendTo(int position, bool rectangular, bool preserveCellRectangle = false);
    void selectSpan(int first, int last);
    void selectTable(const QTextTable &table);
    void selectCells(QTextTable &table, QRect cells);
    void clearFlow();
    bool hasCellSelection() const { return !m_cellTable.isNull(); }
    bool hasFlow() const { return !m_flowAnchor.isNull(); }
    bool hasSelection() const { return hasCellSelection() || hasFlow() || m_cursor.hasSelection(); }
    bool contains(int position) const;
    bool coversCaret(int position) const;
    int anchor() const { return hasFlow() ? m_flowAnchor.position() : m_cursor.anchor(); }
    int extensionAnchor(int position) const;
    int start() const;
    int end() const;
    QString text() const;
    CellRange cellRange() const;
    QList<CellRange> coveredCells() const;
    QList<QTextCursor> textRanges(bool includeProtected = false) const;
    bool canRemove() const;
    void remove();

private:
    QTextCursor &m_cursor;
    QTextCursor m_flowAnchor;
    QTextCursor m_objectStart;
    QTextCursor m_objectEnd;
    QPointer<QTextTable> m_cellTable;
    QRect m_cells;
    QList<QPair<int, int>> intervals() const;
};
