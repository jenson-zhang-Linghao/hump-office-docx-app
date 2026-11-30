#pragma once

#include <QColor>
#include <QString>
#include <QTextFormat>

enum class RevisionKind { Insertion, Deletion };

struct RevisionMark
{
    QString id;
    QString author;
    QString date;
    RevisionKind kind = RevisionKind::Insertion;

    bool operator==(const RevisionMark &) const = default;
    bool isValid() const { return !id.isEmpty(); }
    bool isDeletion() const { return isValid() && kind == RevisionKind::Deletion; }
    static constexpr int Property = QTextFormat::UserProperty + 43;
    static RevisionMark from(const QTextFormat &format);
};

Q_DECLARE_METATYPE(RevisionMark)

inline RevisionMark RevisionMark::from(const QTextFormat &format)
{
    return format.property(Property).value<RevisionMark>();
}

inline void displayRevision(QTextCharFormat &format)
{
    const auto mark = RevisionMark::from(format);
    if (!mark.isValid())
        return;
    format.setForeground(mark.isDeletion() ? QColor(166, 45, 53) : QColor(33, 108, 151));
    if (mark.isDeletion())
        format.setFontStrikeOut(true);
    else
        format.setFontUnderline(true);
}
