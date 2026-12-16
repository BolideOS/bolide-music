#ifndef MUSICLIBRARY_H
#define MUSICLIBRARY_H

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// The songs on the watch: a flat list of the audio files in one directory and
// its direct sub-folders (one level of albums). The watch has little storage
// shared with the system, the sensor data and the logs, so the library reports
// how much of a limit it uses. The limit is the fixed quota, or less when the
// free space above a reserve would run out first. It is not enforced here (the
// app only reads); the uploaders refuse what would pass it.
class MusicLibrary : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(qint64 usedBytes READ usedBytes NOTIFY changed)
    Q_PROPERTY(qint64 quotaBytes READ quotaBytes NOTIFY changed)
    Q_PROPERTY(QString usageText READ usageText NOTIFY changed)
    Q_PROPERTY(bool overQuota READ overQuota NOTIFY changed)
    // Where each song was left: absolute path -> {pos, dur, fraction}. It is
    // read from the file the music service keeps, apart from `tracks` so that
    // a new place does not rebuild the list the user is scrolling.
    Q_PROPERTY(QVariantMap resume READ resume NOTIFY resumeChanged)

public:
    static constexpr int kMaxTracks = 500;
    static constexpr qint64 kDefaultQuotaBytes = 1024LL * 1024 * 1024;

    explicit MusicLibrary(QObject *parent = nullptr);
    MusicLibrary(const QString &directory, qint64 quotaBytes,
                 QObject *parent = nullptr);
    // `reserveBytes` of free space is always left on the file system.
    MusicLibrary(const QString &directory, qint64 quotaBytes,
                 qint64 reserveBytes, QObject *parent = nullptr);

    QVariantList tracks() const { return m_tracks; }
    int count() const { return m_tracks.size(); }
    qint64 usedBytes() const { return m_usedBytes; }
    qint64 quotaBytes() const { return m_quotaBytes; }
    bool overQuota() const { return m_usedBytes > m_quotaBytes; }
    QString usageText() const;
    QString directory() const { return m_directory; }
    QVariantMap resume() const { return m_resume; }
    // The file the places are read from; none by default.
    void setResumeFile(const QString &file) { m_resumeFile = file; }
    // Replaces the free-space reading, which is the real file system's.
    void setFreeBytesProvider(std::function<qint64()> provider)
    {
        m_freeBytes = std::move(provider);
    }

    // Rescans the directory. Each track is {title, folder, path, url, size}.
    Q_INVOKABLE void refresh();
    // Reads the places again.
    Q_INVOKABLE void reloadResume();

    static QString defaultDirectory();
    // A song the music service may delete: a supported audio file inside
    // `directory`, at most one folder deep (what refresh() lists).
    static bool isTrackPath(const QString &directory, const QString &path);
    // Only formats the image can decode: mp3, flac, ogg/oga (vorbis), wav.
    static bool isSupportedSuffix(const QString &suffix);
    static QString titleFromBaseName(const QString &baseName);
    Q_INVOKABLE static QString formatBytes(qint64 bytes);

signals:
    void changed();
    void resumeChanged();

private:
    QString m_directory;
    QString m_resumeFile;
    qint64 m_capBytes;
    qint64 m_reserveBytes;
    qint64 m_quotaBytes;
    qint64 m_usedBytes = 0;
    std::function<qint64()> m_freeBytes;
    QVariantList m_tracks;
    QVariantMap m_resume;
};

#endif // MUSICLIBRARY_H
