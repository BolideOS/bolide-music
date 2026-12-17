#ifndef MUSICPLAYER_H
#define MUSICPLAYER_H

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class AudioOutput;
class AudioSession;
class PlaybackBackend;
class ResumeStore;

// What the user is listening to: a queue of files, the transport state and the
// audio path it plays through. It runs inside the headless music service, not
// in the app window, so playback survives the shell closing the app when the
// display turns off.
//
// "Parked" means the audio path was released (idle timeout, failure, output
// change): the next play brings it up again and resumes from where it was.
//
// When the selected Bluetooth speaker goes away, the player falls back to the
// watch speaker: the selection changes to it, the audio stack stays up, a song
// that was playing carries on from the same place, and the notice says so.
//
// With a ResumeStore the place of every song is kept across restarts: it is
// saved when playback pauses or stops, when the song changes, when the user
// seeks and every kSaveIntervalMs while playing. Choosing a song resumes it
// where it was left; next, previous and the end of a song start the next song
// from the beginning.
class MusicPlayer : public QObject
{
    Q_OBJECT

public:
    static const int kIdleReleaseMs = 60000;
    static const int kSaveIntervalMs = 30000;
    static const int kSeekCheckMs = 400;
    static const int kSeekRetries = 8;
    static const int kSeekSlackMs = 1500;

    // None of the three is owned.
    MusicPlayer(AudioSession *session, AudioOutput *output,
                PlaybackBackend *backend, QObject *parent = nullptr);

    // Not owned. Without one, places are not kept.
    void setResumeStore(ResumeStore *store) { m_store = store; }
    // The directory the songs live in; only files inside it can be deleted.
    void setMusicDirectory(const QString &directory) { m_musicDir = directory; }
    void setSaveIntervalMs(int ms) { m_saveTimer.setInterval(ms); }

    // Everything the app shows, as plain values. `notice` is an error code
    // (the app turns it into text), empty when there is none.
    QVariantMap snapshot() const;

    // True when nothing is playing and the audio path is down.
    bool idle() const;

    void setIdleReleaseMs(int ms) { m_idleTimer.setInterval(ms); }

    void playQueue(const QStringList &paths, int index);
    void toggle();
    void next();
    void previous();
    void seekFraction(qreal fraction);
    void adjustVolume(qreal delta);
    void chooseOutput(const QString &selected);
    void refreshDevices();
    void releaseAudio();
    // Removes a song from the watch for good: stops it if it is playing, takes
    // it out of the queue and forgets its place. Returns false for a file
    // that is not a song in the music directory.
    bool deleteTrack(const QString &path);

signals:
    void changed();

private:
    QString currentPath() const;
    void begin();
    void playIndex(int index, bool resume);
    void startPlayback();
    void verifySeek();
    void park();
    void finished();
    void onSessionChanged();
    void onBackendFailed();
    void onOutputLost();
    qint64 currentPosition();
    void savePlace(bool event, qint64 positionMs = -1);
    void seekTo(qint64 target);

    AudioSession *m_session;
    AudioOutput *m_output;
    PlaybackBackend *m_backend;
    ResumeStore *m_store = nullptr;
    QString m_musicDir;
    QTimer m_idleTimer;
    QTimer m_saveTimer;
    QTimer m_seekCheck;
    QStringList m_paths;
    int m_index = -1;
    // The user wants sound: playing, or waiting for the audio path to come up.
    bool m_wantPlay = false;
    bool m_parked = false;
    qint64 m_resumeMs = 0;
    qint64 m_pendingSeek = 0;
    qint64 m_seekTarget = 0;
    int m_seekTries = 0;
    // Until the backend reports a place at least this far, the place to save is
    // this one: the backend still reads 0 for a moment after loading a song or
    // seeking forward, and saving that would lose the user's place.
    qint64 m_floorMs = 0;
    int m_savedRevision = 0;
    int m_libraryRevision = 0;
    QString m_notice;
};

#endif // MUSICPLAYER_H
