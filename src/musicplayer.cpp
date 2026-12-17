#include "musicplayer.h"

#include "audiooutput.h"
#include "audiosession.h"
#include "musiclibrary.h"
#include "playbackbackend.h"
#include "resumestore.h"

#include <QDir>
#include <QFile>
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

    // Runs only while a song plays: pausing or parking stops it.
    m_saveTimer.setInterval(kSaveIntervalMs);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { savePlace(false); });

    // Runs for a moment after a song starts at a saved place.
    m_seekCheck.setSingleShot(true);
    m_seekCheck.setInterval(kSeekCheckMs);
    connect(&m_seekCheck, &QTimer::timeout, this, &MusicPlayer::verifySeek);

    connect(m_session, &AudioSession::stateChanged, this,
            &MusicPlayer::onSessionChanged);
    // powerd reclaimed an unused audio stack: park where the song was left.
    connect(m_session, &AudioSession::reclaimed, this, [this] {
        m_idleTimer.stop();
        park();
        emit changed();
    });
    connect(m_output, &AudioOutput::outputLost, this, &MusicPlayer::onOutputLost);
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
            m_seekTarget = m_pendingSeek;
            m_pendingSeek = 0;
            m_seekTries = 0;
            m_backend->seek(m_seekTarget);
            m_seekCheck.start();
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
    map.insert(QStringLiteral("duration"),
               hasSource ? m_backend->duration()
                         : (m_store && !path.isEmpty() ? m_store->durationMs(path) : 0));
    map.insert(QStringLiteral("volume"), m_output->volume());
    map.insert(QStringLiteral("selected"), m_output->selected());
    map.insert(QStringLiteral("selectedName"), m_output->selectedName());
    map.insert(QStringLiteral("bluetoothAvailable"), m_output->bluetoothAvailable());
    map.insert(QStringLiteral("devices"), m_output->devices());
    map.insert(QStringLiteral("savedRevision"), m_savedRevision);
    map.insert(QStringLiteral("libraryRevision"), m_libraryRevision);
    return map;
}

void MusicPlayer::startPlayback()
{
    const QString path = currentPath();
    if (path.isEmpty())
        return;
    m_seekCheck.stop();
    m_pendingSeek = m_resumeMs;
    m_floorMs = m_resumeMs;
    m_backend->setSource(QUrl::fromLocalFile(path));
    m_backend->play();
    m_saveTimer.start();
}

// The decoder can drop a seek made while it is still settling, which starts the
// song from 0 instead of the saved place; ask again until it has moved.
void MusicPlayer::verifySeek()
{
    if (m_seekTarget <= 0 || !m_backend->hasSource())
        return;
    if (m_backend->position() + kSeekSlackMs >= m_seekTarget)
        return;
    if (++m_seekTries > kSeekRetries)
        return;
    m_backend->seek(m_seekTarget);
    m_seekCheck.start();
}

// Where the current song is, in ms, as far as the backend can tell.
qint64 MusicPlayer::currentPosition()
{
    if (!m_backend->hasSource())
        return m_resumeMs;
    const qint64 position = m_backend->position();
    if (m_floorMs > 0) {
        if (position + 1500 < m_floorMs)
            return m_floorMs;
        m_floorMs = 0;
    }
    return position;
}

// Keeps the place of the current song. An `event` save (pause, stop, change of
// song, seek) bumps the revision the app watches to refresh its list; the
// periodic one does not.
void MusicPlayer::savePlace(bool event, qint64 positionMs)
{
    const QString path = currentPath();
    if (!m_store || path.isEmpty())
        return;
    const qint64 position = positionMs >= 0 ? positionMs : currentPosition();
    const qint64 duration = m_backend->hasSource() ? m_backend->duration() : 0;
    if (m_store->save(path, position, duration) && event)
        ++m_savedRevision;
}

