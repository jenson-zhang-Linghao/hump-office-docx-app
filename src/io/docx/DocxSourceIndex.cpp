#include "io/docx/DocxSourceIndex.h"

#include <QMultiHash>

namespace Docx {
namespace {

QPair<int, int> positionOf(const QDomElement &element)
{
    return {element.lineNumber(), element.columnNumber()};
}

void visitSources(QList<BlockSource> &blocks, QList<RunSource> &runs, QList<TableSource> &tables,
                  const auto &visit)
{
    for (auto &block : blocks)
        visit(block.element);
    for (auto &run : runs) {
        visit(run.element);
        visit(run.hyperlink);
    }
    for (auto &table : tables)
        visit(table.element);
}

QDomElement nextElement(const QDomElement &element, const QDomElement &body)
{
    if (const auto firstChild = element.firstChildElement(); !firstChild.isNull())
        return firstChild;
    for (auto node = element; node != body; node = node.parentNode().toElement()) {
        if (const auto next = node.nextSiblingElement(); !next.isNull())
            return next;
    }
    return {};
}

}

bool SourceIndex::detach(QList<BlockSource> &blocks, QList<RunSource> &runs, QList<TableSource> &tables)
{
    m_positions.clear();
    m_positions.reserve(blocks.size() + 2 * runs.size() + tables.size());
    bool valid = true;
    visitSources(blocks, runs, tables, [&](const QDomElement &element) {
        const auto position = positionOf(element);
        valid &= element.isNull() || (position.first > 0 && position.second >= 0);
        m_positions.append(position);
    });
    if (!valid) {
        m_positions.clear();
        return false;
    }
    visitSources(blocks, runs, tables, [](QDomElement &element) { element.clear(); });
    return true;
}

bool SourceIndex::restore(const QDomElement &body, QList<BlockSource> &blocks, QList<RunSource> &runs,
                          QList<TableSource> &tables) const
{
    if (body.isNull() || m_positions.size() != blocks.size() + 2 * runs.size() + tables.size())
        return false;
    QMultiHash<QPair<int, int>, QDomElement *> pending;
    qsizetype index = 0;
    visitSources(blocks, runs, tables, [&](QDomElement &element) {
        const auto position = m_positions.at(index++);
        if (position.first > 0)
            pending.insert(position, &element);
    });
    for (auto item = body.firstChildElement(); !item.isNull() && !pending.isEmpty(); item = nextElement(item, body)) {
        const auto position = positionOf(item);
        const auto matches = pending.equal_range(position);
        if (matches.first == matches.second)
            continue;
        for (auto match = matches.first; match != matches.second; ++match)
            *match.value() = item;
        pending.remove(position);
    }
    return pending.isEmpty();
}

}
