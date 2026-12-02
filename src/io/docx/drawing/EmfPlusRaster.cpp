#include "io/docx/drawing/EmfPlusRaster.h"

#include <QGlyphRun>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QtEndian>
#include <array>
#include <bit>
#include <optional>
#include <variant>

namespace Docx {
namespace {

constexpr qsizetype EmfHeaderSize = 88;
constexpr quint32 EmfComment = 70;
constexpr quint32 EmfEndOfFile = 14;
constexpr quint16 EmfPlusHeader = 0x4001;
constexpr quint16 EmfPlusEndOfFile = 0x4002;
constexpr quint16 EmfPlusObject = 0x4008;
constexpr quint16 SolidColor = 0x8000;
constexpr quint16 Compressed = 0x4000;

// Callers validate variable-length arrays before indexing into a record.
class Record
{
public:
    explicit Record(QByteArrayView bytes) : m_bytes(bytes) {}

    qsizetype size() const { return m_bytes.size(); }
    bool has(quint64 at, quint64 length) const
    {
        return at <= quint64(size()) && length <= quint64(size()) - at;
    }
    QByteArrayView data(qsizetype at, qsizetype length) const { return m_bytes.sliced(at, length); }
    quint8 u8(qsizetype at) const { return quint8(m_bytes.at(at)); }
    quint16 u16(qsizetype at) const { return qFromLittleEndian<quint16>(m_bytes.data() + at); }
    quint32 u32(qsizetype at) const { return qFromLittleEndian<quint32>(m_bytes.data() + at); }
    qint32 i32(qsizetype at) const { return qFromLittleEndian<qint32>(m_bytes.data() + at); }
    qreal real(qsizetype at) const
    {
        const auto value = std::bit_cast<float>(u32(at));
        return qIsFinite(value) && qAbs(value) <= 1e7 ? value : 0;
    }
    QColor color(qsizetype at) const { return QColor::fromRgba(u32(at)); }
    QPointF point(qsizetype at, bool compressed = false) const
    {
        if (compressed)
            return QPointF(qint16(u16(at)), qint16(u16(at + 2)));
        return QPointF(real(at), real(at + 4));
    }
    QRectF rect(qsizetype at, bool compressed = false) const
    {
        const auto origin = point(at, compressed);
        const auto extent = point(at + (compressed ? 4 : 8), compressed);
        return QRectF(origin, QSizeF(extent.x(), extent.y()));
    }
    QTransform matrix(qsizetype at) const
    {
        return QTransform(real(at), real(at + 4), real(at + 8), real(at + 12), real(at + 16), real(at + 20));
    }
    QString text(qsizetype at, quint32 count) const
    {
        QString result(count, Qt::Uninitialized);
        for (quint32 i = 0; i < count; ++i)
            result[i] = QChar(u16(at + 2 * i));
        return result;
    }

private:
    QByteArrayView m_bytes;
};

std::optional<QPainterPath> readPath(const Record &record)
{
    if (!record.has(0, 12))
        return {};
    const auto count = record.u32(4);
    const auto flags = record.u32(8);
    const bool compressed = flags & Compressed;
    const int stride = compressed ? 4 : 8;
    if ((flags & 0x1800) || !record.has(12, quint64(count) * (stride + 1)))
        return {};
    const qsizetype types = 12 + qsizetype(count) * stride;
    const auto point = [&](quint32 index) { return record.point(12 + qsizetype(index) * stride, compressed); };
    QPainterPath path;
    for (quint32 i = 0; i < count; ++i) {
        switch (record.u8(types + i) & 7) {
        case 0:
            path.moveTo(point(i));
            break;
        case 1:
            path.lineTo(point(i));
            break;
        case 3:
            if (i + 2 >= count)
                return {};
            path.cubicTo(point(i), point(i + 1), point(i + 2));
            i += 2;
            break;
        default:
            return {};
        }
        if (record.u8(types + i) & 0x80)
            path.closeSubpath();
    }
    return path;
}

QGradient::Spread spread(quint32 wrap)
{
    if (wrap == 4)
        return QGradient::PadSpread;
    return wrap == 0 ? QGradient::RepeatSpread : QGradient::ReflectSpread;
}

bool setPresetColors(QGradient &gradient, const Record &record, qsizetype offset)
{
    if (!record.has(offset, 4))
        return false;
    const auto count = record.u32(offset);
    offset += 4;
    if (!record.has(offset, 8ull * count))
        return false;
    QGradientStops stops;
    for (quint32 i = 0; i < count; ++i) {
        const auto position = qBound(0.0, record.real(offset + 4 * qsizetype(i)), 1.0);
        stops.append({position, record.color(offset + 4 * (qsizetype(count) + i))});
    }
    if (!stops.isEmpty())
        gradient.setStops(stops);
    return true;
}

std::optional<QBrush> linearBrush(const Record &record)
{
    if (!record.has(8, 40))
        return {};
    const auto flags = record.u32(8);
    const auto span = record.rect(16);
    QLinearGradient gradient(span.topLeft(), span.topRight());
    gradient.setSpread(spread(record.u32(12)));
    gradient.setColorAt(0, record.color(32));
    gradient.setColorAt(1, record.color(36));
    qsizetype offset = 48;
    QTransform matrix;
    if (flags & 2) {
        if (!record.has(offset, 24))
            return {};
        matrix = record.matrix(offset);
        offset += 24;
    }
    if ((flags & 4) && !setPresetColors(gradient, record, offset))
        return {};
    QBrush brush(gradient);
    brush.setTransform(matrix);
    return brush;
}

std::optional<QBrush> pathBrush(const Record &record)
{
    if (!record.has(8, 24))
        return {};
    const auto flags = record.u32(8);
    const auto count = record.u32(28);
    qsizetype offset = 32 + 4 * qsizetype(count);
    if (!record.has(32, 4ull * count + 4) || count == 0)
        return {};
    // Convert the outline and center into Qt's radial-gradient coordinates.
    QRectF bounds;
    const auto pointCount = record.u32(offset);
    offset += 4;
    if (flags & 1) {
        if (!record.has(offset, pointCount))
            return {};
        const auto boundary = readPath(Record(record.data(offset, pointCount)));
        if (!boundary)
            return {};
        bounds = boundary->boundingRect();
        offset += pointCount;
    } else {
        if (!record.has(offset, 8ull * pointCount) || pointCount == 0)
            return {};
        QPainterPath boundary(record.point(offset));
        for (quint32 i = 1; i < pointCount; ++i)
            boundary.lineTo(record.point(offset + 8 * qsizetype(i)));
        bounds = boundary.boundingRect();
        offset += 8 * qsizetype(pointCount);
    }
    const auto radius = qMax(bounds.width(), bounds.height()) / 2;
    if (radius <= 0)
        return QBrush(record.color(16));
    QRadialGradient gradient(record.point(20), radius);
    gradient.setColorAt(0, record.color(16));
    gradient.setColorAt(1, record.color(32));
    QTransform matrix;
    if (flags & 2) {
        if (!record.has(offset, 24))
            return {};
        matrix = record.matrix(offset);
        offset += 24;
    }
    if ((flags & 4) && !setPresetColors(gradient, record, offset))
        return {};
    QBrush brush(gradient);
    brush.setTransform(matrix);
    return brush;
}

std::optional<QBrush> readBrush(const Record &record)
{
    if (!record.has(0, 12))
        return {};
    switch (record.u32(4)) {
    case 0: return QBrush(record.color(8));
    case 3: return pathBrush(record);
    case 4: return linearBrush(record);
    default: return {};
    }
}

struct LineCap
{
    QPainterPath path;
    qreal scale = 1;
};

struct Pen
{
    QPen stroke;
    std::optional<LineCap> start;
    std::optional<LineCap> end;
};

std::optional<LineCap> readCap(const Record &record, qsizetype &offset)
{
    if (!record.has(offset, 4))
        return {};
    const auto size = record.u32(offset);
    offset += 4;
    if (!record.has(offset, size) || size < 60)
        return {};
    const Record cap(record.data(offset, size));
    offset += size;
    if (cap.u32(4) != 0 || cap.u32(8) != 1 || !cap.has(60, cap.u32(56)))
        return {};
    auto path = readPath(Record(cap.data(60, cap.u32(56))));
    if (!path)
        return {};
    return LineCap{std::move(*path), cap.real(36)};
}

std::optional<Pen> readPen(const Record &record)
{
    if (!record.has(0, 20))
        return {};
    const auto flags = record.u32(8);
    if (flags & ~0x19ffu)
        return {};
    qsizetype offset = 20;
    Qt::PenCapStyle cap = Qt::FlatCap;
    Qt::PenJoinStyle join = Qt::MiterJoin;
    Qt::PenStyle style = Qt::SolidLine;
    qreal miter = 10;
    qreal dashOffset = 0;
    if (flags & 1)
        offset += 24;
    for (quint32 flag = 2; flag <= 0x80; flag <<= 1) {
        if (!(flags & flag))
            continue;
        if (!record.has(offset, 4))
            return {};
        const auto value = record.u32(offset);
        switch (flag) {
        case 2: cap = value == 2 ? Qt::RoundCap : value == 1 ? Qt::SquareCap : Qt::FlatCap; break;
        case 8: join = value == 2 ? Qt::RoundJoin : value == 1 ? Qt::BevelJoin : Qt::MiterJoin; break;
        case 0x10: miter = record.real(offset); break;
        case 0x20:
            if (value >= 1 && value <= 4)
                style = Qt::PenStyle(Qt::DashLine + value - 1);
            break;
        case 0x80: dashOffset = record.real(offset); break;
        default: break;
        }
        offset += 4;
    }
    QList<qreal> dashes;
    if (flags & 0x100) {
        if (!record.has(offset, 4))
            return {};
        const auto count = record.u32(offset);
        offset += 4;
        if (!record.has(offset, 4ull * count) || count > 256)
            return {};
        for (quint32 i = 0; i < count; ++i)
            dashes.append(qMax(0.01, record.real(offset + 4 * i)));
        offset += 4 * qsizetype(count);
        if (dashes.size() % 2)
            dashes += QList<qreal>(dashes);
    }
    auto startCap = flags & 0x800 ? readCap(record, offset) : std::nullopt;
    auto endCap = flags & 0x1000 ? readCap(record, offset) : std::nullopt;
    if (((flags & 0x800) && !startCap) || ((flags & 0x1000) && !endCap))
        return {};
    if (!record.has(offset, 12))
        return {};
    const auto brush = readBrush(Record(record.data(offset, record.size() - offset)));
    if (!brush)
        return {};
    QPen pen(*brush, qMax(0.0, record.real(16)), style, cap, join);
    pen.setMiterLimit(qBound(0.0, miter, 100.0));
    if (!dashes.isEmpty())
        pen.setDashPattern(dashes);
    if (pen.style() != Qt::SolidLine)
        pen.setDashOffset(dashOffset);
    return Pen{pen, std::move(startCap), std::move(endCap)};
}

struct Font
{
    QFont face;
    qreal em = 0;
};

std::optional<Font> readFont(const Record &record)
{
    if (!record.has(0, 24))
        return {};
    const auto length = record.u32(20);
    if (length > 256 || !record.has(24, 2ull * length))
        return {};
    auto family = record.text(24, length);
    if (const auto end = family.indexOf(QChar::Null); end >= 0)
        family.truncate(end);
    QFont font(family);
    const auto style = record.u32(12);
    font.setPixelSize(256);
    font.setBold(style & 1);
    font.setItalic(style & 2);
    font.setUnderline(style & 4);
    font.setStrikeOut(style & 8);
    return Font{font, record.real(4)};
}

struct Rendered
{
    QImage image;
    QRectF viewport;
};

Rendered render(QByteArrayView bytes, int depth);

struct Region
{
    bool infinite = false;
    QPainterPath shape;
};

using Object = std::variant<std::monostate, QBrush, Pen, QPainterPath, Region, Rendered, Font>;

void paintCap(QPainter &painter, const QPainterPath &line, const LineCap &cap, const QPen &pen, bool start)
{
    if (line.elementCount() < 2)
        return;
    const qreal at = start ? 0 : 1;
    const auto tip = line.pointAtPercent(at);
    QTransform enter;
    enter.translate(tip.x(), tip.y());
    enter.rotate(-line.angleAtPercent(at) - 90 + (start ? 180 : 0));
    const auto scale = qMax(1.0, pen.widthF()) * cap.scale;
    enter.scale(scale, scale);
    painter.fillPath(enter.map(cap.path), pen.brush());
}

class Playback
{
public:
    Playback(QImage &image, QRectF viewport, int depth)
        : m_painter(&image), m_depth(depth)
    {
        m_base.scale(image.width() / viewport.width(), image.height() / viewport.height());
        m_base.translate(-viewport.left(), -viewport.top());
        m_painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        applyTransform();
        m_canvas.addRect(QRectF(image.rect()));
    }

