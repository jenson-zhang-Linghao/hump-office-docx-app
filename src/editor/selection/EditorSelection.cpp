#include "editor/selection/EditorSelection.h"
#include "editor/qt/DocumentBlock.h"

#include <QStringList>
#include <QTextBlock>
#include <QTextTable>
#include <algorithm>

int EditorSelection::extensionAnchor(int position) const
{
    if (!m_objectStart.isNull())
        return position <= m_objectStart.position() ? m_objectEnd.position() : m_objectStart.position();
    return anchor();
}

void EditorSelection::extendTo(int position, bool rectangular, bool preserveCellRectangle)
{
    if (!m_objectStart.isNull() && position > m_objectStart.position() && position < m_objectEnd.position())
        position = m_objectEnd.position();
    auto anchor = m_cursor;
    anchor.setPosition(extensionAnchor(position));
    auto focus = m_cursor;
    focus.setPosition(position);
    // A pointer gesture between cells in different tables keeps its last range.
    const auto *from = anchor.currentTable();
    const auto *to = focus.currentTable();
    if (preserveCellRectangle && rectangular && from && to && from != to)
        return;
    m_cellTable.clear();
    const bool differentStory = from != to || (from && from->cellAt(anchor) != from->cellAt(focus));
    if (anchor.position() != position && differentStory && (!rectangular || from != to)) {
        // Qt adjusts a native selection that crosses a frame border. Keep the
        // original endpoints in reading order for partial cells and tables.
        m_flowAnchor = anchor;
        m_cursor = focus;
        return;
    }
    m_flowAnchor = {};
    m_cursor = anchor;
    m_cursor.setPosition(position, QTextCursor::KeepAnchor);
}

void EditorSelection::selectSpan(int first, int last)
{
    clearFlow();
    m_cursor.setPosition(first);
    m_objectStart = m_cursor;
    m_cursor.setPosition(last);
    m_objectEnd = m_cursor;
    m_cursor.setPosition(first);
    m_cursor.setPosition(last, QTextCursor::KeepAnchor);
}

void EditorSelection::selectTable(const QTextTable &table)
{
    selectSpan(table.firstPosition() - 1, table.lastPosition() + 1);
}

void EditorSelection::clearFlow()
{
    m_flowAnchor = {};
    m_objectStart = {};
    m_objectEnd = {};
    m_cellTable.clear();
}

void EditorSelection::selectCells(QTextTable &table, QRect cells)
{
    clearFlow();
    // Expand the rectangle so a covered part of a merged cell selects its owner.
    QRect previous;
    do {
        previous = cells;
        for (int row = previous.top(); row <= previous.bottom(); ++row) {
            for (int column = previous.left(); column <= previous.right(); ++column) {
                const auto cell = table.cellAt(row, column);
                if (cell.isValid())
                    cells = cells.united(QRect(cell.column(), cell.row(), cell.columnSpan(), cell.rowSpan()));
            }
        }
    } while (cells != previous);
    m_cellTable = &table;
    m_cells = cells;
    m_cursor = table.cellAt(cells.top(), cells.left()).firstCursorPosition();
}

EditorSelection::CellRange EditorSelection::cellRange() const
{
    if (!hasSelection())
        return {};
    if (m_cellTable)
        return {m_cellTable.data(), m_cells};
    if (!hasFlow() && m_cursor.hasComplexSelection()) {
        int row, rows, column, columns;
        m_cursor.selectedTableCells(&row, &rows, &column, &columns);
        return {m_cursor.currentTable(), QRect(column, row, columns, rows)};
    }
    auto first = m_cursor;
    first.setPosition(start() + 1);
    const auto *table = first.currentTable();
    if (table && start() == table->firstPosition() - 1 && end() == table->lastPosition() + 1)
        return {table, QRect(0, 0, table->columns(), table->rows())};
    return {};
}

