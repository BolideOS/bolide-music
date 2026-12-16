#ifndef PLAYBACKBACKEND_H
#define PLAYBACKBACKEND_H

#include <QObject>
#include <QUrl>

// The decoder behind MusicPlayer. The real one is QtMediaBackend; tests
// substitute a fake so the player logic runs on a host without QtMultimedia.
class PlaybackBackend : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // An empty URL clears the source and stops playback.
    virtual void setSource(const QUrl &url) = 0;
    virtual bool hasSource() const = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void stop() = 0;
    virtual qint64 position() const = 0;
    virtual qint64 duration() const = 0;
    virtual bool seekable() const = 0;
    virtual void seek(qint64 ms) = 0;
    // Linear gain, 0..1.
    virtual void setVolume(qreal gain) = 0;

signals:
    void endOfMedia();
    // The source is loaded or buffered and can be sought.
    void loaded();
    void failed();
};

#endif // PLAYBACKBACKEND_H