// Moves within the current song and keeps the new place.
void MusicPlayer::seekTo(qint64 target)
{
    m_seekCheck.stop();
    if (m_backend->hasSource()) {
        const qint64 now = m_backend->position();
        m_backend->seek(target);
        // A forward seek reads the old place for a moment.
        m_floorMs = target > now ? target : 0;
    } else {
        m_resumeMs = target;
    }
    savePlace(true, target);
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

// Starts the song at `index`: from where it was left when the user chose it,
// from the beginning when the player moved on to it by itself.
void MusicPlayer::playIndex(int index, bool resume)
{
    if (index < 0 || index >= m_paths.size())
        return;
    m_index = index;
    m_floorMs = 0;
    m_resumeMs = resume && m_store ? m_store->resumeMs(currentPath()) : 0;
    begin();
}

void MusicPlayer::playQueue(const QStringList &paths, int index)
{
    if (index < 0 || index >= paths.size())
        return;
    savePlace(true);
    m_paths = paths;
    playIndex(index, true);
}

// Stops the player but remembers where it was, so the next play resumes.
void MusicPlayer::park()
{
    m_saveTimer.stop();
    m_seekCheck.stop();
    const qint64 position = currentPosition();
    if (m_backend->hasSource() && position > 0)
        m_resumeMs = position;
    savePlace(true, position);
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
            m_saveTimer.stop();
            savePlace(true);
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
        m_saveTimer.start();
    } else {
        begin();
        return;
    }
    emit changed();
}

void MusicPlayer::previous()
{
    if (m_backend->position() > 3000 || m_index <= 0) {
        seekTo(0);
        emit changed();
    } else {
        savePlace(true);
        playIndex(m_index - 1, false);
    }
}

void MusicPlayer::next()
{
    if (m_index + 1 < m_paths.size()) {
        savePlace(true);
        playIndex(m_index + 1, false);
    }
}

void MusicPlayer::finished()
{
    // A song that played to its end starts over the next time.
    if (m_store && !currentPath().isEmpty() && m_store->clear(currentPath()))
        ++m_savedRevision;
    m_floorMs = 0;
    m_seekCheck.stop();
    if (m_index + 1 < m_paths.size()) {
        playIndex(m_index + 1, false);
        return;
    }
    m_saveTimer.stop();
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
        seekTo(qRound64(qBound<qreal>(0, fraction, 1) * m_backend->duration()));
        emit changed();
    }
}

bool MusicPlayer::deleteTrack(const QString &path)
{
    if (m_musicDir.isEmpty() || !MusicLibrary::isTrackPath(m_musicDir, path))
        return false;
    const QString target = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const int queued = m_paths.indexOf(target);
    if (queued >= 0) {
        const bool playing = queued == m_index;
        m_paths.removeAt(queued);
        if (playing) {
            m_index = -1;
            m_resumeMs = 0;
            m_floorMs = 0;
            m_pendingSeek = 0;
            releaseAudio();
        } else if (queued < m_index) {
            --m_index;
        }
    }
    if (QFileInfo::exists(target) && !QFile::remove(target))
        return false;
    if (m_store)
        m_store->clear(target);
    // An album folder with nothing left in it goes too.
    const QDir folder = QFileInfo(target).dir();
    if (folder.absolutePath() != QDir(m_musicDir).absolutePath())
        QDir(m_musicDir).rmdir(folder.dirName());
    ++m_savedRevision;
    ++m_libraryRevision;
    emit changed();
    return true;
}

void MusicPlayer::adjustVolume(qreal delta)
{
    m_output->adjustVolume(delta);
}

void MusicPlayer::chooseOutput(const QString &selected)
{
    if (selected == m_output->selected())
        return;
    const bool up = m_session->state() == AudioSession::Starting
        || m_session->state() == AudioSession::Ready;
    if (!up) {
        releaseAudio();
        m_output->setSelected(selected);
        return;
    }
    // The audio stack stays up across the switch. Releasing the lease stops
    // PulseAudio, which drops a connected Bluetooth speaker and leaves the
    // song silent until the stack is brought back.
    const bool resume = m_wantPlay;
    park();
    m_output->setSelected(selected);
    m_session->reprepare();
    if (resume) {
        m_wantPlay = true;
        m_parked = false;
        m_idleTimer.stop();
    } else {
        m_idleTimer.start();
    }
    emit changed();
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

void MusicPlayer::onOutputLost()
{
    if (m_output->selected() == AudioOutput::kSpeaker)
        return;
    chooseOutput(AudioOutput::kSpeaker);
    m_notice = QStringLiteral("fell-back");
    emit changed();
}

void MusicPlayer::onBackendFailed()
{
    park();
    m_notice = QStringLiteral("play");
    m_idleTimer.start();
    emit changed();
}
