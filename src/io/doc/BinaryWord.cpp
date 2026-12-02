#include "io/doc/BinaryWord.h"
#include "io/doc/CompoundFile.h"

#include <array>
#include <limits>

namespace LegacyDoc {
using namespace Qt::StringLiterals;

Plc::Plc(Bytes data, qsizetype recordSize) : m_data(data), m_recordSize(recordSize)
{
    if (data.empty())
        return;
    if (data.size() < 4 || (data.size() - 4) % (4 + recordSize))
        throw Error{u".doc 位置表长度无效。"_s};
    m_count = (data.size() - 4) / (4 + recordSize);
}

quint32 Plc::position(qsizetype index) const { return m_data.u32(index * 4); }

Bytes Plc::record(qsizetype index) const
{
    return m_data.slice((m_count + 1) * 4 + index * m_recordSize, m_recordSize);
}

qsizetype Plc::find(quint32 value) const
{
    if (!m_count)
        return -1;
    const auto index = rangeIndex(m_count + 1, [this](auto i) { return position(i); }, value);
    return index < m_count ? index : -1;
}

Properties readProperties(Bytes data)
{
    constexpr qsizetype lengths[] = {1, 1, 2, 4, 2, 2, 0, 3};
    Properties result;
    for (qsizetype at = 0; data.has(at, 2);) {
        const auto code = data.u16(at);
        at += 2;
        auto size = lengths[code >> 13];
        if (size == 0 && code == 0xd608) {
            if (!data.has(at, 2))
                break;
            size = qsizetype(data.u16(at)) - 1;
            at += 2;
        } else if (size == 0) {
            if (!data.has(at, 1))
                break;
            size = data.u8(at++);
            if (code == 0xc615 && size == 255) {
                if (!data.has(at, 1))
                    break;
                const auto added = at + 1 + data.u8(at) * 4;
                if (!data.has(added, 1))
                    break;
                size = added + 1 + data.u8(added) * 3 - at;
            }
        }
        if (!data.has(at, size))
            break;
        result.append({code, data.slice(at, size)});
        at += size;
    }
    return result;
}

Bytes property(const Properties &properties, quint16 code)
{
    const auto result = std::find_if(properties.crbegin(), properties.crend(),
                                     [code](const Sprm &sprm) { return sprm.code == code; });
    return result == properties.crend() ? Bytes{} : result->operand;
}

int byteProperty(const Properties &properties, quint16 code, int fallback)
{
    const auto value = property(properties, code);
    return value.has(0, 1) ? value.u8(0) : fallback;
}

BinaryWord::BinaryWord(Bytes source)
{
    CompoundFile compound(source);
    if (compound.has(u"EncryptedPackage"_s))
        throw Error{u"暂不支持打开加密的 Word 文件。"_s};
    word = compound.stream(u"WordDocument"_s);
    if (word.isNull())
        throw Error{u"这个 OLE 文件不包含 Word 文档。"_s};
    const Bytes fib(word);
    const auto version = fib.u16(2);
    constexpr std::array<quint16, 5> versions{0x00c1, 0x00d9, 0x0101, 0x010c, 0x0112};
    if (fib.u16(0) != 0xa5ec || std::find(versions.begin(), versions.end(), version) == versions.end())
        throw Error{u"仅支持 Word 97–2003 二进制格式的 .doc 文件。"_s};
    const auto flags = fib.u16(10);
    if (flags & 0x8100)
        throw Error{u"暂不支持打开加密的 .doc 文件。"_s};
    m_table = compound.stream(flags & 0x0200 ? u"1Table"_s : u"0Table"_s);
    if (m_table.isNull())
        throw Error{u".doc 文件缺少 Word 表流。"_s};
    data = compound.stream(u"Data"_s);
    hasObjects = compound.hasPayload(u"ObjectPool"_s);

    const qsizetype longCountAt = 34 + fib.u16(32) * 2;
    const auto longCount = fib.u16(longCountAt);
    const auto longs = longCountAt + 2;
    m_pairs = longs + longCount * 4 + 2;
    m_pairCount = fib.u16(m_pairs - 2);
    if (longCount < 11 || m_pairCount <= PiecesTable || !fib.has(m_pairs, m_pairCount * 8))
        throw Error{u".doc 文件信息块不完整。"_s};
    qsizetype total = 0;
    for (const int index : {3, 4, 5, 7, 8, 9, 10}) {
        const auto length = fib.i32(longs + index * 4);
        if (length < 0 || length > word.size() - total)
            throw Error{u".doc 文本长度无效。"_s};
        total += length;
        switch (index) {
        case 3: bodyLength = length; break;
        case 4: footnoteLength = length; hasOtherStories |= length != 0; break;
        case 5: headerLength = length; break;
        default: hasOtherStories |= length != 0; break;
        }
    }
    readPieces(total + (total != bodyLength));
    m_characterPages = Plc(table(CharacterPages), 4);
    m_paragraphPages = Plc(table(ParagraphPages), 4);
}

Bytes BinaryWord::table(TableIndex index) const
{
    if (index >= m_pairCount)
        return {};
    const Bytes fib(word);
    const auto at = m_pairs + index * 8;
    const auto size = fib.u32(at + 4);
    return size ? Bytes(m_table).slice(fib.u32(at), size) : Bytes{};
}

Bytes BinaryWord::listLevels() const
{
    if (m_pairCount <= ListOverrides)
        return {};
    const Bytes fib(word);
    const auto at = m_pairs + ListsTable * 8;
    const auto offset = qsizetype(fib.u32(at)) + fib.u32(at + 4);
    const qsizetype end = fib.u32(m_pairs + ListOverrides * 8);
    return Bytes(m_table).slice(offset, (end >= offset ? end : m_table.size()) - offset);
}

void BinaryWord::readPieces(qsizetype expectedLength)
{
    const auto clx = table(PiecesTable);
    QList<Properties> groups;
    qsizetype at = 0;
    while (clx.has(at, 1) && clx.u8(at) == 1) {
        const auto size = clx.u16(at + 1);
        groups.append(readProperties(clx.slice(at + 3, size)));
        at += 3 + size;
    }
    if (!clx.has(at, 5) || clx.u8(at) != 2)
        throw Error{u".doc 文件缺少文本片段表。"_s};
    const Plc pieces(clx.slice(at + 5, clx.u32(at + 1)), 8);
    if (pieces.position(0) != 0 || pieces.position(pieces.count()) != expectedLength)
        throw Error{u".doc 文本片段表与文档长度不一致。"_s};
    text.reserve(expectedLength);
    m_pieces.reserve(pieces.count());
    for (qsizetype i = 0; i < pieces.count(); ++i) {
        const auto start = pieces.position(i);
        const auto end = pieces.position(i + 1);
        const auto record = pieces.record(i);
        const auto fc = record.u32(2);
        const bool compressed = fc & 0x40000000;
        const int width = compressed ? 1 : 2;
        const auto rawOffset = fc & 0x3fffffff;
        if ((compressed && (rawOffset & 1)) || end <= start || end > expectedLength)
            throw Error{u".doc 文本片段无效。"_s};
        const qsizetype offset = compressed ? rawOffset / 2 : rawOffset;
        const auto bytes = Bytes(word).slice(offset, qsizetype(end - start) * width);
        const auto prm = record.u16(6);
        m_pieces.append({start, end, offset, width, prm & 1 ? groups.value(prm >> 1) : Properties{}});
        text.append(decodeText(bytes, width));
    }
}

const BinaryWord::Piece &BinaryWord::pieceAt(qsizetype cp) const
{
    const auto index = rangeIndex(m_pieces.size(), [this](auto i) { return m_pieces.at(i).start; }, cp);
    if (index < 0 || cp >= m_pieces.at(index).end)
        throw Error{u".doc 文本位置无效。"_s};
    return m_pieces.at(index);
}

BinaryWord::Format BinaryWord::formatAt(const Plc &locations, quint32 offset, bool paragraph) const
{
    const auto index = locations.find(offset);
    if (index < 0)
        return {locations.count() && offset < locations.position(0) ? locations.position(0)
                 : std::numeric_limits<quint32>::max(), {}};
    const qsizetype pageOffset = qsizetype(locations.record(index).u32(0) & 0x003fffff) * 512;
    const auto page = Bytes(word).slice(pageOffset, 512);
    const auto count = page.u8(511);
    const qsizetype step = paragraph ? 13 : 1;
    const auto offsets = (count + 1) * 4;
    if (offsets + count * step > 511)
        throw Error{u".doc 格式页索引无效。"_s};
    const auto run = rangeIndex(count + 1, [&page](auto i) { return page.u32(i * 4); }, offset);
    if (run < 0 || run >= count)
        return {locations.position(index + 1), {}};
    qsizetype at = page.u8(offsets + run * step) * 2;
    Bytes bytes;
    if (at) {
        if (at < offsets + count * step)
            throw Error{u".doc 格式页记录无效。"_s};
        qsizetype size = page.u8(at++);
        if (paragraph)
            size = size ? size * 2 - 1 : page.u8(at++) * 2;
        bytes = page.slice(0, 511).slice(at, size);
    }
    return {page.u32((run + 1) * 4), bytes};
}

CharacterRun BinaryWord::characterAt(qsizetype cp) const
{
    const auto &piece = pieceAt(cp);
    const auto fc = quint32(piece.offset + (cp - piece.start) * piece.width);
    const auto run = formatAt(m_characterPages, fc, false);
    const auto key = run.bytes.view().data();
    auto entry = m_characterCache.constFind(key);
    if (entry == m_characterCache.cend())
        entry = m_characterCache.insert(key, readProperties(run.bytes));
    const auto length = (qint64(run.end) - fc + piece.width - 1) / piece.width;
    return {qMin(piece.end, cp + qMax<qsizetype>(1, length)), *entry + piece.properties};
}

ParagraphRun BinaryWord::paragraphAt(qsizetype cp) const
{
    const auto &piece = pieceAt(cp);
    const auto format = formatAt(m_paragraphPages, quint32(piece.offset + (cp - piece.start) * piece.width), true);
    const auto key = format.bytes.view().data();
    auto entry = m_paragraphCache.constFind(key);
    if (entry == m_paragraphCache.cend()) {
        ParagraphRun run;
        if (format.bytes.has(0, 2)) {
            run.style = format.bytes.u16(0);
            run.properties = readProperties(format.bytes.tail(2));
            for (const auto &item : std::as_const(run.properties)) {
                if (item.code == 0x6646 || item.code == 0x646b) {
                    const auto offset = item.operand.u32(0);
                    const Bytes stream(data);
                    run.properties = readProperties(stream.slice(qsizetype(offset) + 2, stream.u16(offset))) + run.properties;
                    break;
                }
            }
        }
        entry = m_paragraphCache.insert(key, std::move(run));
    }
    return {entry->style, entry->properties + piece.properties};
}

}
