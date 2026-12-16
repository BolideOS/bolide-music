#include "musicservice.h"

#include "musicplayer.h"

#include <QJsonDocument>
#include <QJsonObject>

MusicService::MusicService(MusicPlayer *player, QObject *parent)
    : QObject(parent), m_player(player)
{
    m_quitTimer.setSingleShot(true);
    m_quitTimer.setInterval(kQuitIdleMs);
    connect(&m_quitTimer, &QTimer::timeout, this, &MusicService::quitRequested);
    connect(m_player, &MusicPlayer::changed, this, [this] {
        emit Changed(toJson(m_player->snapshot()));
        armQuitTimer();
    });
    armQuitTimer();
}

QString MusicService::toJson(const QVariantMap &map)
{
    return QString::fromUtf8(
        QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
}

void MusicService::armQuitTimer()
{
    if (m_player->idle())
        m_quitTimer.start();
    else
        m_quitTimer.stop();
}

// Every call counts as activity: a quiet service stays up for a moment after
// the app that talks to it.
QString MusicService::reply()
{
    armQuitTimer();
    return toJson(m_player->snapshot());
}

QString MusicService::Snapshot()
{
    return reply();
}

QString MusicService::PlayQueue(const QStringList &paths, int index)
{
    m_player->playQueue(paths, index);
    return reply();
}

QString MusicService::Toggle()
{
    m_player->toggle();
    return reply();
}

QString MusicService::Next()
{
    m_player->next();
    return reply();
}

QString MusicService::Previous()
{
    m_player->previous();
    return reply();
}

QString MusicService::SeekFraction(double fraction)
{
    m_player->seekFraction(fraction);
    return reply();
}

QString MusicService::AdjustVolume(double delta)
{
    m_player->adjustVolume(delta);
    return reply();
}

QString MusicService::SetOutput(const QString &selected)
{
    m_player->chooseOutput(selected);
    return reply();
}

QString MusicService::RefreshDevices()
{
    m_player->refreshDevices();
    return reply();
}

QString MusicService::ReleaseAudio()
{
    m_player->releaseAudio();
    return reply();
}
