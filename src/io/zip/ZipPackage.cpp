#include "io/zip/ZipPackage.h"
#include "io/zip/ArchiveApi.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>

#include <memory>
#include <sys/stat.h>
#include <utility>

namespace {
constexpr qint64 MaxPackageBytes = 256 * 1024 * 1024;
constexpr qsizetype MaxEntries = 10'000;
const auto CacheFile = QStringLiteral("parts.bin");

QString archiveError(archive *handle, const QString &message)
{
    const auto *details = archive_error_string(handle);
    return details ? message + QStringLiteral("（%1）").arg(QString::fromUtf8(details)) : message;
}

auto writeToDevice(archive *, void *data, const void *buffer, size_t size)
    -> decltype(archive_write_data(nullptr, nullptr, 0))
{
    auto &file = *static_cast<QSaveFile *>(data);
    return file.write(static_cast<const char *>(buffer), static_cast<qint64>(size));
}

bool isBinaryPart(const QString &name)
{
    return !name.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive)
        && !name.endsWith(QStringLiteral(".rels"), Qt::CaseInsensitive);
}

bool readPackage(const QString &path, DocxPackage &parts, QString &error, bool cacheBinaryParts,
                 bool &cacheWriteFailed)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    if (file.size() > MaxPackageBytes) {
        error = QStringLiteral("DOCX 文件超过 256 MB。");
        return false;
    }
    const QByteArray bytes = file.read(MaxPackageBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > MaxPackageBytes) {
        error = QStringLiteral("无法读取 DOCX 文件，或文件超过 256 MB。");
        return false;
    }

    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    if (!reader) {
        error = QStringLiteral("无法初始化 ZIP 读取器。");
        return false;
    }
    archive_read_support_format_zip(reader.get());
    if (archive_read_open_memory(reader.get(), bytes.constData(), bytes.size()) != ARCHIVE_OK) {
        error = archiveError(reader.get(), QStringLiteral("无法读取 DOCX 压缩包。"));
        return false;
    }

    DocxPackage result;
    std::shared_ptr<QTemporaryDir> cacheDirectory;
    QFile cacheFile;
    qint64 extracted = 0;
    qsizetype entries = 0;
    archive_entry *entry = nullptr;
    int status;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        if (++entries > MaxEntries) {
            error = QStringLiteral("DOCX 内的 ZIP 条目过多。");
            return false;
        }
        if (archive_entry_filetype(entry) == S_IFDIR)
            continue;

        const char *name = archive_entry_pathname_utf8(entry);
        if (!name)
            name = archive_entry_pathname(entry);
        const QString key = QString::fromUtf8(name);
        if (archive_entry_filetype(entry) != S_IFREG || key.isEmpty() || result.contains(key)) {
            error = QStringLiteral("DOCX 压缩包包含无效或重复的文件条目。");
            return false;
        }

        const bool binary = isBinaryPart(key);
        if (binary && cacheBinaryParts && !cacheDirectory) {
            auto directory = std::make_shared<QTemporaryDir>(
                QDir::temp().filePath(QStringLiteral("HumpWord-assets-XXXXXX")));
            if (directory->isValid()) {
                cacheFile.setFileName(directory->filePath(CacheFile));
                if (cacheFile.open(QIODevice::WriteOnly))
                    cacheDirectory = std::move(directory);
            }
            if (!cacheDirectory)
                cacheBinaryParts = false;
        }
        const bool onDisk = binary && bool(cacheDirectory);
        const auto offset = onDisk ? cacheFile.pos() : 0;
        QByteArray data;
        char buffer[32 * 1024];
        for (;;) {
            const auto count = archive_read_data(reader.get(), buffer, sizeof(buffer));
            if (count == 0)
                break;
            if (count < 0) {
                error = archiveError(reader.get(), QStringLiteral("DOCX 条目解压失败。"));
                return false;
            }
            extracted += count;
            if (extracted > MaxPackageBytes) {
                error = QStringLiteral("DOCX 解压后超过 256 MB。");
                return false;
            }
            if (!onDisk) {
                data.append(buffer, count);
            } else if (cacheFile.write(buffer, count) != count) {
                cacheWriteFailed = true;
                return false;
            }
        }
        result.insert(key, onDisk ? ZipPart(cacheDirectory, offset, cacheFile.pos() - offset)
                                  : ZipPart(std::move(data)));
    }
    if (status != ARCHIVE_EOF) {
        error = archiveError(reader.get(), QStringLiteral("DOCX 压缩包不完整。"));
        return false;
    }
    if (cacheFile.isOpen() && !cacheFile.flush()) {
        cacheWriteFailed = true;
        return false;
    }
    parts = std::move(result);
    return true;
}

