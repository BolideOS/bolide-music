/*
 * Client for the powerd audio lease API.
 *
 * The audio stack (PulseAudio + ADSP) is demand-gated off to save battery.
 * While at least one lease exists powerd keeps it running; it stops it again
 * once the last lease is released, expires, or its holder leaves the bus.
 *
 * Nothing here polls: the renewal timer is single-shot and only runs while a
 * lease is held. All D-Bus traffic is asynchronous and every failure
 * (powerd absent, ok:false, malformed JSON) is handled quietly.
 */

#ifndef POWERDAUDIOLEASE_H
#define POWERDAUDIOLEASE_H

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <functional>

class AudioLeaseTransport : public QObject
{
    Q_OBJECT

public:
    using Done = std::function<void(const QString &reply, bool failed)>;

    explicit AudioLeaseTransport(QObject *parent = nullptr) : QObject(parent) {}

    // Sends a ProfileManager method call; `done` (may be empty) receives the
    // JSON reply string, or failed=true when the call could not be made.
    virtual void call(const QString &method, const QVariantList &args,
                      Done done) = 0;
};

class PowerdBusAudioLeaseTransport : public AudioLeaseTransport
{
    Q_OBJECT

public:
    static const char *service();
    static const char *path();
    static const char *interface();

    // Defaults to the system bus; the connection is only touched on first use.
    explicit PowerdBusAudioLeaseTransport(
        const QDBusConnection &bus = QDBusConnection::systemBus(),
        QObject *parent = nullptr);

    void call(const QString &method, const QVariantList &args,
              Done done) override;

private:
    QDBusConnection m_bus;
};

class PowerdAudioLease : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool held READ held NOTIFY heldChanged)

public:
    enum State { Idle, Acquiring, Held };
    Q_ENUM(State)

    // Takes ownership of the transport. `kind` selects the powerd lease API:
    // "Audio" calls AcquireAudioLease/RenewAudioLease/ReleaseAudioLease, "Wake"
    // the CPU-only AcquireWakeLease/RenewWakeLease/ReleaseWakeLease.
    explicit PowerdAudioLease(AudioLeaseTransport *transport,
                              const QString &kind = QStringLiteral("Audio"),
                              QObject *parent = nullptr);
    ~PowerdAudioLease() override;

    State state() const { return m_state; }
    bool held() const { return m_state == Held; }
    QString leaseId() const { return m_leaseId; }
    bool renewTimerActive() const { return m_renewTimer.isActive(); }
    // True when the last lease ended because powerd found nothing playing.
    bool idleRevoked() const { return m_idleRevoked; }

    // No-op unless idle. Asynchronous; heldChanged(true) follows on success.
    void acquire(const QString &purpose, int ttlMs);
    // Safe in any state; a lease still being acquired is released as soon as
    // powerd answers.
    void release();

signals:
    void heldChanged(bool held);
    void acquireFailed();

private:
    void startAcquire();
    void onAcquireReply(quint64 generation, const QString &reply, bool failed);
    void onRenewReply(quint64 generation, const QString &reply, bool failed);
    void renew();
    void sendRelease(const QString &leaseId);
    void setIdle();

    AudioLeaseTransport *m_transport;
    QString m_kind;
    QTimer m_renewTimer;
    State m_state = Idle;
    QString m_leaseId;
    QString m_purpose;
    int m_requestedTtlMs = 0;
    int m_ttlMs = 0;
    int m_reacquireLeft = 0;
    bool m_idleRevoked = false;
    bool m_released = false;
    quint64 m_generation = 0;
};

#endif
