#include "model/style/Numbering.h"

using namespace Qt::StringLiterals;

QString numberingValue(int number, QStringView format)
{
    if ((format == u"lowerLetter" || format == u"upperLetter") && number > 0) {
        QString text;
        const auto first = format == u"lowerLetter" ? u'a' : u'A';
        for (int n = number - 1; n >= 0; n = n / 26 - 1)
            text.prepend(QChar(first + n % 26));
        return text;
    }
    if ((format == u"upperRoman" || format == u"lowerRoman") && number > 0 && number < 4000) {
        constexpr std::pair<int, QStringView> roman[] = {
            {1000, u"M"}, {900, u"CM"}, {500, u"D"}, {400, u"CD"}, {100, u"C"}, {90, u"XC"},
            {50, u"L"}, {40, u"XL"}, {10, u"X"}, {9, u"IX"}, {5, u"V"}, {4, u"IV"}, {1, u"I"},
        };
        QString text;
        for (const auto &[value, label] : roman) {
            while (number >= value) {
                number -= value;
                text.append(label);
            }
        }
        return format == u"lowerRoman" ? text.toLower() : text;
    }
    if (format == u"decimalEnclosedCircle" && number > 0 && number <= 20)
        return QString(QChar(char16_t(0x2460 + number - 1)));
    if (format == u"chineseCounting" && number >= 0 && number < 10000) {
        constexpr QStringView digits = u"零一二三四五六七八九";
        constexpr QStringView units = u" 十百千";
        if (!number)
            return digits.left(1).toString();
        QString result;
        bool gap = false;
        for (int i = 3, divisor = 1000; divisor > 0; --i, divisor /= 10) {
            const int digit = (number / divisor) % 10;
            if (!digit) {
                gap = !result.isEmpty();
                continue;
            }
            if (gap)
                result += digits.front();
            if (digit != 1 || i != 1 || !result.isEmpty())
                result += digits.at(digit);
            if (i > 0)
                result += units.at(i);
            gap = false;
        }
        return result;
    }
    if (format == u"decimalZero" && number >= 0 && number < 10)
        return u"0"_s + QString::number(number);
    return QString::number(number);
}
