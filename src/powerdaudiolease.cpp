#include "powerdaudiolease.h"

#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

namespace {

const int kCallTimeoutMs = 5000;
const int kMinRenewMs = 250;

struct LeaseReply {
    bool ok = false;
    QString leaseId;
    QString reason;
    int ttlMs = 0;
};

// Anything that is not a JSON object with ok:true is a refusal.
LeaseReply parseLeaseReply(const QString &json)
{
    LeaseReply reply;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return reply;
    const QJsonObject object = doc.object();
    reply.ok = object.value(QStringLiteral("ok")).toBool(false);
    reply.leaseId = object.value(QStringLiteral("leaseId")).toString();
    reply.reason = object.value(QStringLiteral("reason")).toString();
    reply.ttlMs = object.value(QStringLiteral("ttlMs")).toInt(0);
    return reply;
}

} // namespace

const char *PowerdBusAudioLeaseTransport::service()
{
    return "org.bolideos.powerd";
}

const char *PowerdBusAudioLeaseTransport::path()
{
    return "/org/bolideos/powerd";
}

const char *PowerdBusAudioLeaseTransport::interface()
{
    return "org.bolideos.powerd.ProfileManager";
}

PowerdBusAudioLeaseTransport::PowerdBusAudioLeaseTransport(
    const QDBusConnection &bus, QObject *parent)
    : AudioLeaseTransport(parent), m_bus(bus)
{
}

void PowerdBusAudioLeaseTransport::call(const QString &method,
                                        const QVariantList &args, Done done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(service()), QString::fromLatin1(path()),
        QString::fromLatin1(interface()), method);
    message.setArguments(args);
    // Never start powerd just because the player asked for audio.
    message.setAutoStartService(false);

    auto *watcher = new QDBusPendingCallWatcher(
        m_bus.asyncCall(message, kCallTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [watcher, done](QDBusPendingCallWatcher *) {
                QDBusPendingReply<QString> reply = *watcher;
                watcher->deleteLater();
                if (!done)
                    return;
                if (reply.isError() || reply.count() < 1)
                    done(QString(), true);
                else
                    done(reply.value(), false);
            });
}

PowerdAudioLease::PowerdAudioLease(AudioLeaseTransport *transport,
                                   const QString &kind, QObject *parent)
    : QObject(parent), m_transport(transport), m_kind(kind)
{
    m_transport->setParent(this);
    m_renewTimer.setSingleShot(true);
    connect(&m_renewTimer, &QTimer::timeout, this, &PowerdAudioLease::renew);
}

PowerdAudioLease::~PowerdAudioLease()
{
    release();
}

void PowerdAudioLease::acquire(const QString &purpose, int ttlMs)
{
    if (m_state != Idle)
        return;
    m_purpose = purpose;
    m_requestedTtlMs = ttlMs;
    m_reacquireLeft = 1;
    m_idleRevoked = false;
    startAcquire();
}

void PowerdAudioLease::startAcquire()
{
    m_state = Acquiring;
    const quint64 generation = ++m_generation;
    QPointer<PowerdAudioLease> self(this);
    m_transport->call(
        QStringLiteral("Acquire%1Lease").arg(m_kind),
        {m_purpose, m_requestedTtlMs},
        [self, generation](const QString &reply, bool failed) {
            if (self)
                self->onAcquireReply(generation, reply, failed);
        });
}

void PowerdAudioLease::onAcquireReply(quint64 generation, const QString &reply,
                                      bool failed)
{
    const LeaseReply parsed = failed ? LeaseReply() : parseLeaseReply(reply);
    const bool granted = parsed.ok && !parsed.leaseId.isEmpty();

    if (generation != m_generation || m_state != Acquiring) {
        // Released while the call was in flight: give the lease straight back.
        if (granted && parsed.leaseId != m_leaseId)
            sendRelease(parsed.leaseId);
        return;
    }

    if (!granted) {
        m_state = Idle;
        emit acquireFailed();
        return;
    }

    m_leaseId = parsed.leaseId;
    m_ttlMs = parsed.ttlMs > 0 ? parsed.ttlMs : m_requestedTtlMs;
    m_state = Held;
    m_renewTimer.start(qMax(kMinRenewMs, m_ttlMs / 2));
    emit heldChanged(true);
}

void PowerdAudioLease::renew()
{
    if (m_state != Held)
        return;
    const quint64 generation = m_generation;
    QPointer<PowerdAudioLease> self(this);
    m_transport->call(
        QStringLiteral("Renew%1Lease").arg(m_kind), {m_leaseId, m_requestedTtlMs},
        [self, generation](const QString &reply, bool failed) {
            if (self)
                self->onRenewReply(generation, reply, failed);
        });
}

void PowerdAudioLease::onRenewReply(quint64 generation, const QString &reply,
                                    bool failed)
{
    if (generation != m_generation || m_state != Held)
        return;

    const LeaseReply parsed = failed ? LeaseReply() : parseLeaseReply(reply);
    if (parsed.ok) {
        if (!parsed.leaseId.isEmpty())
            m_leaseId = parsed.leaseId;
        if (parsed.ttlMs > 0)
            m_ttlMs = parsed.ttlMs;
        m_renewTimer.start(qMax(kMinRenewMs, m_ttlMs / 2));
        return;
    }

    // powerd took the lease back because nothing was playing: honour that.
    // Asking again would keep the audio stack up for nobody.
    if (parsed.reason == QLatin1String("idle-revoked")) {
        setIdle();
        m_idleRevoked = true;
        emit heldChanged(false);
        return;
    }

    // powerd forgot the lease (restart, expiry): drop it and ask once more,
    // unless the owner gave up on it (or asked afresh) when told it was lost.
    // Without that check a failed session's own release() is a no-op on the
    // already idle lease, and the lease asked for here leaks for good.
    setIdle();
    m_released = false;
    emit heldChanged(false);
    if (m_state == Idle && !m_released && m_reacquireLeft > 0) {
        --m_reacquireLeft;
        startAcquire();
    }
}

void PowerdAudioLease::release()
{
    m_released = true;
    switch (m_state) {
    case Idle:
        break;
    case Acquiring:
        // The reply is now stale and releases whatever powerd granted.
        ++m_generation;
        m_state = Idle;
        break;
    case Held: {
        const QString leaseId = m_leaseId;
        setIdle();
        sendRelease(leaseId);
        emit heldChanged(false);
        break;
    }
    }
}

void PowerdAudioLease::setIdle()
{
    ++m_generation;
    m_renewTimer.stop();
    m_leaseId.clear();
    m_state = Idle;
}

void PowerdAudioLease::sendRelease(const QString &leaseId)
{
    m_transport->call(QStringLiteral("Release%1Lease").arg(m_kind), {leaseId},
                      nullptr);
}
