#pragma once

#include <QByteArray>
#include <QStringView>
#include <QtEndian>

// Same mixed ANSI/Unicode pieces and mini-stream layout as the online editor's DOC fixture.
enum class LegacyDocLayout { Plain, PageAndSectionBreaks };

inline QByteArray legacyDocFixture(bool encrypted = false, bool cyclic = false, const QByteArray &picture = {},
                                   LegacyDocLayout layout = LegacyDocLayout::Plain, bool compressPunctuation = false)
{
    constexpr int sectorSize = 512;
    constexpr quint32 end = 0xfffffffe;
    constexpr quint32 free = 0xffffffff;
    const auto sector = [](int id) { return (id + 1) * sectorSize; };
    QByteArray data(sectorSize * (picture.isEmpty() ? 13 : 21), '\0');
    const auto u16 = [&](int at, quint16 value) { qToLittleEndian(value, data.data() + at); };
    const auto u32 = [&](int at, quint32 value) { qToLittleEndian(value, data.data() + at); };
    const auto wide = [&](int at, QStringView value) {
        for (qsizetype i = 0; i < value.size(); ++i)
            u16(at + 2 * i, value.at(i).unicode());
    };
    data.replace(0, 8, QByteArray("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8));
    u16(24, 0x3e);
    u16(26, 3);
    u16(28, 0xfffe);
    u16(30, 9);
    u16(32, 6);
    u32(44, 1);
    u32(48, 1);
    u32(56, 4096);
    u32(60, 2);
    u32(64, 1);
    u32(68, end);
    for (int at = 76; at < sectorSize; at += 4)
        u32(at, at == 76 ? 0 : free);
    const auto fat = sector(0);
    data.replace(fat, sectorSize, QByteArray(sectorSize, '\xff'));
    u32(fat, 0xfffffffd);
    for (int id = 1; id <= 3; ++id)
        u32(fat + id * 4, end);
    for (int id = 4; id <= 11; ++id)
        u32(fat + id * 4, id == 11 ? end : id + 1);
    if (!picture.isEmpty())
        for (int id = 12; id <= 19; ++id)
            u32(fat + id * 4, id == 19 ? end : id + 1);
    if (cyclic)
        u32(fat + 4 * 4, 4);
    const auto entry = [&](int index, QStringView name, int type, int start, int size) {
        const int at = sector(1) + index * 128;
        wide(at, name);
        u16(at + 64, (name.size() + 1) * 2);
        data[at + 66] = char(type);
        data[at + 67] = 1;
        for (const auto offset : {68, 72, 76})
            u32(at + offset, free);
        u32(at + 116, start);
        u32(at + 120, size);
        return at;
    };
    const bool paginated = layout == LegacyDocLayout::PageAndSectionBreaks;
    const auto root = entry(0, u"Root Entry", 5, 3, paginated ? 128 : 64);
    const auto wordEntry = entry(1, u"WordDocument", 2, 4, 4096);
    const auto tableEntry = entry(2, u"0Table", 2, 0, paginated ? 81 : 45);
    u32(root + 76, 1);
    u32(wordEntry + 68, 2);
    if (!picture.isEmpty()) {
        entry(3, u"Data", 2, 12, 4096);
        u32(tableEntry + 68, 3);
    }
    data.replace(sector(2), sectorSize, QByteArray(sectorSize, '\xff'));
    u32(sector(2), paginated ? 1 : end);
    if (paginated)
        u32(sector(2) + 4, end);

    const auto word = sector(4);
    u16(word, 0xa5ec);
    u16(word + 2, 0x00c1);
    u16(word + 10, encrypted ? 0x0100 : 0);
    u16(word + 32, 14);
    u16(word + 62, 22);
    u32(word + 64, 4096);
    const QStringView unicode = paginated ? QStringView(u"江西\f正文\f续写\r")
        : picture.isEmpty() ? QStringView(u"江西\u000b正文\r") : QStringView(u"江西\u000b正文\u0001\r");
    u32(word + 76, 3 + unicode.size());
    u16(word + 152, 93);
    const auto pairs = word + 154;
    u32(pairs + 12 * 8, 33);
    u32(pairs + 12 * 8 + 4, 12);
    u32(pairs + 33 * 8 + 4, 33);
    wide(word + 920, unicode);
    data.replace(word + 950, 3, "Hi\t");

    const auto table = sector(3);
    data[table] = 2;
    u32(table + 1, 28);
    u32(table + 9, 3);
    u32(table + 13, 3 + unicode.size());
    u32(table + 19, 0x40000000 | 950 * 2);
    u32(table + 27, 920);
    u32(table + 33, 920);
    u32(table + 37, 953);
    u32(table + 41, 2);
    if (paginated) {
        u32(pairs + 6 * 8, 45);
        u32(pairs + 6 * 8 + 4, 36);
        u32(table + 49, 6);
        u32(table + 53, 3 + unicode.size());
        u32(table + 59, free);
        u32(table + 71, free);
    }
    if (compressPunctuation) {
        u32(root + 120, sectorSize);
        u32(tableEntry + 120, sectorSize);
        for (int i = 0; i < 8; ++i)
            u32(sector(2) + i * 4, i == 7 ? end : i + 1);
        u32(pairs + 31 * 8, 96);
        u32(pairs + 31 * 8 + 4, 400);
        u16(table + 96 + 90, 2);
    }

    const auto chpx = word + 1024;
    u32(chpx, 920);
    u32(chpx + 4, 953);
    data[chpx + 8] = char(250);
    data[chpx + 500] = 3;
    u16(chpx + 501, 0x0835);
    data[chpx + 503] = 1;
    data[chpx + 511] = 1;
    if (!picture.isEmpty()) {
        data[chpx + 8] = char(248);
        data[chpx + 496] = 9;
        u16(chpx + 497, 0x0835);
        data[chpx + 499] = 1;
        u16(chpx + 500, 0x6a03);
        u32(chpx + 502, 0);

        const int pic = sector(12);
        const bool metafile = picture.startsWith(QByteArray("\x01\0\0\0", 4));
        const int imageHeader = metafile ? 16 + 34 : 17;
        u32(pic, 68 + 8 + 8 + imageHeader + picture.size());
        u16(pic + 4, 68);
        u16(pic + 6, 0x64);
        u16(pic + 28, 1440);
        u16(pic + 30, 720);
        u16(pic + 32, 1000);
        u16(pic + 34, 1000);
        u16(pic + 68, 15);
        u16(pic + 70, 0xf004);
        u16(pic + 76, metafile ? 0x3d40 : 0x6e00);
        u16(pic + 78, metafile ? 0xf01a : 0xf01e);
        u32(pic + 80, imageHeader + picture.size());
        if (metafile) {
            u32(pic + 100, picture.size());
            u32(pic + 128, picture.size());
            data[pic + 132] = char(0xfe);
        }
        data.replace(pic + 84 + imageHeader, picture.size(), picture);
    }
    return data;
}
