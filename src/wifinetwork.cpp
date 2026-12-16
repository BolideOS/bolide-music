#include "wifinetwork.h"

#include <QDBusMessage>
#include <QDBusConnection>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QPointer>

namespace {

const QString kMceService = QStringLiteral("com.nokia.mce");
const QString kMceRequestPath = QStringLiteral("/com/nokia/mce/request");
const QString kMceRequestInterface = QStringLiteral("com.nokia.mce.request");
const int kMceTimeoutMs = 5000;

} // namespace

WifiNetwork::WifiNetwork(const QString &interfaceName, QObject *parent)
    : UploadNetwork(parent), m_interface(interfaceName)
{
    connect(&m_tick, &QTimer::timeout, this, &WifiNetwork::onTick);
}

WifiNetwork::~WifiNetwork()
{
    stop();
}

void WifiNetwork::start()
{
    if (m_running)
        return;
    m_running = true;
    m_turnedOn = false;
    m_wasReady = false;
    m_address.clear();
    const quint64 generation = ++m_generation;
    QPointer<WifiNetwork> self(this);

    queryStates([self, generation](bool ok, quint32 states) {
        if (!self || self->m_generation != generation)
            return;
        if (!ok) {
            self->fail(QStringLiteral("radio"));
            return;
        }
        // Airplane mode means every radio stays off, whatever the policy.
        if (!(states & kMasterBit)) {
            self->fail(QStringLiteral("airplane"));
            return;
        }
        if (states & kWifiBit) {
            self->startWaiting();
            return;
        }
        // Remembered before the reply so that stop() still turns it off again.
        self->m_turnedOn = true;
        self->changeStates(kWifiBit, kWifiBit, [self, generation](bool changed) {
            if (!self || self->m_generation != generation)
                return;
            if (changed)
                self->startWaiting();
            else
                self->fail(QStringLiteral("radio"));
        });
    });
}

void WifiNetwork::stop()
{
    m_tick.stop();
    m_running = false;
    ++m_generation;
    m_address.clear();
    if (m_turnedOn) {
        m_turnedOn = false;
        changeStates(0, kWifiBit, ChangeDone());
    }
}

void WifiNetwork::fail(const QString &reason)
{
    stop();
    emit failed(reason);
}

void WifiNetwork::startWaiting()
{
    m_waited.start();
    m_tick.start(m_waitPollMs);
    onTick();
}

void WifiNetwork::onTick()
{
    if (!m_running)
        return;
    const QString address = currentAddress();
    if (!address.isEmpty()) {
        if (address != m_address) {
            m_address = address;
            m_wasReady = true;
            m_tick.start(m_watchPollMs);
            emit addressReady(address);
        }
        return;
    }
    if (!m_wasReady) {
        if (m_waited.hasExpired(m_joinTimeoutMs))
            fail(QStringLiteral("no-network"));
        return;
    }
    // The address went away. Airplane mode explains it; anything else may
    // come back by itself, so keep looking until the session gives up.
    if (!m_address.isEmpty()) {
        m_address.clear();
        m_tick.start(m_waitPollMs);
        emit addressLost();
        checkAirplane();
    }
}

void WifiNetwork::checkAirplane()
{
    const quint64 generation = m_generation;
    QPointer<WifiNetwork> self(this);
    queryStates([self, generation](bool ok, quint32 states) {
        if (!self || self->m_generation != generation)
            return;
        if (ok && !(states & kMasterBit))
            self->fail(QStringLiteral("airplane"));
    });
}

void WifiNetwork::queryStates(StatesDone done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        kMceService, kMceRequestPath, kMceRequestInterface,
        QStringLiteral("get_radio_states"));
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, kMceTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [watcher, done](QDBusPendingCallWatcher *) {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();
        const bool ok = reply.type() == QDBusMessage::ReplyMessage
            && reply.arguments().size() == 1;
        done(ok, ok ? reply.arguments().at(0).toUInt() : 0);
    });
}

void WifiNetwork::changeStates(quint32 states, quint32 mask, ChangeDone done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        kMceService, kMceRequestPath, kMceRequestInterface,
        QStringLiteral("req_radio_states_change"));
    message << QVariant::fromValue(uint(states))
            << QVariant::fromValue(uint(mask));
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, kMceTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [watcher, done](QDBusPendingCallWatcher *) {
        const bool ok = watcher->reply().type() == QDBusMessage::ReplyMessage;
        watcher->deleteLater();
        if (done)
            done(ok);
    });
}

QString WifiNetwork::currentAddress() const
{
    const QNetworkInterface iface = QNetworkInterface::interfaceFromName(m_interface);
    if (!iface.isValid()
        || !(iface.flags() & QNetworkInterface::IsUp)
        || !(iface.flags() & QNetworkInterface::IsRunning))
        return QString();
    const auto entries = iface.addressEntries();
    for (const QNetworkAddressEntry &entry : entries) {
        const QHostAddress ip = entry.ip();
        if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback())
            continue;
        if ((ip.toIPv4Address() >> 16) == 0xA9FE) // 169.254/16
            continue;
        return ip.toString();
    }
    return QString();
}
