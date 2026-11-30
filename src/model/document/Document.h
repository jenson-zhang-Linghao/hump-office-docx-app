#pragma once

#include "model/document/PageSection.h"
#include "model/style/StyleSheet.h"

struct DocumentSettings
{
    qreal defaultTabStop = 48;
    int savedZoom = 0;
};

struct Document
{
    Story body;
    QList<PageSection> sections;
    StyleSheet styles;
    Numbering numbering;
    DocumentSettings settings;
};
