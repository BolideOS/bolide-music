#ifndef UPLOADSESSION_H
#define UPLOADSESSION_H

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

class PowerdAudioLease;
class UploadNetwork;
class UploadServer;

// One "add songs over Wi-Fi" run: turns Wi-Fi on, keeps the CPU awake, serves
// the upload page, and puts everything back when it ends. It ends by itself
// after a few quiet minutes, so a forgotten session cannot drain the battery.
//
// off -> starting (radio and lease coming up) -> ready (URL and PIN shown)
// ready <-> waiting (the address went away) ; any state -> error (with a
// reason code for the UI) ; stop() -> off.
class UploadSession : public QObject
{
    Q_OBJECT

public:
    enum State { Off, Starting, Waiting, Ready, Error };
    Q_ENUM(State)

    static constexpr int kIdleStopMs = 5 * 60 * 1000;
    static constexpr int kMaxSessionMs = 30 * 60 * 1000;
    static constexpr int kLeaseTtlMs = 60 * 1000;

    // None of these is owned.
    UploadSession(UploadServer *server, UploadNetwork *network,
                  PowerdAudioLease *wakeLease, QObject *parent = nullptr);
    ~UploadSession() override;

    State state() const { return m_state; }
    bool active() const { return m_state != Off && m_state != Error; }
    void setIdleStopMs(int ms) { m_idle.setInterval(ms); }
    void setMaxSessionMs(int ms) { m_limit.setInterval(ms); }

    // {state, url, pin, error, revision}
    QVariantMap snapshot() const;

    void start();
    void stop();

signals:
    void changed();
    // A song was added or deleted (the library should be rescanned).
    void libraryChanged();

private:
    void onAddressReady(const QString &address);
    void onAddressLost();
    void fail(const QString &reason);
    void shutDown();
    void setState(State state);

    UploadServer *m_server;
    UploadNetwork *m_network;
    PowerdAudioLease *m_wake;
    QTimer m_idle;
    QTimer m_limit;
    State m_state = Off;
    QString m_url;
    QString m_pin;
    QString m_error;
    int m_revision = 0;
};

#endif // UPLOADSESSION_H
