#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"

#include <QCollator>
#include <QDate>
#include <QLocale>
#include <QTextDocumentFragment>
#include <QTextTable>
#include <algorithm>

namespace {

struct SortKey
{
    QString text;
    std::optional<double> value;
};

SortKey sortKey(QString text, SortType type)
{
    text = text.trimmed();
    SortKey key{text, std::nullopt};
    const QLocale locale;
    if (type == SortType::Number) {
        bool valid = false;
        auto number = locale.toDouble(text, &valid);
        if (!valid)
            number = QLocale::c().toDouble(text, &valid);
        if (valid && qIsFinite(number))
            key.value = number;
    } else if (type == SortType::Date) {
        auto date = QDate::fromString(text, Qt::ISODate);
        if (!date.isValid())
            date = locale.toDate(text, QLocale::ShortFormat);
        if (!date.isValid())
            date = locale.toDate(text, QLocale::LongFormat);
        if (date.isValid())
            key.value = date.toJulianDay();
    }
    return key;
}

struct Contents
{
    QTextCursor destination;
    QTextDocumentFragment fragment;
    QTextBlockFormat firstFormat;
    QTextCharFormat firstCharacter;

    explicit Contents(QTextCursor cursor)
        : destination(cursor), fragment(cursor)
    {
        cursor.setPosition(cursor.selectionStart());
        firstFormat = cursor.blockFormat();
        firstCharacter = cursor.block().charFormat();
    }

    void replaceWith(const Contents &source)
    {
        destination.removeSelectedText();
        const auto position = destination.position();
        if (!source.fragment.isEmpty())
            destination.insertFragment(source.fragment);
        QTextCursor start(destination.document());
        start.setPosition(position);
        start.setBlockFormat(source.firstFormat);
        start.setBlockCharFormat(source.firstCharacter);
    }
};

struct Row
{
    SortKey key;
    QList<Contents> entries;
};

}

bool PagedEditor::sortSelection(int column, SortType type, bool descending, bool keepHeader)
{
    finishComposition();
    QList<Row> rows;
    const auto *table = tableEditTarget().first;
    if (table) {
        const auto selection = m_selection.cellRange();
        if (m_selection.hasFlow() && selection.table != table)
            return false;
        const int first = selection.table == table ? selection.cells.top() : 0;
        const int last = selection.table == table ? selection.cells.bottom() : table->rows() - 1;
        if (column < 0 || column >= table->columns())
            return false;
        for (int row = first + (keepHeader ? 1 : 0); row <= last; ++row) {
            Row item;
            for (int col = 0; col < table->columns(); ++col) {
                const auto cell = table->cellAt(row, col);
                if (!cell.isValid() || cell.rowSpan() != 1 || cell.columnSpan() != 1)
                    return false;
                for (auto part = cell.begin(); !part.atEnd(); ++part) {
                    if (part.currentFrame() || DocumentBlock::isProtected(part.currentBlock()))
                        return false;
                }
                auto cursor = cell.firstCursorPosition();
                cursor.setPosition(cell.lastPosition(), QTextCursor::KeepAnchor);
                if (col == column)
                    item.key = sortKey(cursor.selectedText(), type);
                item.entries.emplaceBack(cursor);
            }
            rows.append(std::move(item));
        }
    } else {
        if (!hasSelection())
            return false;
        const int first = m_selection.start();
        const int end = m_selection.end();
        for (auto block = m_document.findBlock(first); block.isValid() && block.position() < end; block = block.next()) {
            QTextCursor cursor(block);
            if (DocumentBlock::isProtected(block) || DocumentBlock::endsSection(block) || cursor.currentTable()
                || block.blockFormat().boolProperty(DocumentBlock::TableSeparator))
                return false;
            if (keepHeader && block.position() <= first)
                continue;
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            Row row;
            row.key = sortKey(block.text(), type);
            row.entries.emplaceBack(cursor);
            rows.append(std::move(row));
        }
    }
    if (rows.size() < 2)
        return false;
    QList<int> order;
    for (int i = 0; i < rows.size(); ++i)
        order.append(i);
    const QCollator collator;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const auto &left = rows.at(a).key;
        const auto &right = rows.at(b).key;
        int comparison = 0;
        if (left.value.has_value() != right.value.has_value())
            return left.value.has_value();
        if (left.value && right.value)
            comparison = *left.value < *right.value ? -1 : *left.value > *right.value ? 1 : 0;
        else
            comparison = collator.compare(left.text, right.text);
        return descending ? comparison > 0 : comparison < 0;
    });
    m_cursor.beginEditBlock();
    for (int i = int(rows.size()) - 1; i >= 0; --i) {
        const int from = order.at(i);
        if (from == i)
            continue;
        auto &destination = rows[i].entries;
        for (int cell = int(destination.size()) - 1; cell >= 0; --cell)
            destination[cell].replaceWith(rows.at(from).entries.at(cell));
    }
    m_cursor.endEditBlock();
    m_selection.clearFlow();
    m_cursor.clearSelection();
    cursorChanged();
    return true;
}

int PagedEditor::sortingColumnCount() const
{
    const auto *table = tableEditTarget().first;
    return table ? table->columns() : 0;
}
