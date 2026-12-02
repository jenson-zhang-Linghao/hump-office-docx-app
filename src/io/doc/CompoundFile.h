#pragma once

#include "io/doc/DocBytes.h"

#include <QHash>
#include <QList>
#include <optional>

namespace LegacyDoc {

bool isCompoundFile(QByteArrayView data);

class CompoundFile
{
public:
    explicit CompoundFile(Bytes data);
    bool has(const QString &name) const;
    bool hasPayload(const QString &name) const;
    QByteArray stream(const QString &name);

private:
    struct Entry {
        quint32 first = 0;
        quint64 size = 0;
        quint8 type = 0;
        quint32 child = 0xffffffff;
    };

    Bytes sector(quint32 index) const;
    static QList<quint32> chain(quint32 start, const QList<quint32> &fat, qsizetype expected = -1);
    QByteArray readRegular(quint32 start, std::optional<quint64> bytes = {}) const;
    void readDirectory(Bytes directory, int version);

    Bytes m_data;
    qsizetype m_sectorSize = 0;
    qsizetype m_sectorCount = 0;
    QList<quint32> m_fat;
    QHash<QString, Entry> m_entries;
    Entry m_root;
    quint32 m_miniFatStart = 0;
    quint32 m_miniFatCount = 0;
    QList<quint32> m_miniFat;
    QByteArray m_miniStream;
};

}
