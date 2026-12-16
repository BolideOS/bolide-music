#include "musicplayer.h"

#include "audiooutput.h"
#include "audiosession.h"
#include "musiclibrary.h"
#include "playbackbackend.h"

#include <QFileInfo>
#include <QUrl>

#include <cmath>

MusicPlayer::MusicPlayer(AudioSession *session, AudioOutput *output,
                         PlaybackBackend *backend, QObject *parent)
    : QObject(parent), m_session(session), m_output(output), m_backend(backend)
{
    m_idleTimer.setSingleShot(true);
    m_idleTimer.setInterval(kIdleReleaseMs);
    connect(&m_idleTimer, &QTimer::timeout, this, &MusicPlayer::releaseAudio);

    connect(m_session, &AudioSession::stateChanged, this,
            &MusicPlayer::onSessionChanged);
    connect(m_output, &AudioOutput::selectedChanged, this, &MusicPlayer::changed);
    connect(m_output, &AudioOutput::devicesChanged, this, &MusicPlayer::changed);
    connect(m_output, &AudioOutput::volumeChanged, this, [this] {
        // Perceived loudness is roughly the cube root of amplitude; a square
        // keeps the low end usable on both the speaker and a headset.
        m_backend->setVolume(std::pow(m_output->volume(), 2));
        emit changed();
    });
    connect(m_backend, &PlaybackBackend::endOfMedia, this, &MusicPlayer::finished);
    connect(m_backend, &PlaybackBackend::loaded, this, [this] {
        if (m_pendingSeek > 0) {
            m_backend->seek(m_pendingSeek);
            m_pendingSeek = 0;
        }
    });
    connect(m_backend, &PlaybackBackend::failed, this, &MusicPlayer::onBackendFailed);
    m_backend->setVolume(std::pow(m_output->volume(), 2));
}

QString MusicPlayer::currentPath() const
{
    return m_index >= 0 && m_index < m_paths.size() ? m_paths.at(m_index) : QString();
}

bool MusicPlayer::idle() const
{
    return !m_wantPlay && m_session->state() != AudioSession::Starting
        && m_session->state() != AudioSession::Ready;
}

QVariantMap MusicPlayer::snapshot() const
{
    const QString path = currentPath();
    const bool hasSource = m_backend->hasSource();
    QVariantMap map;
    map.insert(QStringLiteral("wantPlay"), m_wantPlay);
    map.insert(QStringLiteral("connecting"),
               m_wantPlay && m_session->state() != AudioSession::Ready);
    map.insert(QStringLiteral("notice"), m_notice);
    map.insert(QStringLiteral("path"), path);
    map.insert(QStringLiteral("title"), path.isEmpty() ? QString()
        : MusicLibrary::titleFromBaseName(QFileInfo(path).completeBaseName()));
    map.insert(QStringLiteral("position"),
               hasSource ? m_backend->position() : m_resumeMs);
    map.insert(QStringLiteral("duration"), hasSource ? m_backend->duration() : 0);
    map.insert(QStringLiteral("volume"), m_output->volume());
    map.insert(QStringLiteral("selected"), m_output->selected());
    map.insert(QStringLiteral("selectedName"), m_output->selectedName());
    map.insert(QStringLiteral("bluetoothAvailable"), m_output->bluetoothAvailable());
    map.insert(QStringLiteral("devices"), m_output->devices());
    return map;
}

void MusicPlayer::startPlayback()
{
    const QString path = currentPath();
    if (path.isEmpty())
        return;
    m_pendingSeek = m_resumeMs;
    m_backend->setSource(QUrl::fromLocalFile(path));
    m_backend->play();
}

// Plays the current track from m_resumeMs, bringing the audio path up first if
// it is not.
void MusicPlayer::begin()
{
    if (currentPath().isEmpty())
        return;
    m_notice.clear();
    m_wantPlay = true;
    m_parked = false;
    m_idleTimer.stop();
    if (m_session->state() == AudioSession::Ready) {
        startPlayback();
    } else {
        m_backend->stop();
        m_session->start();
    }
    emit changed();
}

void MusicPlayer::playIndex(int index)
{
    if (index < 0 || index >= m_paths.size())
        return;
    m_index = index;
    m_resumeMs = 0;
    begin();
}

void MusicPlayer::playQueue(const QStringList &paths, int index)
{
    if (index < 0 || index >= paths.size())
        return;
    m_paths = paths;
    playIndex(index);
}

// Stops the player but remembers where it was, so the next play resumes.
void MusicPlayer::park()
{
    if (m_backend->hasSource() && m_backend->position() > 0)
        m_resumeMs = m_backend->position();
    m_backend->stop();
    m_backend->setSource(QUrl());
    m_wantPlay = false;
    m_parked = true;
}

void MusicPlayer::releaseAudio()
{
    m_idleTimer.stop();
    park();
    m_session->stop();
    emit changed();
}

void MusicPlayer::toggle()
{
    if (currentPath().isEmpty())
        return;
    const bool ready = m_session->state() == AudioSession::Ready;
    if (m_wantPlay) {
        if (ready && m_backend->hasSource()) {
            m_backend->pause();
            m_wantPlay = false;
            m_idleTimer.start();
        } else {
            // Cancel while still connecting.
            m_wantPlay = false;
            m_session->stop();
            m_parked = true;
        }
    } else if (ready && m_backend->hasSource() && !m_parked) {
        m_wantPlay = true;
        m_idleTimer.stop();
        m_backend->play();
    } else {
        begin();
        return;
    }
    emit changed();
}

void MusicPlayer::previous()
{
    if (m_backend->position() > 3000 || m_index <= 0) {
        if (m_backend->hasSource())
            m_backend->seek(0);
        else
            m_resumeMs = 0;
        emit changed();
    } else {
        playIndex(m_index - 1);
    }
}

void MusicPlayer::next()
{
    if (m_index + 1 < m_paths.size())
        playIndex(m_index + 1);
}

void MusicPlayer::finished()
{
    if (m_index + 1 < m_paths.size()) {
        playIndex(m_index + 1);
        return;
    }
    m_backend->stop();
    m_backend->setSource(QUrl());
    m_resumeMs = 0;
    m_wantPlay = false;
    m_idleTimer.start();
    emit changed();
}

void MusicPlayer::seekFraction(qreal fraction)
{
    if (m_backend->hasSource() && m_backend->seekable() && m_backend->duration() > 0) {
        m_backend->seek(qRound64(qBound<qreal>(0, fraction, 1) * m_backend->duration()));
        emit changed();
    }
}

void MusicPlayer::adjustVolume(qreal delta)
{
    m_output->adjustVolume(delta);
}

void MusicPlayer::chooseOutput(const QString &selected)
{
    if (selected == m_output->selected())
        return;
    releaseAudio();
    m_output->setSelected(selected);
}

void MusicPlayer::refreshDevices()
{
    m_output->refreshDevices();
}

void MusicPlayer::onSessionChanged()
{
    if (m_session->state() == AudioSession::Ready) {
        if (m_wantPlay)
            startPlayback();
    } else if (m_session->state() == AudioSession::Failed) {
        park();
        m_notice = m_session->error();
    }
    emit changed();
}

void MusicPlayer::onBackendFailed()
{
    park();
    m_notice = QStringLiteral("play");
    m_idleTimer.start();
    emit changed();
}
