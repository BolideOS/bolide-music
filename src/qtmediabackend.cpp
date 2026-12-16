#include "qtmediabackend.h"

#include <QAudio>
#include <QMediaContent>
#include <QMediaPlayer>

QtMediaBackend::QtMediaBackend(QObject *parent) : PlaybackBackend(parent)
{
}

QMediaPlayer *QtMediaBackend::player()
{
    if (m_player)
        return m_player;
    m_player = new QMediaPlayer(this);
    m_player->setAudioRole(QAudio::MusicRole);
    m_player->setVolume(qRound(m_gain * 100));
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::EndOfMedia)
            emit endOfMedia();
        else if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia)
            emit loaded();
    });
    connect(m_player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error), this,
            [this](QMediaPlayer::Error) { emit failed(); });
    return m_player;
}

void QtMediaBackend::setSource(const QUrl &url)
{
    m_source = url;
    if (url.isEmpty()) {
        if (m_player) {
            m_player->stop();
            m_player->setMedia(QMediaContent());
        }
        return;
    }
    player()->setMedia(QMediaContent(url));
}

void QtMediaBackend::play()
{
    if (m_player)
        m_player->play();
}

void QtMediaBackend::pause()
{
    if (m_player)
        m_player->pause();
}

void QtMediaBackend::stop()
{
    if (m_player)
        m_player->stop();
}

qint64 QtMediaBackend::position() const
{
    return m_player ? m_player->position() : 0;
}

qint64 QtMediaBackend::duration() const
{
    return m_player ? m_player->duration() : 0;
}

bool QtMediaBackend::seekable() const
{
    return m_player && m_player->isSeekable();
}

void QtMediaBackend::seek(qint64 ms)
{
    if (m_player)
        m_player->setPosition(ms);
}

void QtMediaBackend::setVolume(qreal gain)
{
    m_gain = qBound<qreal>(0, gain, 1);
    if (m_player)
        m_player->setVolume(qRound(m_gain * 100));
}