bool writePart(archive *writer, const ZipPart &part)
{
    if (!part.directory)
        return archive_write_data(writer, part.bytes.constData(), part.bytes.size()) == part.bytes.size();
    QFile input;
    if (!part.openBackingFile(input))
        return false;
    char buffer[32 * 1024];
    for (qint64 remaining = part.size(); remaining > 0;) {
        const auto count = input.read(buffer, qMin<qint64>(remaining, sizeof(buffer)));
        if (count <= 0 || archive_write_data(writer, buffer, count) != count)
            return false;
        remaining -= count;
    }
    return true;
}

}

ZipPart::ZipPart(QByteArray bytes) : bytes(std::move(bytes)) {}

ZipPart::ZipPart(std::shared_ptr<const QTemporaryDir> directory, qint64 offset, qint64 length)
    : directory(std::move(directory)), offset(offset), length(length)
{
}

bool ZipPart::openBackingFile(QFile &file) const
{
    if (!directory)
        return false;
    file.setFileName(directory->filePath(CacheFile));
    return file.open(QIODevice::ReadOnly) && file.seek(offset);
}

QByteArray ZipPart::readAll() const
{
    if (!directory)
        return bytes;
    QFile file;
    if (!openBackingFile(file))
        return {};
    auto data = file.read(length);
    return data.size() == length ? data : QByteArray{};
}

qint64 ZipPart::size() const
{
    return directory ? length : bytes.size();
}

bool readZip(const QString &path, DocxPackage &parts, QString &error)
{
    bool cacheWriteFailed = false;
    if (readPackage(path, parts, error, true, cacheWriteFailed))
        return true;
    // Disk cache availability should not prevent opening an otherwise valid DOCX.
    return cacheWriteFailed && readPackage(path, parts, error, false, cacheWriteFailed);
}

bool readZip(const QString &path, ZipPackage &parts, QString &error)
{
    bool cacheWriteFailed = false;
    DocxPackage package;
    if (!readPackage(path, package, error, false, cacheWriteFailed))
        return false;
    ZipPackage result;
    for (auto part = package.cbegin(); part != package.cend(); ++part)
        result.insert(part.key(), part.value().bytes);
    parts = std::move(result);
    return true;
}

bool writeZip(const QString &path, const ZipPackage &parts, QString &error)
{
    DocxPackage package;
    for (auto part = parts.cbegin(); part != parts.cend(); ++part)
        package.insert(part.key(), part.value());
    return writeZip(path, package, error);
}

bool writeZip(const QString &path, const DocxPackage &parts, QString &error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    if (!writer) {
        error = QStringLiteral("无法初始化 ZIP 写入器。");
        return false;
    }
    // Callback output otherwise pads the final block past the ZIP end record.
    if (archive_write_set_format_zip(writer.get()) != ARCHIVE_OK
        || archive_write_set_bytes_in_last_block(writer.get(), 1) != ARCHIVE_OK
        || archive_write_open(writer.get(), &file, nullptr, writeToDevice, nullptr) != ARCHIVE_OK) {
        error = archiveError(writer.get(), QStringLiteral("无法创建 DOCX 压缩包。"));
        return false;
    }
    for (auto part = parts.cbegin(); part != parts.cend(); ++part) {
        std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(archive_entry_new(), archive_entry_free);
        if (!entry) {
            error = QStringLiteral("无法创建 DOCX 压缩包条目。");
            return false;
        }
        archive_entry_set_pathname_utf8(entry.get(), part.key().toUtf8().constData());
        archive_entry_set_mode(entry.get(), S_IFREG | 0644);
        archive_entry_set_size(entry.get(), part.value().size());
        if (archive_write_header(writer.get(), entry.get()) != ARCHIVE_OK
            || !writePart(writer.get(), part.value())) {
            error = archiveError(writer.get(), QStringLiteral("写入 DOCX 条目失败。"));
            return false;
        }
    }
    if (archive_write_close(writer.get()) != ARCHIVE_OK) {
        error = archiveError(writer.get(), QStringLiteral("无法完成 DOCX 压缩包。"));
        return false;
    }
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}
