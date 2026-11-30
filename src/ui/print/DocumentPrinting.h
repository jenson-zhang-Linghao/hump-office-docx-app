#pragma once

#include <QPageRanges>
#include <memory>
#include <optional>

class DocumentLayout;
class QIODevice;
class QPageLayout;
class QPainter;
class QPagedPaintDevice;
class QPrinter;
class QRectF;
class QSizeF;
class QString;

template<typename T> class QList;

class DocumentPrinting final
{
public:
    explicit DocumentPrinting(const DocumentLayout &layout);
    ~DocumentPrinting();

    int pageCount() const;
    QSizeF pageSize(int page) const;
    QPageLayout paperLayout(int page) const;
    void paintPage(QPainter &painter, int page, const QRectF &target) const;
    bool print(QPrinter &printer, int currentPage) const;
    bool writePdf(QIODevice &file, const QString &title, const QPageRanges &range = {}) const;
    static std::optional<QPageRanges> parsePageRanges(QString text, int pageCount);

private:
    QList<int> pageNumbers(const QPageRanges &range) const;
    bool writePages(QPagedPaintDevice &device, const QList<int> &pages, bool useDocumentPaper) const;

    std::unique_ptr<DocumentLayout> m_printProjection;
    const DocumentLayout &m_layout;
};
