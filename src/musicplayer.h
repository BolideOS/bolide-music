#ifndef MUSICPLAYER_H
#define MUSICPLAYER_H

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class AudioOutput;
class AudioSession;
class PlaybackBackend;

// What the user is listening to: a queue of files, the transport state and the
// audio path it plays through. It runs inside the headless music service, not
// in the app window, so playback survives the shell closing the app when the
// display turns off.
//
// "Parked" means the audio path was released (idle timeout, failure, output
// change): the next play brings it up again and resumes from where it was.
class MusicPlayer : public QObject
{
    Q_OBJECT

public:
    static const int kIdleReleaseMs = 60000;

    // None of the three is owned.
    MusicPlayer(AudioSession *session, AudioOutput *output,
                PlaybackBackend *backend, QObject *parent = nullptr);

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

signals:
    void changed();

private:
    QString currentPath() const;
    void begin();
    void playIndex(int index);
    void startPlayback();
    void park();
    void finished();
    void onSessionChanged();
    void onBackendFailed();

    AudioSession *m_session;
    AudioOutput *m_output;
    PlaybackBackend *m_backend;
    QTimer m_idleTimer;
    QStringList m_paths;
    int m_index = -1;
    // The user wants sound: playing, or waiting for the audio path to come up.
    bool m_wantPlay = false;
    bool m_parked = false;
    qint64 m_resumeMs = 0;
    qint64 m_pendingSeek = 0;
    QString m_notice;
};

#endif // MUSICPLAYER_H
