#include "uploadsession.h"

#include "powerdaudiolease.h"
#include "uploadnetwork.h"
#include "uploadserver.h"

#include <QRandomGenerator>

UploadSession::UploadSession(UploadServer *server, UploadNetwork *network,
                             PowerdAudioLease *wakeLease, QObject *parent)
    : QObject(parent), m_server(server), m_network(network), m_wake(wakeLease)
{
    m_idle.setSingleShot(true);
    m_idle.setInterval(kIdleStopMs);
    m_limit.setSingleShot(true);
    m_limit.setInterval(kMaxSessionMs);
    connect(&m_idle, &QTimer::timeout, this, [this] { fail(QStringLiteral("idle")); });
    connect(&m_limit, &QTimer::timeout, this, [this] { fail(QStringLiteral("limit")); });

    connect(m_server, &UploadServer::activity, this, [this] {
        if (active())
            m_idle.start();
    });
    connect(m_server, &UploadServer::libraryChanged, this, [this] {
        ++m_revision;
        emit libraryChanged();
        emit changed();
    });
    connect(m_network, &UploadNetwork::addressReady, this,
            &UploadSession::onAddressReady);
    connect(m_network, &UploadNetwork::addressLost, this,
            &UploadSession::onAddressLost);
    connect(m_network, &UploadNetwork::failed, this, &UploadSession::fail);
    connect(m_wake, &PowerdAudioLease::acquireFailed, this, [this] {
        if (active())
            fail(QStringLiteral("power"));
    });
}

UploadSession::~UploadSession()
{
    if (active())
        shutDown();
}

QVariantMap UploadSession::snapshot() const
{
    static const char *const names[] = {"off", "starting", "waiting", "ready",
                                        "error"};
    return {{QStringLiteral("state"), QString::fromLatin1(names[m_state])},
            {QStringLiteral("url"), m_url},
            {QStringLiteral("pin"), m_pin},
            {QStringLiteral("error"), m_error},
            {QStringLiteral("revision"), m_revision}};
}

void UploadSession::start()
{
    if (active())
        return;
    m_error.clear();
    m_url.clear();
    m_pin = QStringLiteral("%1").arg(
        QRandomGenerator::system()->bounded(1000000), 6, 10, QLatin1Char('0'));
    m_server->setPin(m_pin);
    m_idle.start();
    m_limit.start();
    setState(Starting);
    // Without the wake lease the watch would suspend with the screen off and
    // the page would stop answering.
    m_wake->acquire(QStringLiteral("upload"), kLeaseTtlMs);
    m_network->start();
}

void UploadSession::stop()
{
    if (m_state == Off)
        return;
    shutDown();
    m_error.clear();
    setState(Off);
}

void UploadSession::fail(const QString &reason)
{
    if (!active())
        return;
    shutDown();
    m_error = reason;
    setState(Error);
}

void UploadSession::onAddressReady(const QString &address)
{
    if (!active())
        return;
    if (!m_server->listening() && !m_server->start()) {
        fail(QStringLiteral("server"));
        return;
    }
    m_url = QStringLiteral("http://%1:%2/").arg(address).arg(m_server->port());
    m_idle.start();
    setState(Ready);
}

void UploadSession::onAddressLost()
{
    if (m_state != Ready)
        return;
    m_url.clear();
    setState(Waiting);
}

// Hands back the radio, the wake lease and the port.
void UploadSession::shutDown()
{
    m_idle.stop();
    m_limit.stop();
    m_server->stop();
    m_network->stop();
    m_wake->release();
    m_url.clear();
    m_pin.clear();
}

void UploadSession::setState(State state)
{
    m_state = state;
    emit changed();
}
