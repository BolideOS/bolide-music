#ifndef MUSICLIBRARY_H
#define MUSICLIBRARY_H

#include <QObject>
#include <QString>
#include <QVariantList>

// The songs on the watch: a flat list of the audio files in one directory and
// its direct sub-folders (one level of albums). The watch has little storage,
// so the library reports how much of a fixed quota it uses. The quota is not
// enforced here (the app only reads); the host tool refuses uploads past it.
class MusicLibrary : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(qint64 usedBytes READ usedBytes NOTIFY changed)
    Q_PROPERTY(qint64 quotaBytes READ quotaBytes CONSTANT)
    Q_PROPERTY(QString usageText READ usageText NOTIFY changed)
    Q_PROPERTY(bool overQuota READ overQuota NOTIFY changed)

public:
    static constexpr int kMaxTracks = 500;
    static constexpr qint64 kDefaultQuotaBytes = 1024LL * 1024 * 1024;

    explicit MusicLibrary(QObject *parent = nullptr);
    MusicLibrary(const QString &directory, qint64 quotaBytes,
                 QObject *parent = nullptr);

    QVariantList tracks() const { return m_tracks; }
    int count() const { return m_tracks.size(); }
    qint64 usedBytes() const { return m_usedBytes; }
    qint64 quotaBytes() const { return m_quotaBytes; }
    bool overQuota() const { return m_usedBytes > m_quotaBytes; }
    QString usageText() const;
    QString directory() const { return m_directory; }

    // Rescans the directory. Each track is {title, folder, path, url, size}.
    Q_INVOKABLE void refresh();

    static QString defaultDirectory();
    // Only formats the image can decode: mp3, flac, ogg/oga (vorbis), wav.
    static bool isSupportedSuffix(const QString &suffix);
    static QString titleFromBaseName(const QString &baseName);
    static QString formatBytes(qint64 bytes);

signals:
    void changed();

private:
    QString m_directory;
    qint64 m_quotaBytes;
    qint64 m_usedBytes = 0;
    QVariantList m_tracks;
};

#endif // MUSICLIBRARY_H
