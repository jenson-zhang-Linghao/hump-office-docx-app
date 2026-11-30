#pragma once

#include <QStringView>
#include <QTextFormat>

class QTextCursor;

enum class InlineLayout { None, Combine, TwoLines, Horizontal, FitWidth, Enclosed };

namespace InlineTypography {
constexpr int Kind = QTextFormat::UserProperty + 28;
constexpr int Option = QTextFormat::UserProperty + 29;
constexpr int Enlarged = QTextFormat::UserProperty + 30;
inline constexpr QStringView Shapes = u"○□△◇";

void insertProjected(QTextCursor &cursor, const QString &text, QTextCharFormat format, qreal maxWidth);
}
