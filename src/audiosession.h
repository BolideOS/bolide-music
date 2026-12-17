#ifndef AUDIOSESSION_H
#define AUDIOSESSION_H

#include <QObject>
#include <QString>
#include <QTimer>

class AudioOutput;
class PowerdAudioLease;

// Brings the audio path up for playback and tears it down again.
//
// start() takes a powerd audio lease (powerd runs PulseAudio only while one
// exists), waits for PulseAudio to answer, then lets AudioOutput connect and
// select the output. The lease is renewed for as long as the session is up and
// is released by stop() or when the app exits. Nothing is polled while idle.
class AudioSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(AudioOutput *output READ output CONSTANT)

public:
    enum State { Idle, Starting, Ready, Failed };
    Q_ENUM(State)

    static const int kLeaseTtlMs = 90000;

    // Neither object is owned.
    AudioSession(PowerdAudioLease *lease, AudioOutput *output,
                 QObject *parent = nullptr);

    State state() const { return m_state; }
    QString error() const { return m_error; }
    AudioOutput *output() const { return m_output; }

    // No-op while starting or ready. A failed session may be started again.
    Q_INVOKABLE void start();
    // Releases the lease; safe in any state.
    Q_INVOKABLE void stop();
    // Runs the output step again after the selected output changed, keeping
    // the lease. Dropping it stops PulseAudio, which takes a connected
    // Bluetooth speaker down with it. No-op unless starting or ready.
    void reprepare();

signals:
    void stateChanged();
    // powerd took the lease back from a ready session that had nothing
    // playing; the session is idle again and nothing failed.
    void reclaimed();

private:
    void onHeldChanged(bool held);
    void pollPulse();
    void fail(const QString &error);
    void setState(State state, const QString &error = QString());

    PowerdAudioLease *m_lease;
    AudioOutput *m_output;
    QTimer m_pulsePoll;
    State m_state = Idle;
    QString m_error;
    int m_pulsePollsLeft = 0;
    quint64 m_generation = 0;
};

#endif // AUDIOSESSION_H