    bool comment(QByteArrayView bytes);
    bool complete() const { return m_header && m_end && m_drawn; }
    bool expectsGdi() const { return m_expectGdi; }

private:
    template<class Type> const Type *object(quint32 index) const
    {
        return index < m_objects.size() ? std::get_if<Type>(&m_objects[index]) : nullptr;
    }

    void applyTransform() { m_painter.setWorldTransform(m_world * QTransform::fromScale(m_scale, m_scale) * m_base); }
    bool record(quint16 type, quint16 flags, const Record &data);
    bool defineObject(quint16 flags, const Record &data);
    bool drawText(quint16 flags, const Record &data);
    bool drawImage(quint16 flags, const Record &data);
    bool clip(const QPainterPath &devicePath, int mode);
    QBrush brush(quint16 flags, quint32 value) const
    {
        if (flags & SolidColor)
            return QBrush(QColor::fromRgba(value));
        const auto *stored = object<QBrush>(value);
        return stored ? *stored : QBrush{};
    }

    QPainter m_painter;
    QPainterPath m_canvas;
    QTransform m_base;
    QTransform m_world;
    std::array<Object, 256> m_objects;
    qreal m_scale = 1;
    int m_depth;
    bool m_header = false;
    bool m_end = false;
    bool m_drawn = false;
    bool m_expectGdi = false;
};

bool Playback::defineObject(quint16 flags, const Record &data)
{
    if (flags & 0x8000)
        return false;
    auto &slot = m_objects[flags & 0xff];
    slot = std::monostate{};
    switch (flags >> 8) {
    case 1: if (auto value = readBrush(data)) slot = *value; break;
    case 2: if (auto value = readPen(data)) slot = *value; break;
    case 3: if (auto value = readPath(data)) slot = *value; break;
    case 4:
        if (data.has(0, 12)) {
            const auto type = data.u32(8);
            if (type == 0x10000003 || type == 0x10000002) {
                slot = Region{type == 0x10000003, {}};
            } else if (type == 0x10000000 && data.has(12, 16)) {
                Region region;
                region.shape.addRect(data.rect(12));
                slot = region;
            }
        }
        break;
    case 5:
        if (m_depth < 3 && data.has(0, 16) && data.u32(4) == 2 && data.has(16, data.u32(12))) {
            auto nested = render(data.data(16, data.u32(12)), m_depth + 1);
            if (!nested.image.isNull())
                slot = std::move(nested);
        }
        break;
    case 6: if (auto value = readFont(data)) slot = *value; break;
    default: break;
    }
    return true;
}

bool Playback::clip(const QPainterPath &devicePath, int mode)
{
    const auto transform = m_painter.worldTransform();
    const auto current = m_painter.hasClipping() ? transform.map(m_painter.clipPath()) : m_canvas;
    QPainterPath result;
    switch (mode) {
    case 0: result = devicePath; break;
    case 1: result = current.intersected(devicePath); break;
    case 2: result = current.united(devicePath); break;
    case 3: result = current.united(devicePath).subtracted(current.intersected(devicePath)); break;
    case 4: result = current.subtracted(devicePath); break;
    case 5: result = devicePath.subtracted(current); break;
    default: return false;
    }
    m_painter.resetTransform();
    m_painter.setClipPath(result, Qt::ReplaceClip);
    m_painter.setWorldTransform(transform);
    return true;
}

bool Playback::drawText(quint16 flags, const Record &data)
{
    const auto *font = object<Font>(flags & 0xff);
    if (!data.has(0, 16) || !font || font->em <= 0)
        return false;
    const auto count = data.u32(12);
    const auto options = data.u32(4);
    const bool realizedAdvance = options & 4;
    const quint64 positions = 16 + 2ull * count;
    const quint64 matrix = positions + 8ull * (realizedAdvance ? 1 : count);
    const bool transformed = data.u32(8) != 0;
    if (!count || !data.has(16, matrix - 16 + (transformed ? 24 : 0)))
        return count == 0;
    const auto ink = brush(flags, data.u32(0));
    if (ink.style() == Qt::NoBrush)
        return false;
    const auto raw = (options & 1) ? QRawFont{} : QRawFont::fromFont(font->face);
    if (!(options & 1) && !raw.isValid())
        return false;
    m_painter.save();
    m_painter.setFont(font->face);
    m_painter.setPen(QPen(ink, 0));
    const auto glyphTransform = transformed ? data.matrix(qsizetype(matrix)) : QTransform{};
    const qreal scale = font->em / font->face.pixelSize();
    for (quint32 i = 0; i < (realizedAdvance ? 1u : count); ++i) {
        m_painter.save();
        const auto pos = data.point(qsizetype(positions) + 8 * qsizetype(i));
        m_painter.translate(pos);
        m_painter.setWorldTransform(glyphTransform, true);
        m_painter.scale(scale, scale);
        const auto start = 16 + 2 * qsizetype(i);
        if (options & 1) {
            m_painter.drawText(QPointF{}, data.text(start, realizedAdvance ? count : 1));
        } else {
            QList<quint32> indexes;
            for (quint32 index = i; index < (realizedAdvance ? count : i + 1); ++index)
                indexes.append(data.u16(16 + 2 * qsizetype(index)));
            QList<QPointF> offsets;
            QPointF offset;
            for (const auto advance : raw.advancesForGlyphIndexes(indexes)) {
                offsets.append(offset);
                offset += advance;
            }
            QGlyphRun glyphs;
            glyphs.setRawFont(raw);
            glyphs.setGlyphIndexes(indexes);
            glyphs.setPositions(offsets);
            m_painter.drawGlyphRun(QPointF{}, glyphs);
        }
        m_painter.restore();
    }
    m_painter.restore();
    m_drawn = true;
    return true;
}

bool Playback::drawImage(quint16 flags, const Record &data)
{
    const auto *image = object<Rendered>(flags & 0xff);
    if (!image || (flags & 0x0800) || !data.has(0, 28) || data.u32(24) != 3)
        return false;
    const bool compressed = flags & Compressed;
    const int stride = compressed ? 4 : 8;
    if (!data.has(28, 3 * stride) || data.u32(4) != 2)
        return false;
    const auto source = data.rect(8);
    if (source.isEmpty())
        return false;
    const auto start = data.point(28, compressed);
    const auto across = (data.point(28 + stride, compressed) - start) / source.width();
    const auto down = (data.point(28 + stride * 2, compressed) - start) / source.height();
    const QTransform transform(across.x(), across.y(), down.x(), down.y(), start.x(), start.y());
    m_painter.save();
    m_painter.setWorldTransform(transform, true);
    const qreal sx = image->image.width() / image->viewport.width();
    const qreal sy = image->image.height() / image->viewport.height();
    const auto local = source.translated(-image->viewport.topLeft());
    const QRectF pixels(local.x() * sx, local.y() * sy, local.width() * sx, local.height() * sy);
    m_painter.drawImage(QRectF(QPointF{}, source.size()), image->image, pixels);
    m_painter.restore();
    m_drawn = true;
    return true;
}

bool Playback::record(quint16 type, quint16 flags, const Record &data)
{
    const auto id = flags & 0xff;
    switch (type) {
    case EmfPlusHeader: m_header = data.has(0, 16); return m_header;
    case EmfPlusEndOfFile: m_end = true; return true;
    case 0x4004: // GetDC switches to GDI until the next EMF+ record.
        m_expectGdi = true;
        return true;
    case 0x401d: // SetRenderingOrigin.
    case 0x401e: // SetAntiAliasMode.
    case 0x401f: // SetTextRenderingHint.
        return true;
    case EmfPlusObject: return defineObject(flags, data);
    case 0x4009:
        if (!data.has(0, 4)) return false;
        m_painter.save();
        m_painter.resetTransform();
        m_painter.setCompositionMode(QPainter::CompositionMode_Source);
        m_painter.fillPath(m_canvas, data.color(0));
        m_painter.restore();
        m_drawn = true;
        return true;
    case 0x400a: { // FillRects.
        if (!data.has(0, 8)) return false;
        const bool compressed = flags & Compressed;
        const auto stride = compressed ? 8 : 16;
        const auto count = data.u32(4);
        const auto fill = brush(flags, data.u32(0));
        if (!data.has(8, quint64(count) * stride) || fill.style() == Qt::NoBrush) return false;
        for (quint32 i = 0; i < count; ++i)
            m_painter.fillRect(data.rect(8 + qsizetype(i) * stride, compressed), fill);
        m_drawn = true;
        return true;
    }
    case 0x4014: { // FillPath.
        const auto *path = object<QPainterPath>(id);
        if (!data.has(0, 4) || !path) return false;
        const auto fill = brush(flags, data.u32(0));
        if (fill.style() == Qt::NoBrush) return false;
        m_painter.fillPath(*path, fill);
        m_drawn = true;
        return true;
    }
    case 0x4015: { // DrawPath.
        const auto *path = object<QPainterPath>(id);
        const auto *pen = data.has(0, 4) ? object<Pen>(data.u32(0)) : nullptr;
        if (!path || !pen) return false;
        m_painter.strokePath(*path, pen->stroke);
        if (pen->start)
            paintCap(m_painter, *path, *pen->start, pen->stroke, true);
        if (pen->end)
            paintCap(m_painter, *path, *pen->end, pen->stroke, false);
        m_drawn = true;
        return true;
    }
    case 0x401b: return drawImage(flags, data);
    case 0x402a: // SetWorldTransform.
        if (!data.has(0, 24)) return false;
        m_world = data.matrix(0);
        applyTransform();
        return true;
    case 0x402b: // ResetWorldTransform.
        m_world.reset();
        applyTransform();
        return true;
    case 0x402c: // MultiplyWorldTransform.
    case 0x402d: // TranslateWorldTransform.
    case 0x402e: { // ScaleWorldTransform.
        if (!data.has(0, type == 0x402c ? 24 : 8)) return false;
        const auto transform = type == 0x402c ? data.matrix(0)
            : type == 0x402d ? QTransform::fromTranslate(data.real(0), data.real(4))
            : QTransform::fromScale(data.real(0), data.real(4));
        m_world = (flags & 0x2000) ? m_world * transform : transform * m_world;
        applyTransform();
        return true;
    }
    case 0x4030: // SetPageTransform. Visio uses the device-space units here.
        if (!data.has(0, 4) || id > 2 || data.real(0) <= 0) return false;
        m_scale = data.real(0);
        applyTransform();
        return true;
    case 0x4031: // ResetClip.
        m_painter.setClipping(false);
        return true;
    case 0x4032: { // SetClipRect.
        if (!data.has(0, 16)) return false;
        QPainterPath path;
        path.addRect(data.rect(0));
        return clip(m_painter.worldTransform().map(path), (flags >> 8) & 0xf);
    }
    case 0x4033: { // SetClipPath.
        const auto *path = object<QPainterPath>(id);
        return path && clip(m_painter.worldTransform().map(*path), (flags >> 8) & 0xf);
    }
    case 0x4034: { // SetClipRegion.
        const auto *region = object<Region>(id);
        return region && clip(region->infinite ? m_canvas : m_painter.worldTransform().map(region->shape), (flags >> 8) & 0xf);
    }
    case 0x4036: return drawText(flags, data);
    default: return false;
    }
}

bool Playback::comment(QByteArrayView bytes)
{
    const Record stream(bytes);
    for (qsizetype offset = 0; offset < stream.size();) {
        if (!stream.has(offset, 12))
            return false;
        const auto size = stream.u32(offset + 4);
        const auto dataSize = stream.u32(offset + 8);
        if (size < 12 || size % 4 || !stream.has(offset, size) || dataSize > size - 12)
            return false;
        m_expectGdi = false;
        if (!record(stream.u16(offset), stream.u16(offset + 2), Record(stream.data(offset + 12, dataSize))))
            return false;
        offset += size;
    }
    return true;
}

Rendered render(QByteArrayView bytes, int depth)
{
    const Record stream(bytes);
    if (!stream.has(0, EmfHeaderSize) || stream.u32(0) != 1 || stream.data(40, 4) != " EMF")
        return {};
    const auto declaredSize = stream.u32(48);
    if (declaredSize < EmfHeaderSize || declaredSize > stream.size())
        return {};
    const auto bounds = [&](qsizetype offset) {
        return QRectF(QPointF(stream.i32(offset), stream.i32(offset + 4)),
                      QPointF(stream.i32(offset + 8), stream.i32(offset + 12)));
    };
    auto viewport = bounds(8);
    const auto frame = bounds(24);
    if (depth > 0 && !frame.isEmpty() && stream.i32(80) > 0 && stream.i32(84) > 0) {
        const qreal sx = stream.i32(72) / (100.0 * stream.i32(80));
        const qreal sy = stream.i32(76) / (100.0 * stream.i32(84));
        viewport = QTransform::fromScale(sx, sy).mapRect(frame);
    }
    if (viewport.isEmpty())
        return {};
    const auto longest = qMax(viewport.width(), viewport.height());
    const qreal scale = qMin(2.0, (depth ? 1000.0 : 1600.0) / longest);
    QImage raster(qMax(1, qCeil(viewport.width() * scale)), qMax(1, qCeil(viewport.height() * scale)),
                  QImage::Format_ARGB32_Premultiplied);
    if (raster.isNull())
        return {};
    raster.fill(Qt::transparent);
    bool complete = false;
    {
        Playback playback(raster, viewport, depth);
        for (qsizetype offset = 0; offset < declaredSize;) {
            if (!stream.has(offset, 8))
                return {};
            const auto type = stream.u32(offset);
            const auto size = stream.u32(offset + 4);
            if (size < 8 || size % 4 || size > declaredSize - offset)
                return {};
            if (type == EmfComment && size >= 16 && stream.data(offset + 12, 4) == "EMF+") {
                const auto commentSize = stream.u32(offset + 8);
                if (commentSize < 4 || commentSize > size - 12
                    || !playback.comment(stream.data(offset + 16, commentSize - 4)))
                    return {};
            } else if (type == EmfEndOfFile) {
                complete = playback.complete();
                break;
            } else if (type != EmfComment && playback.expectsGdi()) {
                return {};
            }
            offset += size;
        }
    }
    return complete ? Rendered{std::move(raster), viewport} : Rendered{};
}

}

QImage rasterizeEmfPlus(QByteArrayView bytes)
{
    return render(bytes, 0).image;
}

}