QList<EditorSelection::CellRange> EditorSelection::coveredCells() const
{
    QList<CellRange> cells;
    if (!hasSelection())
        return cells;

    const auto rectangle = cellRange();
    if (rectangle.table)
        return {rectangle};

    const int first = start();
    const int last = end();
    const auto appendCovered = [&](const auto &append, const QTextFrame &frame) -> void {
        for (const auto *child : frame.childFrames()) {
            if (child->lastPosition() < first || child->firstPosition() > last)
                continue;
            if (const auto *table = qobject_cast<const QTextTable *>(child)) {
                if (first <= table->firstPosition() - 1 && last >= table->lastPosition() + 1) {
                    cells.append({table, QRect(0, 0, table->columns(), table->rows())});
                } else {
                    for (int row = 0; row < table->rows(); ++row) {
                        for (int column = 0; column < table->columns(); ++column) {
                            const auto cell = table->cellAt(row, column);
                            if (cell.isValid() && cell.row() == row && cell.column() == column
                                && first <= cell.firstPosition() && cell.lastPosition() < last) {
                                cells.append({table, QRect(column, row, 1, 1)});
                            }
                        }
                    }
                }
            }
            append(append, *child);
        }
    };
    appendCovered(appendCovered, *m_cursor.document()->rootFrame());
    return cells;
}

int EditorSelection::start() const
{
    if (m_cellTable)
        return m_cellTable->cellAt(m_cells.top(), m_cells.left()).firstPosition();
    return hasFlow() ? qMin(anchor(), m_cursor.position()) : m_cursor.selectionStart();
}

int EditorSelection::end() const
{
    if (m_cellTable) {
        int end = start();
        for (int row = m_cells.top(); row <= m_cells.bottom(); ++row)
            for (int column = m_cells.left(); column <= m_cells.right(); ++column)
                end = qMax(end, m_cellTable->cellAt(row, column).lastPosition());
        return end;
    }
    return hasFlow() ? qMax(anchor(), m_cursor.position()) : m_cursor.selectionEnd();
}

QList<QPair<int, int>> EditorSelection::intervals() const
{
    if (!m_cellTable && (hasFlow() || !m_cursor.hasComplexSelection()))
        return {{start(), end()}};
    const auto range = cellRange();
    QList<QPair<int, int>> result;
    if (!range.table)
        return result;
    for (int row = range.cells.top(); row <= range.cells.bottom(); ++row) {
        for (int column = range.cells.left(); column <= range.cells.right(); ++column) {
            const auto cell = range.table->cellAt(row, column);
            if (cell.isValid() && cell.row() == row && cell.column() == column)
                result.append({cell.firstPosition(), cell.lastPosition()});
        }
    }
    return result;
}

bool EditorSelection::contains(int position) const
{
    if (!hasSelection())
        return false;
    return std::ranges::any_of(intervals(), [position](const QPair<int, int> &span) {
        return span.first <= position && position < span.second;
    });
}

bool EditorSelection::coversCaret(int position) const
{
    if (!hasSelection())
        return false;
    return std::ranges::any_of(intervals(), [position](const QPair<int, int> &span) {
        return span.first <= position && position <= span.second;
    });
}

QList<QTextCursor> EditorSelection::textRanges(bool includeProtected) const
{
    QList<QTextCursor> result;
    if (!hasSelection())
        return result;
    for (const auto &[first, last] : intervals()) {
        for (auto block = m_cursor.document()->findBlock(first); block.isValid() && block.position() <= last;
             block = block.next()) {
            if (!includeProtected && DocumentBlock::isProtected(block))
                continue;
            const int blockEnd = block.position() + block.length() - 1;
            const int left = qMax(first, block.position());
            const int right = qMin(last, blockEnd);
            const bool paragraphSelected = block.position() < last
                || (block.position() == first && first == last);
            if (left >= right && (!paragraphSelected || (block.text().isEmpty()
                && block.blockFormat().boolProperty(DocumentBlock::TableSeparator))))
                continue;
            QTextCursor cursor(block);
            cursor.setPosition(left);
            cursor.setPosition(qMax(left, right), QTextCursor::KeepAnchor);
            result.append(cursor);
        }
    }
    return result;
}

