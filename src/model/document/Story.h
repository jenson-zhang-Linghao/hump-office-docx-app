#pragma once

#include "model/block/Paragraph.h"

#include <memory>
#include <variant>

struct Table;

enum class StoryKind { Body, Header, Footer, Cell };
enum class ProtectedBlockKind { Unsupported, Table, SectionEnd };

struct ProtectedBlock
{
    Paragraph placeholder;
    std::shared_ptr<const Table> table;
    ProtectedBlockKind kind = ProtectedBlockKind::Unsupported;
};

using StoryBlock = std::variant<Paragraph, std::shared_ptr<const Table>, ProtectedBlock>;

struct Story
{
    StoryKind kind = StoryKind::Body;
    QString partName;
    QList<StoryBlock> blocks;
};
