#pragma once

#include "model/style/Numbering.h"

#include <QHash>
#include <QTextFormat>
#include <optional>

enum class StyleKind { Paragraph, Character, Table, Numbering, Other };

struct StyleDefinition
{
    StyleKind kind = StyleKind::Other;
    QString name;
    QString basedOn;
    QString next;
    bool isDefault = false;
};

struct StyleSheet
{
    QHash<QString, StyleDefinition> definitions;
    QString defaultParagraph;
    QTextBlockFormat paragraphDefaults;
    QTextCharFormat runDefaults;
    std::optional<NumberingReference> numberingDefaults;
};