QString EditorSelection::text() const
{
    const auto range = cellRange();
    if (!range.table) {
        if (hasFlow()) {
            QStringList pieces;
            for (const auto &piece : textRanges(true))
                pieces.append(piece.selectedText());
            return pieces.join(u'\n').replace(QChar::LineSeparator, u'\n');
        }
        auto text = m_cursor.selectedText();
        return text.replace(QChar::ParagraphSeparator, u'\n').replace(QChar::LineSeparator, u'\n')
            .replace(QChar(0xfdd0), u'\n').replace(QChar(0xfdd1), u'\n');
    }

    QStringList rows;
    for (int row = range.cells.top(); row <= range.cells.bottom(); ++row) {
        QStringList columns;
        for (int column = range.cells.left(); column <= range.cells.right(); ++column) {
            const auto cell = range.table->cellAt(row, column);
            QStringList paragraphs;
            if (cell.row() == row && cell.column() == column) {
                const int end = cell.lastCursorPosition().position();
                for (auto block = cell.firstCursorPosition().block(); block.isValid() && block.position() <= end;
                     block = block.next()) {
                    auto text = block.text();
                    if (!text.isEmpty())
                        paragraphs.append(text.replace(QChar::LineSeparator, u' ').replace(u'\t', u' '));
                }
            }
            columns.append(paragraphs.join(u' '));
        }
        rows.append(columns.join(u'\t'));
    }
    return rows.join(u'\n');
}

bool EditorSelection::canRemove() const
{
    if (!hasSelection())
        return false;
    for (const auto &[first, last] : intervals()) {
        auto block = m_cursor.document()->findBlock(first);
        for (; block.isValid() && block.position() < last; block = block.next()) {
            if (DocumentBlock::isProtected(block))
                return false;
        }
        // Removing the separator before a protected paragraph would merge it
        // into the preceding paragraph, invalidating its original DOCX block.
        if (block.isValid() && block.position() == last && DocumentBlock::isProtected(block))
            return false;
    }
    return true;
}

namespace {
using Span = QPair<int, int>;

void appendRemovals(QTextFrame::iterator it, QTextFrame::iterator end, int first, int last, QList<Span> &pieces)
{
    Span run{-1, -1};
    const auto flush = [&] {
        if (run.first >= 0)
            pieces.append(run);
        run = {-1, -1};
    };
    for (; it != end; ++it) {
        int left, right;
        if (const auto *table = qobject_cast<QTextTable *>(it.currentFrame())) {
            left = table->firstPosition() - 1;
            right = table->lastPosition() + 1;
            if (left >= last)
                break;
            if (right <= first)
                continue;
            if (first > left || last < right) {
                flush();
                for (int row = 0; row < table->rows(); ++row) {
                    for (int column = 0; column < table->columns(); ++column) {
                        const auto cell = table->cellAt(row, column);
                        if (cell.isValid() && cell.row() == row && cell.column() == column
                            && cell.firstPosition() < last && cell.lastPosition() > first)
                            appendRemovals(cell.begin(), cell.end(), first, last, pieces);
                    }
                }
                continue;
            }
        } else {
            const auto block = it.currentBlock();
            if (!block.isValid())
                continue;
            auto next = it;
            ++next;
            const bool nextParagraph = next != end && next.currentBlock().isValid();
            left = qMax(first, block.position());
            right = qMin(last, block.position() + block.length() - (nextParagraph ? 0 : 1));
        }
        if (left >= last)
            break;
        if (left >= right)
            continue;
        if (run.second != left)
            flush();
        if (run.first < 0)
            run.first = left;
        run.second = right;
    }
    flush();
}
}

void EditorSelection::remove()
{
    QList<Span> pieces;
    int caret = start();
    if (m_cellTable || (!hasFlow() && m_cursor.hasComplexSelection())) {
        const auto range = cellRange();
        if (!range.table)
            return;
        caret = range.table->cellAt(range.cells.top(), range.cells.left()).firstPosition();
        for (const auto &text : textRanges()) {
            if (text.hasSelection())
                pieces.append({text.selectionStart(), text.selectionEnd()});
        }
    } else {
        const auto *root = m_cursor.document()->rootFrame();
        appendRemovals(root->begin(), root->end(), start(), end(), pieces);
    }

    clearFlow();
    m_cursor.setPosition(caret);
    auto edit = m_cursor;
    for (auto it = pieces.crbegin(); it != pieces.crend(); ++it) {
        edit.setPosition(it->first);
        edit.setPosition(it->second, QTextCursor::KeepAnchor);
        edit.removeSelectedText();
    }
}
