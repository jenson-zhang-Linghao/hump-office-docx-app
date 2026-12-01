#pragma once

#include "model/document/PageSection.h"
#include "model/reference/References.h"
#include "model/style/StyleSheet.h"

struct DocumentSettings
{
    qreal defaultTabStop = 48;
    bool useDefaultWordFontMetrics = false;
    int savedZoom = 0;
    bool trackingRevisions = false;
    CitationStyle citationStyle = CitationStyle::APA;
};

struct Document
{
    Story body;
    QList<PageSection> sections;
    StyleSheet styles;
    Numbering numbering;
    DocumentSettings settings;
};
