#include "model/style/GalleryStyles.h"
#include "editor/qt/DocumentBlock.h"

QTextBlockFormat GalleryStyle::paragraphFormat() const
{
    QTextBlockFormat format;
    if (heading || id == u"TOCHeading") {
        format.setHeadingLevel(heading);
        format.setTopMargin(16);
        format.setBottomMargin(8);
        format.setProperty(DocumentBlock::KeepLines, true);
    } else if (id == u"Title" || id == u"Subtitle") {
        format.setBottomMargin(id == u"Title" ? 8 : 160.0 / 15);
    } else if (id == u"NoSpacing") {
        format.setTopMargin(0);
        format.setBottomMargin(0);
        format.setLineHeight(100, QTextBlockFormat::ProportionalHeight);
    } else if (id == u"Quote" || id == u"IntenseQuote") {
        const bool intense = id == u"IntenseQuote";
        format.setTopMargin(intense ? 16 : 160.0 / 15);
        format.setBottomMargin(format.topMargin());
        format.setAlignment(Qt::AlignHCenter);
        if (intense) {
            format.setLeftMargin(36);
            format.setRightMargin(36);
        }
    } else if (id == u"ListParagraph") {
        format.setLeftMargin(48);
        format.setProperty(DocumentBlock::ContextualSpacing, true);
    }
    return format;
}

QTextCharFormat GalleryStyle::textFormat() const
{
    QTextCharFormat format;
    if (points)
        format.setFontPointSize(points);
    if (ink)
        format.setForeground(QColor::fromRgba(ink));
    if (bold || id == u"Normal")
        format.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    if (italic)
        format.setFontItalic(true);
    if (smallCaps)
        format.setFontCapitalization(QFont::SmallCaps);
    return format;
}
