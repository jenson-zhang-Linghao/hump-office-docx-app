#pragma once

#include <QHash>
#include <QTextFormat>

struct NumberingReference
{
    int id;
    int level = 0;

    bool operator==(const NumberingReference &) const = default;
};

struct NumberingLevel
{
    int start = 1;
    QString format = QStringLiteral("decimal");
    QString label;
    QString alignment;
    QString suffix;
    bool legal = false;
    int heading = 0;
    QTextBlockFormat paragraphFormat;
    QTextCharFormat runFormat;

    bool operator==(const NumberingLevel &) const = default;
};

struct Numbering
{
    QHash<int, QHash<int, NumberingLevel>> lists;
    QHash<int, QString> names;

    const NumberingLevel *level(NumberingReference reference) const
    {
        const auto list = lists.constFind(reference.id);
        if (list == lists.cend())
            return nullptr;
        const auto value = list->constFind(reference.level);
        return value == list->cend() ? nullptr : &value.value();
    }
};

QString numberingValue(int number, QStringView format);
