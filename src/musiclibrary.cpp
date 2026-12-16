#include "musiclibrary.h"

#include "musicstorage.h"
#include "resumestore.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QUrl>
#include <QVariantMap>
#include <algorithm>

MusicLibrary::MusicLibrary(QObject *parent)
    : MusicLibrary(defaultDirectory(), kDefaultQuotaBytes,
                   MusicStorage::kReserveBytes, parent)
{
    m_resumeFile = ResumeStore::defaultFile();
}

MusicLibrary::MusicLibrary(const QString &directory, qint64 quotaBytes,
                           QObject *parent)
    : MusicLibrary(directory, quotaBytes, 0, parent)
{
}

MusicLibrary::MusicLibrary(const QString &directory, qint64 quotaBytes,
                           qint64 reserveBytes, QObject *parent)
    : QObject(parent), m_directory(directory), m_capBytes(quotaBytes),
      m_reserveBytes(reserveBytes), m_quotaBytes(quotaBytes)
{
    m_freeBytes = [this] { return MusicStorage::freeBytes(m_directory); };
}

bool MusicLibrary::isTrackPath(const QString &directory, const QString &path)
{
    const QString root = QDir(directory).absolutePath();
    const QFileInfo info(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    const QString file = info.absoluteFilePath();
    if (!file.startsWith(root + QLatin1Char('/')))
        return false;
    return file.mid(root.size() + 1).count(QLatin1Char('/')) <= 1 &&
        isSupportedSuffix(info.suffix()) && !info.isDir();
}

void MusicLibrary::reloadResume()
{
    const QVariantMap places = m_resumeFile.isEmpty() ? QVariantMap()
        : ResumeStore::readAll(m_resumeFile, m_directory);
    if (places == m_resume)
        return;
    m_resume = places;
    emit resumeChanged();
}

QString MusicLibrary::defaultDirectory()
{
    const QByteArray fromEnv = qgetenv("BOLIDE_MUSIC_DIR");
    if (!fromEnv.isEmpty())
        return QString::fromLocal8Bit(fromEnv);
    return QDir::home().filePath(QStringLiteral("Music"));
}

bool MusicLibrary::isSupportedSuffix(const QString &suffix)
{
    static const QStringList supported = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"),
        QStringLiteral("oga"), QStringLiteral("wav")};
    return supported.contains(suffix.toLower());
}

QString MusicLibrary::titleFromBaseName(const QString &baseName)
{
    QString title = baseName;
    title.replace(QLatin1Char('_'), QLatin1Char(' '));
    return title.simplified();
}

QString MusicLibrary::formatBytes(qint64 bytes)
{
    const double mb = bytes / (1024.0 * 1024.0);
    if (mb >= 1000.0)
        return QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(qRound(mb));
}

QString MusicLibrary::usageText() const
{
    return QStringLiteral("%1 of %2").arg(formatBytes(m_usedBytes),
                                          formatBytes(m_quotaBytes));
}

void MusicLibrary::refresh()
{
    struct Entry {
        QString folder;
        QString baseName;
        QString path;
        qint64 size;
    };
    QVector<Entry> entries;
    qint64 used = 0;

    const QDir root(m_directory);
    if (root.exists()) {
        const QString rootPath = root.absolutePath();
        QDirIterator it(rootPath, QDir::Files | QDir::Readable,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo info(it.next());
            if (!isSupportedSuffix(info.suffix()))
                continue;
            const QString relative = root.relativeFilePath(info.absoluteFilePath());
            // One level of album folders: ignore anything nested deeper.
            if (relative.count(QLatin1Char('/')) > 1)
                continue;
            const QString folder = relative.contains(QLatin1Char('/'))
                ? relative.section(QLatin1Char('/'), 0, 0) : QString();
            entries.append({folder, info.completeBaseName(),
                            info.absoluteFilePath(), info.size()});
            used += info.size();
        }
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(entries.begin(), entries.end(),
              [&collator](const Entry &a, const Entry &b) {
        const int byFolder = collator.compare(a.folder, b.folder);
        if (byFolder != 0)
            return byFolder < 0;
        return collator.compare(a.baseName, b.baseName) < 0;
    });
    if (entries.size() > kMaxTracks)
        entries.resize(kMaxTracks);

    QVariantList tracks;
    for (const Entry &entry : qAsConst(entries)) {
        QVariantMap track;
        track.insert(QStringLiteral("title"), titleFromBaseName(entry.baseName));
        track.insert(QStringLiteral("folder"), titleFromBaseName(entry.folder));
        track.insert(QStringLiteral("path"), entry.path);
        track.insert(QStringLiteral("url"),
                     QUrl::fromLocalFile(entry.path).toString());
        track.insert(QStringLiteral("size"), entry.size);
        tracks.append(track);
    }

    m_tracks = tracks;
    m_usedBytes = used;
    // Reserve 0 means the file system is not consulted: only the cap applies.
    m_quotaBytes = m_reserveBytes > 0
        ? MusicStorage::limitBytes(m_capBytes, used, m_freeBytes(), m_reserveBytes)
        : m_capBytes;
    emit changed();
    reloadResume();
}
