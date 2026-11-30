#include "io/zip/ZipPackage.h"
#include "io/zip/ArchiveApi.h"

#include <QFile>
#include <QSaveFile>

#include <memory>
#include <sys/stat.h>

namespace {
constexpr qint64 MaxPackageBytes = 256 * 1024 * 1024;
constexpr qsizetype MaxEntries = 10'000;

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
}

bool readZip(const QString &path, ZipPackage &parts, QString &error)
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

    ZipPackage result;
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
            data.append(buffer, count);
        }
        result.insert(key, std::move(data));
    }
    if (status != ARCHIVE_EOF) {
        error = archiveError(reader.get(), QStringLiteral("DOCX 压缩包不完整。"));
        return false;
    }
    parts = std::move(result);
    return true;
}

bool writeZip(const QString &path, const ZipPackage &parts, QString &error)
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
    if (archive_write_set_format_zip(writer.get()) != ARCHIVE_OK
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
            || archive_write_data(writer.get(), part.value().constData(), part.value().size()) != part.value().size()) {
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
