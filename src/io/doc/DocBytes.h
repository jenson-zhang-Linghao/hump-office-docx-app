#pragma once

#include <QByteArrayView>
#include <QString>
#include <QtEndian>
#include <algorithm>

namespace LegacyDoc {

struct Error { QString message; };

class Bytes
{
public:
    Bytes() = default;
    Bytes(QByteArrayView view) : m_view(view) {}
    Bytes(const QByteArray &data) : m_view(data) {}
    qsizetype size() const { return m_view.size(); }
    bool empty() const { return m_view.isEmpty(); }
    QByteArrayView view() const { return m_view; }
    bool has(qsizetype at, qsizetype length) const
    {
        return at >= 0 && length >= 0 && at <= size() && length <= size() - at;
    }
    Bytes slice(qsizetype at, qsizetype length) const
    {
        if (!has(at, length))
            throw Error{QStringLiteral(".doc 数据记录超出文件范围。")};
        return m_view.sliced(at, length);
    }
    Bytes tail(qsizetype at) const { return slice(at, at < 0 ? 0 : size() - at); }
    quint8 u8(qsizetype at) const { return quint8(slice(at, 1).view().front()); }
    quint16 u16(qsizetype at) const { return qFromLittleEndian<quint16>(slice(at, 2).view().data()); }
    qint16 i16(qsizetype at) const { return qint16(u16(at)); }
    quint32 u32(qsizetype at) const { return qFromLittleEndian<quint32>(slice(at, 4).view().data()); }
    qint32 i32(qsizetype at) const { return qint32(u32(at)); }
    QByteArray copy() const { return m_view.toByteArray(); }

private:
    QByteArrayView m_view;
};

QString decodeText(Bytes bytes, int width = 2);

template<class At>
qsizetype rangeIndex(qsizetype size, At at, qint64 value)
{
    qsizetype low = 0;
    qsizetype high = size;
    while (low < high) {
        const auto mid = low + (high - low) / 2;
        if (at(mid) <= value)
            low = mid + 1;
        else
            high = mid;
    }
    return low - 1;
}

}
