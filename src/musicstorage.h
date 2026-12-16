#ifndef MUSICSTORAGE_H
#define MUSICSTORAGE_H

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QString>
#include <QtGlobal>

#include <algorithm>

// How much of the watch's storage the songs may take. The music lives on the
// root file system, which also holds the system, the sensor data and the logs,
// so besides the library's size cap a fixed reserve of free space is always
// left alone: songs are refused, never the system.
namespace MusicStorage {

constexpr qint64 kReserveBytes = 1024LL * 1024 * 1024;

// Free space on the file system that holds `directory` (or the nearest
// existing parent of it), or -1 when it cannot be read.
inline qint64 freeBytes(const QString &directory)
{
    QDir dir(directory);
    while (!dir.exists() && dir.cdUp()) {
    }
    const QStorageInfo storage(dir.path());
    return storage.isValid() ? storage.bytesAvailable() : -1;
}

// The most the songs may add up to: the cap, or what the free space allows
// above the reserve once the songs already there are counted, whichever is
// less. A negative `free` means the free space is unknown: only the cap
// applies.
inline qint64 limitBytes(qint64 cap, qint64 used, qint64 free, qint64 reserve)
{
    if (free < 0)
        return cap;
    return std::min(cap, used + std::max<qint64>(0, free - reserve));
}

} // namespace MusicStorage

#endif // MUSICSTORAGE_H
