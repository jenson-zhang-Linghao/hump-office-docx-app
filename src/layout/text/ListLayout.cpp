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

QTextCharFormat DocumentLayout::listLabelFormat(const QTextBlock &block) const
{
    auto format = block.charFormat();
    const auto paragraph = block.blockFormat();
    if (const auto *level = m_numbering.level({paragraph.intProperty(DocumentBlock::NumberingId),
                                              paragraph.intProperty(DocumentBlock::NumberingLevel)}))
        format.merge(level->runFormat);
    return format;
}

void DocumentLayout::shiftListLabelBlockNumbers(int lastUnchangedBlock, int shift) const
{
    if (!shift || m_listLabels.isEmpty())
        return;
    QHash<int, QString> shifted;
    shifted.reserve(m_listLabels.size());
    for (auto item = m_listLabels.cbegin(); item != m_listLabels.cend(); ++item)
        shifted.insert(item.key() > lastUnchangedBlock ? item.key() + shift : item.key(), item.value());
    m_listLabels = std::move(shifted);
}

bool DocumentLayout::updateListLabelsAfterBreak(int firstBlock, bool split, bool renumber) const
{
    if (m_listLabels.isEmpty() && !renumber)
        return true;

    const int oldLast = firstBlock + (split ? 0 : 1);
    const int newLast = firstBlock + (split ? 1 : 0);
    QHash<int, QString> previous;
    previous.reserve(m_listLabels.size());
    for (auto item = m_listLabels.cbegin(); item != m_listLabels.cend(); ++item) {
        if (item.key() < firstBlock)
            previous.insert(item.key(), item.value());
        else if (item.key() > oldLast)
            previous.insert(item.key() + newLast - oldLast, item.value());
    }
    if (!renumber) {
        m_listLabels = std::move(previous);
        return true;
    }

    // Numbering can continue across sections. Update the labels whose counters
    // changed without remeasuring the text of their paragraphs.
    rebuildListLabels();
    QList<int> changed;
    for (auto item = previous.cbegin(); item != previous.cend(); ++item) {
        if (m_listLabels.value(item.key()) != item.value())
            changed.append(item.key());
    }
    for (auto item = m_listLabels.cbegin(); item != m_listLabels.cend(); ++item) {
        if ((item.key() < firstBlock || item.key() > newLast) && !previous.contains(item.key()))
            changed.append(item.key());
    }
    std::ranges::sort(changed);

    struct Label
    {
        LayoutGroup *group;
        PositionMapping *paragraph;
        QTextBlock source;
    };
    QList<Label> labels;
    labels.reserve(changed.size());
    for (const int number : changed) {
        const auto block = m_body.findBlockByNumber(number);
        if (!block.isValid())
            return false;
        auto &group = m_groups.at(&groupAtPosition(block.position()) - m_groups.data());
        const auto index = group.paragraphAt(block.position());
        if (index < 0 || !group.layout)
            return false;
        auto &mapping = *group.paragraphIndex.at(index);
        if (mapping.source != block.position() || mapping.table || !mapping.projectedBlock.isValid())
            return false;
        group.restorePictureFlow();
        const auto oldLabel = previous.value(number);
        if (mapping.insertions.size() < oldLabel.size()
            || !QStringView(mapping.projectedBlock.text()).sliced(mapping.projectedBlockOffset).startsWith(oldLabel))
            return false;
        labels.append({&group, &mapping, block});
    }

    QTextCursor transaction;
    LayoutGroup *active = nullptr;
    for (const auto &[group, mapping, block] : labels) {
        if (group != active) {
            if (active)
                transaction.endEditBlock();
            active = group;
            transaction = QTextCursor(group->layout.get());
            transaction.beginEditBlock();
            group->linesByPage.clear();
        }
        const auto oldLength = previous.value(block.blockNumber()).size();
        const auto label = m_listLabels.value(block.blockNumber());
        const int shift = int(label.size() - oldLength);
        const int start = mapping->projectedPosition();
        QTextCursor cursor(mapping->projectedBlock);
        cursor.setPosition(start);
        cursor.setPosition(start + int(oldLength), QTextCursor::KeepAnchor);
        if (label.isEmpty())
            cursor.removeSelectedText();
        else
            cursor.insertText(label, listLabelFormat(block));
        updateProjectedCellHeight(block, cursor);

        QList<PositionMapping::InsertedCharacter> insertions;
        insertions.reserve(mapping->insertions.size() + shift);
        for (int i = 0; i < label.size(); ++i)
            insertions.append({0, i});
        for (auto insertion = mapping->insertions.cbegin() + oldLength; insertion != mapping->insertions.cend(); ++insertion)
            insertions.append({insertion->source, insertion->projected + shift});
        mapping->insertions = std::move(insertions);
        if (!label.isEmpty()) {
            mapping->canPaintLines = false;
            group->canPaintLines = false;
        }
    }
    if (active)
        transaction.endEditBlock();
    return true;
}
