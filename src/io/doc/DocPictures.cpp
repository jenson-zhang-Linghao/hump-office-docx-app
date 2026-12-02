#include "io/doc/DocPictures.h"

#include <QtMath>
#include <zlib.h>

namespace LegacyDoc {
using namespace Qt::StringLiterals;
namespace {

struct Record {
    quint16 type = 0;
    int instance = 0;
    Bytes data;
    qsizetype end = 0;
};

Record recordAt(Bytes bytes, qsizetype at)
{
    if (!bytes.has(at, 8))
        return {};
    const auto length = bytes.u32(at + 4);
    if (!bytes.has(at + 8, length))
        return {};
    return {bytes.u16(at + 2), bytes.u16(at) >> 4, bytes.slice(at + 8, length), at + 8 + length};
}

QByteArray inflateImage(Bytes source, quint32 length)
{
    if (!length || length > 64 * 1024 * 1024)
        return {};
    QByteArray buffer(length, Qt::Uninitialized);
    uLongf written = length;
    const auto result = uncompress(reinterpret_cast<Bytef *>(buffer.data()), &written,
                                   reinterpret_cast<const Bytef *>(source.view().data()), uLong(source.size()));
    return result == Z_OK && written == length ? buffer : QByteArray{};
}

InlinePicture imageFor(const Record &record)
{
    InlinePicture result;
    int offset = 0;
    switch (record.type) {
    case 0xf01d: case 0xf02a:
        result.extension = u"jpg"_s;
        offset = record.instance == 0x46b || record.instance == 0x6e3 ? 33 : 17;
        break;
    case 0xf01e:
        result.extension = u"png"_s;
        offset = record.instance == 0x6e1 ? 33 : 17;
        break;
    case 0xf029:
        result.extension = u"tif"_s;
        offset = record.instance == 0x6e5 ? 33 : 17;
        break;
    case 0xf01a: case 0xf01b: {
        const bool emf = record.type == 0xf01a;
        offset = record.instance == (emf ? 0x3d5 : 0x217) ? 32 : 16;
        if (!record.data.has(offset, 34))
            return {};
        const auto size = record.data.u32(offset);
        const auto stored = record.data.u32(offset + 28);
        if (!record.data.has(offset + 34, stored))
            return {};
        const auto image = record.data.slice(offset + 34, stored);
        const auto compression = record.data.u8(offset + 32);
        result.extension = emf ? u"emf"_s : u"wmf"_s;
        if (compression == 0xfe && size == stored)
            result.bytes = image.copy();
        else if (compression == 0)
            result.bytes = inflateImage(image, size);
        return result;
    }
    default: return {};
    }
    if (record.data.has(offset, 1))
        result.bytes = record.data.tail(offset).copy();
    return result;
}

}

InlinePicture readInlinePicture(Bytes data, Bytes word, qsizetype offset)
{
    if (!data.has(offset, 68))
        return {};
    const auto header = data.tail(offset);
    const auto length = header.u32(0);
    const auto mode = header.u16(6);
    if (header.u16(4) != 68 || length < 68 || !header.has(0, length) || (mode != 0x64 && mode != 0x66))
        return {};
    const auto bytes = header.slice(0, length);
    const auto start = mode == 0x66 && bytes.has(68, 1) ? 69 + bytes.u8(68) : 68;
    const auto shape = recordAt(bytes, start);
    if (shape.type != 0xf004)
        return {};
    for (auto at = shape.end; at < bytes.size();) {
        auto record = recordAt(bytes, at);
        if (!record.end)
            return {};
        at = record.end;
        if (record.type == 0xf007) {
            if (!record.data.has(0, 36))
                continue;
            auto blip = recordAt(record.data, 36 + record.data.u8(33));
            if (!blip.end)
                blip = recordAt(word, record.data.u32(28));
            record = blip;
        }
        auto image = imageFor(record);
        if (image.bytes.isEmpty())
            continue;
        const auto dimension = [bytes](int at) {
            const int scale = bytes.u16(at + 4);
            return qMax<qint64>(9525, qRound64(bytes.i16(at) * 635.0 * (scale ? scale / 1000.0 : 1.0)));
        };
        image.widthEmu = dimension(28);
        image.heightEmu = dimension(30);
        return image;
    }
    return {};
}

}
