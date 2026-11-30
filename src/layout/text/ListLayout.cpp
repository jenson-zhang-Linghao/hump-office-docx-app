#include "layout/DocumentLayout.h"
#include "editor/qt/DocumentBlock.h"

#include <array>
#include <climits>

using namespace Qt::StringLiterals;

void DocumentLayout::setNumbering(const Numbering &numbering)
{
    m_numbering = numbering;
    m_pagesDirty = true;
    m_rebuildProjection = true;
}

void DocumentLayout::rebuildListLabels() const
{
    m_listLabels.clear();
    if (m_numbering.lists.isEmpty())
        return;
    QHash<int, std::array<std::optional<int>, 9>> counters;
    for (auto block = m_body.begin(); block.isValid(); block = block.next()) {
        const auto format = block.blockFormat();
        const NumberingReference reference{format.intProperty(DocumentBlock::NumberingId),
                                            format.intProperty(DocumentBlock::NumberingLevel)};
        if (reference.level < 0 || reference.level >= 9 || DocumentBlock::isProtected(block))
            continue;
        const auto *definition = m_numbering.level(reference);
        if (!definition || definition->format == u"none")
            continue;
        auto &values = counters[reference.id];
        auto &value = values.at(reference.level);
        value = value && *value < INT_MAX ? *value + 1 : definition->start;
        std::fill(values.begin() + reference.level + 1, values.end(), std::nullopt);
        auto label = definition->label;
        if (definition->format == u"bullet") {
            if (label.isEmpty() || (label.front().unicode() >= 0xf000 && label.front().unicode() <= 0xf0ff))
                label = u"•"_s;
        } else {
            if (label.isEmpty())
                label = u"%"_s + QString::number(reference.level + 1) + u'.';
            for (int i = 0; i <= reference.level; ++i) {
                const auto *level = m_numbering.level({reference.id, i});
                label.replace(u"%"_s + QString::number(i + 1),
                              numberingValue(values.at(i).value_or(level ? level->start : 1),
                                         level && !definition->legal ? QStringView(level->format) : u"decimal"));
            }
        }
        if (!label.isEmpty() && definition->suffix != u"nothing")
            label += QChar(0x00a0);
        if (!label.isEmpty())
            m_listLabels.insert(block.blockNumber(), label);
    }
}
