#include "ui/print/DocumentPrinting.h"
#include "layout/DocumentLayout.h"

#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPrinter>
#include <QRegularExpression>
#include <algorithm>

std::optional<QPageRanges> DocumentPrinting::parsePageRanges(QString text, int pageCount)
{
    using namespace Qt::StringLiterals;
    static const QRegularExpression item(uR"(^\s*([0-9]+)\s*(?:-\s*([0-9]+)\s*)?$)"_s);
    text = text.normalized(QString::NormalizationForm_KC);
    text.replace(u'、', u',').replace(u'–', u'-').replace(u'—', u'-');

    QPageRanges result;
    for (const auto part : QStringView(text).split(u',')) {
        const auto match = item.match(part.toString());
        if (!match.hasMatch())
            return std::nullopt;
        const int first = match.captured(1).toInt();
        const int last = match.capturedLength(2) == 0 ? first : match.captured(2).toInt();
        if (first < 1 || last < first || last > pageCount)
            return std::nullopt;
        result.addRange(first, last);
    }
    return result;
}

DocumentPrinting::DocumentPrinting(const DocumentLayout &layout)
    : m_printProjection(layout.printProjection()), m_layout(m_printProjection ? *m_printProjection : layout)
{
}

DocumentPrinting::~DocumentPrinting() = default;

int DocumentPrinting::pageCount() const
{
    return int(m_layout.pages().size());
}

QSizeF DocumentPrinting::pageSize(int page) const
{
    const auto &pages = m_layout.pages();
    return page >= 1 && page <= pages.size() ? pages.at(page - 1).paper : QSizeF();
}

QPageLayout DocumentPrinting::paperLayout(int page) const
{
    // Word page dimensions are expressed in 96-DPI document pixels.
    const QSizeF points = pageSize(page) * (72.0 / 96.0);
    const bool landscape = points.width() > points.height();
    const QPageSize paper(landscape ? points.transposed() : points, QPageSize::Point, {}, QPageSize::ExactMatch);
    return {paper, landscape ? QPageLayout::Landscape : QPageLayout::Portrait, {}, QPageLayout::Point};
}

void DocumentPrinting::paintPage(QPainter &painter, int page, const QRectF &target) const
{
    const QSizeF paper = pageSize(page);
    if (paper.isEmpty() || target.isEmpty())
        return;
    const qreal scale = qMin(target.width() / paper.width(), target.height() / paper.height());
    const QPointF origin = target.center() - QPointF(paper.width(), paper.height()) * (scale / 2);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.translate(origin);
    painter.scale(scale, scale);
    m_layout.drawPrintedPage(painter, page - 1);
    painter.restore();
}

bool DocumentPrinting::print(QPrinter &printer, int currentPage) const
{
    if (!printer.isValid())
        return false;

    QList<int> pages;
    if (printer.printRange() == QPrinter::CurrentPage) {
        if (currentPage >= 1 && currentPage <= pageCount())
            pages.append(currentPage);
    } else {
        pages = pageNumbers(printer.pageRanges());
    }
    if (pages.isEmpty())
        return false;
    if (printer.pageOrder() == QPrinter::LastPageFirst)
        std::ranges::reverse(pages);
    if (!printer.supportsMultipleCopies() && printer.copyCount() > 1) {
        const auto originals = pages;
        const int copies = printer.copyCount();
        pages.clear();
        if (printer.collateCopies()) {
            for (int copy = 0; copy < copies; ++copy)
                pages.append(originals);
        } else {
            for (const int page : originals)
                for (int copy = 0; copy < copies; ++copy)
                    pages.append(page);
        }
        printer.setCopyCount(1);
    }
    printer.setFullPage(true);
    return writePages(printer, pages, false) && printer.printerState() != QPrinter::Error
        && printer.printerState() != QPrinter::Aborted;
}

bool DocumentPrinting::writePdf(QIODevice &file, const QString &title, const QPageRanges &range) const
{
    QPdfWriter pdf(&file);
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HumpWord"));
    pdf.setResolution(300);
    return writePages(pdf, pageNumbers(range), true);
}

QList<int> DocumentPrinting::pageNumbers(const QPageRanges &range) const
{
    QList<int> pages;
    const int total = pageCount();
    for (int page = 1; page <= total; ++page) {
        if (range.isEmpty() || range.contains(page))
            pages.append(page);
    }
    return pages;
}

bool DocumentPrinting::writePages(QPagedPaintDevice &device, const QList<int> &pages, bool useDocumentPaper) const
{
    const auto setPaper = [&](int page) {
        auto layout = paperLayout(page);
        layout.setMode(QPageLayout::FullPageMode);
        return device.setPageLayout(layout);
    };
    if (pages.isEmpty() || (useDocumentPaper && !setPaper(pages.first())))
        return false;
    QPainter painter;
    if (!painter.begin(&device))
        return false;
    for (qsizetype i = 0; i < pages.size(); ++i) {
        const int page = pages.at(i);
        if (i > 0) {
            if (useDocumentPaper && pageSize(page) != pageSize(pages.at(i - 1)) && !setPaper(page))
                return false;
            if (!device.newPage())
                return false;
        }
        paintPage(painter, page, QRectF(device.pageLayout().fullRectPixels(device.logicalDpiX())));
    }
    return painter.end();
}
