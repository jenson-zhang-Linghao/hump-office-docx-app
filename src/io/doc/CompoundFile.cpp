#include "io/doc/CompoundFile.h"

#include <QSet>
#include <cstring>

namespace LegacyDoc {
using namespace Qt::StringLiterals;
namespace {

constexpr quint32 Free = 0xffffffff;
constexpr quint32 End = 0xfffffffe;
constexpr qsizetype DirectoryEntrySize = 128;
constexpr qsizetype MiniSectorSize = 64;
constexpr qsizetype MiniCutoff = 4096;

}

bool isCompoundFile(QByteArrayView data)
{
    constexpr QByteArrayView signature("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8);
    return data.startsWith(signature);
}

QString decodeText(Bytes bytes, int width)
{
    // Compressed Word text uses Latin-1 with the specified Windows-1252 substitutions.
    constexpr char16_t substitutions[] = {
        0x80, 0x81, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
        0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8d, 0x8e, 0x8f,
        0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
        0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x9d, 0x9e, 0x0178
    };
    QString text(bytes.size() / width, Qt::Uninitialized);
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (width == 2) {
            text[i] = QChar(bytes.u16(i * 2));
        } else {
            const auto byte = bytes.u8(i);
            text[i] = QChar(byte >= 0x80 && byte <= 0x9f ? substitutions[byte - 0x80] : char16_t(byte));
        }
    }
    return text;
}

CompoundFile::CompoundFile(Bytes data) : m_data(data)
{
    if (data.size() < 512 || !isCompoundFile(data.view()))
        throw Error{u"不是有效的 OLE 复合文件。"_s};
    const int version = data.u16(26);
    const int shift = data.u16(30);
    if (!((version == 3 && shift == 9) || (version == 4 && shift == 12))
        || data.u16(28) != 0xfffe || data.u16(32) != 6 || data.u32(56) != MiniCutoff)
        throw Error{u"OLE 复合文件头无效或格式不受支持。"_s};
    m_sectorSize = qsizetype(1) << shift;
    m_sectorCount = data.size() / m_sectorSize - 1;
    const auto words = m_sectorSize / 4;
    const auto fatCount = data.u32(44);
    const auto difatCount = data.u32(72);
    if (!fatCount || fatCount > m_sectorCount || difatCount > m_sectorCount || fatCount * words < m_sectorCount)
        throw Error{u"OLE 扇区分配表无效。"_s};
    QSet<quint32> seen;
    QList<quint32> fatSectors;
    const auto addFatSector = [&](quint32 id) {
        if (id == Free)
            return;
        if (id >= m_sectorCount || seen.contains(id) || fatSectors.size() >= fatCount)
            throw Error{u"OLE 扇区分配表无效。"_s};
        seen.insert(id);
        fatSectors.append(id);
    };
    for (qsizetype at = 76; at < 512; at += 4)
        addFatSector(data.u32(at));
    quint32 next = data.u32(68);
    QSet<quint32> difat;
    for (quint32 i = 0; i < difatCount; ++i) {
        if (difat.contains(next))
            throw Error{u"OLE 双重分配表存在循环。"_s};
        difat.insert(next);
        const auto block = sector(next);
        for (qsizetype at = 0; at < m_sectorSize - 4; at += 4)
            addFatSector(block.u32(at));
        next = block.u32(m_sectorSize - 4);
    }
    if (fatSectors.size() != fatCount || (difatCount && next != End))
        throw Error{u"OLE 扇区分配表不完整。"_s};
    m_fat.reserve(m_sectorCount);
    for (const auto id : fatSectors) {
        const auto block = sector(id);
        for (qsizetype at = 0; at < m_sectorSize && m_fat.size() < m_sectorCount; at += 4)
            m_fat.append(block.u32(at));
    }
    m_miniFatStart = data.u32(60);
    m_miniFatCount = data.u32(64);
    const auto directory = readRegular(data.u32(48), version == 4
        ? std::optional<quint64>(quint64(data.u32(40)) * m_sectorSize) : std::nullopt);
    readDirectory(directory, version);
}

void CompoundFile::readDirectory(Bytes directory, int version)
{
    const auto record = [&](quint32 id) {
        return directory.slice(qsizetype(id) * DirectoryEntrySize, DirectoryEntrySize);
    };
    const auto stream = [version](Bytes entry) {
        return Entry{entry.u32(116), version == 4
            ? (quint64(entry.u32(124)) << 32) | entry.u32(120) : entry.u32(120), entry.u8(66), entry.u32(76)};
    };
    const auto root = record(0);
    m_root = stream(root);
    if (m_root.type != 5)
        throw Error{u"OLE 根目录无效。"_s};
    QList<quint32> pending{root.u32(76)};
    QSet<quint32> visited{0};
    while (!pending.isEmpty()) {
        const auto id = pending.takeLast();
        if (id == Free)
            continue;
        if (visited.contains(id))
            throw Error{u"OLE 目录存在循环。"_s};
        visited.insert(id);
        const auto entry = record(id);
        const auto length = entry.u16(64);
        const auto info = stream(entry);
        if (length < 2 || length > 64 || length % 2 || entry.u16(length - 2) != 0
            || (info.type != 1 && info.type != 2))
            throw Error{u"OLE 目录项无效。"_s};
        const auto name = decodeText(entry.slice(0, length - 2)).toUpper();
        if (m_entries.contains(name))
            throw Error{u"OLE 目录包含重复的名称。"_s};
        m_entries.insert(name, info);
        pending.append(entry.u32(68));
        pending.append(entry.u32(72));
    }
}

bool CompoundFile::has(const QString &name) const
{
    return m_entries.contains(name.toUpper());
}

bool CompoundFile::hasPayload(const QString &name) const
{
    const auto entry = m_entries.value(name.toUpper());
    return entry.type == 1 ? entry.child != Free : entry.type == 2 && entry.size != 0;
}

QByteArray CompoundFile::stream(const QString &name)
{
    const auto entry = m_entries.value(name.toUpper());
    if (entry.type != 2)
        return {};
    if (!entry.size)
        return QByteArray("", 0);
    if (entry.size >= MiniCutoff)
        return readRegular(entry.first, entry.size);
    if (m_miniStream.isNull()) {
        const auto allocation = readRegular(m_miniFatStart, quint64(m_miniFatCount) * m_sectorSize);
        m_miniStream = readRegular(m_root.first, m_root.size);
        const auto entries = qMin(allocation.size() / 4, m_miniStream.size() / MiniSectorSize);
        m_miniFat.reserve(entries);
        for (qsizetype i = 0; i < entries; ++i)
            m_miniFat.append(Bytes(allocation).u32(i * 4));
    }
    const auto bytes = qsizetype(entry.size);
    const auto blocks = chain(entry.first, m_miniFat, (bytes + MiniSectorSize - 1) / MiniSectorSize);
    QByteArray output(bytes, Qt::Uninitialized);
    qsizetype at = 0;
    for (const auto id : blocks) {
        const auto length = qMin(MiniSectorSize, bytes - at);
        std::memcpy(output.data() + at, m_miniStream.constData() + qsizetype(id) * MiniSectorSize, length);
        at += length;
    }
    return output;
}

Bytes CompoundFile::sector(quint32 index) const
{
    if (index >= m_sectorCount)
        throw Error{u"OLE 扇区索引超出文件范围。"_s};
    return m_data.slice((qsizetype(index) + 1) * m_sectorSize, m_sectorSize);
}

QList<quint32> CompoundFile::chain(quint32 start, const QList<quint32> &fat, qsizetype expected)
{
    if (expected > fat.size())
        throw Error{u"OLE 数据流长度超出文件范围。"_s};
    QList<quint32> result;
    QSet<quint32> seen;
    for (auto id = start; id != End; id = fat.at(id)) {
        if (id >= fat.size() || seen.contains(id) || result.size() == expected)
            throw Error{u"OLE 扇区链无效或存在循环。"_s};
        seen.insert(id);
        result.append(id);
    }
    if (expected >= 0 && result.size() != expected)
        throw Error{u"OLE 数据流不完整。"_s};
    return result;
}

QByteArray CompoundFile::readRegular(quint32 start, std::optional<quint64> bytes) const
{
    if (bytes && *bytes > quint64(m_data.size()))
        throw Error{u"OLE 数据流长度超出文件范围。"_s};
    if (bytes && !*bytes)
        return QByteArray("", 0);
    const auto blocks = chain(start, m_fat, bytes ? (qsizetype(*bytes) + m_sectorSize - 1) / m_sectorSize : -1);
    QByteArray output(bytes ? qsizetype(*bytes) : blocks.size() * m_sectorSize, Qt::Uninitialized);
    qsizetype at = 0;
    for (const auto id : blocks) {
        const auto length = qMin(m_sectorSize, output.size() - at);
        std::memcpy(output.data() + at, sector(id).view().data(), length);
        at += length;
    }
    return output;
}

}
