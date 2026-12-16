#ifndef WIFINETWORK_H
#define WIFINETWORK_H

#include "uploadnetwork.h"

#include <QElapsedTimer>
#include <QTimer>

#include <functional>

// Joins nothing itself: it switches the Wi-Fi radio on through MCE (the same
// path as the quick-panel tile, so airplane mode and the radio policy apply),
// then waits for connman to give wlan0 an address from a network the user
// joined in Settings. It gives the radio back only if it switched it on.
class WifiNetwork : public UploadNetwork
{
    Q_OBJECT

public:
    static constexpr quint32 kMasterBit = 1u << 0;
    static constexpr quint32 kWifiBit = 1u << 2;
    static constexpr int kWaitPollMs = 1000;
    static constexpr int kWatchPollMs = 5000;
    static constexpr int kJoinTimeoutMs = 45000;

    explicit WifiNetwork(const QString &interfaceName = QStringLiteral("wlan0"),
                         QObject *parent = nullptr);
    ~WifiNetwork() override;

    void setJoinTimeoutMs(int ms) { m_joinTimeoutMs = ms; }
    void setPollIntervalsMs(int waitMs, int watchMs)
    {
        m_waitPollMs = waitMs;
        m_watchPollMs = watchMs;
    }

    void start() override;
    void stop() override;

protected:
    using StatesDone = std::function<void(bool ok, quint32 states)>;
    using ChangeDone = std::function<void(bool ok)>;

    // The three things that touch the system; tests replace them.
    virtual void queryStates(StatesDone done);
    virtual void changeStates(quint32 states, quint32 mask, ChangeDone done);
    // The interface's IPv4 address that is not link-local, or an empty string.
    virtual QString currentAddress() const;

private:
    void startWaiting();
    void onTick();
    void checkAirplane();
    void fail(const QString &reason);

    QString m_interface;
    QTimer m_tick;
    QElapsedTimer m_waited;
    int m_joinTimeoutMs = kJoinTimeoutMs;
    int m_waitPollMs = kWaitPollMs;
    int m_watchPollMs = kWatchPollMs;
    QString m_address;
    bool m_running = false;
    bool m_turnedOn = false;
    bool m_wasReady = false;
    quint64 m_generation = 0;
};

#endif // WIFINETWORK_H
