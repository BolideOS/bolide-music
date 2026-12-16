#ifndef QTMEDIABACKEND_H
#define QTMEDIABACKEND_H

#include "playbackbackend.h"

class QMediaPlayer;

// QMediaPlayer (GStreamer) behind PlaybackBackend. The player is created on
// the first source, so a service that only lists outputs never loads the
// multimedia plugins.
class QtMediaBackend : public PlaybackBackend
{
    Q_OBJECT

public:
    explicit QtMediaBackend(QObject *parent = nullptr);

    void setSource(const QUrl &url) override;
    bool hasSource() const override { return !m_source.isEmpty(); }
    void play() override;
    void pause() override;
    void stop() override;
    qint64 position() const override;
    qint64 duration() const override;
    bool seekable() const override;
    void seek(qint64 ms) override;
    void setVolume(qreal gain) override;

private:
    QMediaPlayer *player();

    QMediaPlayer *m_player = nullptr;
    QUrl m_source;
    qreal m_gain = 1.0;
};

#endif // QTMEDIABACKEND_H
