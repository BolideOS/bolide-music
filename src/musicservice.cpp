#include "musicservice.h"

#include "musicplayer.h"
#include "uploadsession.h"

#include <QJsonDocument>
#include <QJsonObject>

MusicService::MusicService(MusicPlayer *player, QObject *parent)
    : QObject(parent), m_player(player)
{
    m_quitTimer.setSingleShot(true);
    m_quitTimer.setInterval(kQuitIdleMs);
    connect(&m_quitTimer, &QTimer::timeout, this, &MusicService::quitRequested);
    connect(m_player, &MusicPlayer::changed, this, [this] {
        emit Changed(currentJson());
        armQuitTimer();
    });
    armQuitTimer();
}

void MusicService::setUpload(UploadSession *upload)
{
    m_upload = upload;
    if (!m_upload)
        return;
    connect(m_upload, &UploadSession::changed, this, [this] {
        emit Changed(currentJson());
        armQuitTimer();
    });
    armQuitTimer();
}

QString MusicService::currentJson() const
{
    QVariantMap state = m_player->snapshot();
    if (m_upload)
        state.insert(QStringLiteral("upload"), m_upload->snapshot());
    return toJson(state);
}

QString MusicService::toJson(const QVariantMap &map)
{
    return QString::fromUtf8(
        QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
}

void MusicService::armQuitTimer()
{
    const bool uploading = m_upload && m_upload->active();
    if (m_player->idle() && !uploading)
        m_quitTimer.start();
    else
        m_quitTimer.stop();
}

// Every call counts as activity: a quiet service stays up for a moment after
// the app that talks to it.
QString MusicService::reply()
{
    armQuitTimer();
    return currentJson();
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

QString MusicService::DeleteTrack(const QString &path)
{
    m_player->deleteTrack(path);
    return reply();
}

QString MusicService::StartUpload()
{
    if (m_upload)
        m_upload->start();
    return reply();
}

QString MusicService::StopUpload()
{
    if (m_upload)
        m_upload->stop();
    return reply();
}
