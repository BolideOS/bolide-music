#ifndef RESUMESTORE_H
#define RESUMESTORE_H

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <vector>

// Where each song was left, one place per file, so several audiobooks can be
// picked up where they stopped. It is a small JSON file next to the music
// service's other state: the service is the only writer, the app only reads
// it (see readAll), and a write happens only when a place really changed.
//
// Places are stored relative to the music directory with the file's size as a
// fingerprint, so a song that was replaced by another file with the same name
// starts from the beginning instead of an unrelated place. A place in the
// first few seconds or the last few seconds counts as "not started" or
// "finished" and is not kept.
class ResumeStore
{
public:
    static constexpr qint64 kMinKeepMs = 5000;
    static constexpr qint64 kEndMarginMs = 5000;
    static constexpr int kMaxEntries = 200;

    struct Entry {
        QString key;
        qint64 pos = 0;
        qint64 dur = 0;
        qint64 size = 0;
        qint64 at = 0;
    };

    // `file` is the JSON file, `musicDir` the directory the keys are relative
    // to.
    ResumeStore(const QString &file, const QString &musicDir)
        : m_file(file), m_dir(QDir(musicDir).absolutePath())
    {
        load();
    }

    static QString defaultFile()
    {
        const QByteArray fromEnv = qgetenv("BOLIDE_MUSIC_STATE_DIR");
        const QString dir = fromEnv.isEmpty()
            ? QDir::home().filePath(QStringLiteral(".local/share/bolide-music"))
            : QString::fromLocal8Bit(fromEnv);
        return QDir(dir).filePath(QStringLiteral("positions.json"));
    }

    // Where `path` was left, in ms, or 0 when it is not kept or the file is no
    // longer the one that was played.
    qint64 resumeMs(const QString &path) const
    {
        const Entry *entry = find(keyFor(path));
        return entry && entry->size == QFileInfo(path).size() ? entry->pos : 0;
    }

    // The length of `path` in ms as last seen while it played, or 0.
    qint64 durationMs(const QString &path) const
    {
        const Entry *entry = find(keyFor(path));
        return entry && entry->size == QFileInfo(path).size() ? entry->dur : 0;
    }

    // Remembers `positionMs` of `path`. Returns true when the stored places
    // changed.
    bool save(const QString &path, qint64 positionMs, qint64 durationMs)
    {
        const QString key = keyFor(path);
        if (key.isEmpty())
            return false;
        const bool worthKeeping = positionMs >= kMinKeepMs &&
            (durationMs <= 0 || positionMs <= durationMs - kEndMarginMs);
        if (!worthKeeping)
            return clear(path);
        const qint64 size = QFileInfo(path).size();
        if (Entry *entry = find(key)) {
            if (entry->pos == positionMs && entry->size == size &&
                (durationMs <= 0 || entry->dur == durationMs))
                return false;
            entry->pos = positionMs;
            entry->size = size;
            if (durationMs > 0)
                entry->dur = durationMs;
            entry->at = QDateTime::currentSecsSinceEpoch();
        } else {
            m_entries.push_back({key, positionMs, std::max<qint64>(0, durationMs),
                                 size, QDateTime::currentSecsSinceEpoch()});
            trim();
        }
        write();
        return true;
    }

    bool clear(const QString &path)
    {
        const QString key = keyFor(path);
        const auto it = std::find_if(m_entries.begin(), m_entries.end(),
                                     [&key](const Entry &e) { return e.key == key; });
        if (it == m_entries.end())
            return false;
        m_entries.erase(it);
        write();
        return true;
    }

    int count() const { return int(m_entries.size()); }

    // What the app shows: absolute path -> {pos, dur, fraction}, for the songs
    // that still exist unchanged.
    static QVariantMap readAll(const QString &file, const QString &musicDir)
    {
        QVariantMap result;
        const QDir dir(musicDir);
        for (const Entry &entry : parse(file)) {
            const QString path = dir.absoluteFilePath(entry.key);
            if (QFileInfo(path).size() != entry.size)
                continue;
            QVariantMap place;
            place.insert(QStringLiteral("pos"), entry.pos);
            place.insert(QStringLiteral("dur"), entry.dur);
            place.insert(QStringLiteral("fraction"),
                         entry.dur > 0 ? qreal(entry.pos) / entry.dur : 0.0);
            result.insert(path, place);
        }
        return result;
    }

private:
    QString keyFor(const QString &path) const
    {
        const QString absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        if (!absolute.startsWith(m_dir + QLatin1Char('/')))
            return QString();
        return absolute.mid(m_dir.size() + 1);
    }

    const Entry *find(const QString &key) const
    {
        const auto it = std::find_if(m_entries.begin(), m_entries.end(),
                                     [&key](const Entry &e) { return e.key == key; });
        return it == m_entries.end() ? nullptr : &*it;
    }
    Entry *find(const QString &key)
    {
        return const_cast<Entry *>(static_cast<const ResumeStore *>(this)->find(key));
    }

    static std::vector<Entry> parse(const QString &file)
    {
        std::vector<Entry> entries;
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly))
            return entries;
        const QJsonObject all = QJsonDocument::fromJson(in.readAll()).object()
            .value(QStringLiteral("entries")).toObject();
        for (auto it = all.begin(); it != all.end(); ++it) {
            const QJsonObject o = it.value().toObject();
            Entry entry;
            entry.key = it.key();
            entry.pos = qint64(o.value(QStringLiteral("pos")).toDouble());
            entry.dur = qint64(o.value(QStringLiteral("dur")).toDouble());
            entry.size = qint64(o.value(QStringLiteral("size")).toDouble());
            entry.at = qint64(o.value(QStringLiteral("at")).toDouble());
            if (entry.pos > 0 && entry.size > 0)
                entries.push_back(entry);
        }
        return entries;
    }

    // Drops the places of songs that are gone, then the oldest ones past the
    // limit.
    void load()
    {
        m_entries = parse(m_file);
        const QDir dir(m_dir);
        const auto gone = [&dir](const Entry &e) {
            return !QFileInfo::exists(dir.absoluteFilePath(e.key));
        };
        const size_t before = m_entries.size();
        m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), gone),
                        m_entries.end());
        trim();
        if (m_entries.size() != before)
            write();
    }

    void trim()
    {
        while (m_entries.size() > size_t(kMaxEntries)) {
            const auto oldest = std::min_element(
                m_entries.begin(), m_entries.end(),
                [](const Entry &a, const Entry &b) { return a.at < b.at; });
            m_entries.erase(oldest);
        }
    }

    void write()
    {
        QJsonObject all;
        for (const Entry &entry : m_entries) {
            QJsonObject o;
            o.insert(QStringLiteral("pos"), double(entry.pos));
            o.insert(QStringLiteral("dur"), double(entry.dur));
            o.insert(QStringLiteral("size"), double(entry.size));
            o.insert(QStringLiteral("at"), double(entry.at));
            all.insert(entry.key, o);
        }
        QJsonObject root;
        root.insert(QStringLiteral("version"), 1);
        root.insert(QStringLiteral("entries"), all);
        QDir().mkpath(QFileInfo(m_file).absolutePath());
        QSaveFile out(m_file);
        if (!out.open(QIODevice::WriteOnly))
            return;
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.commit();
    }

    QString m_file;
    QString m_dir;
    std::vector<Entry> m_entries;
};

#endif // RESUMESTORE_H
