#include "musicclient.h"

#include "musictransport.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

MusicClient::MusicClient(MusicTransport *transport, QObject *parent)
    : QObject(parent), m_transport(transport)
{
    m_transport->setParent(this);
    m_poll.setInterval(kPollMs);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        if (!m_pollInFlight)
            refresh();
    });
    connect(m_transport, &MusicTransport::snapshotPushed, this,
            &MusicClient::apply);
}

void MusicClient::setTracking(bool tracking)
{
    if (m_tracking == tracking)
        return;
    m_tracking = tracking;
    emit trackingChanged();
    updatePoll();
    if (m_tracking)
        refresh();
}

void MusicClient::refresh()
{
    m_pollInFlight = true;
    QPointer<MusicClient> self(this);
    m_transport->call(QStringLiteral("Snapshot"), {},
                      [self](const QString &snapshot, bool failed) {
        if (!self)
            return;
        self->m_pollInFlight = false;
        if (!failed)
            self->apply(snapshot);
    });
}

void MusicClient::playQueue(const QStringList &paths, int index)
{
    send(QStringLiteral("PlayQueue"), {paths, index});
}

void MusicClient::send(const QString &method, const QVariantList &args)
{
    QPointer<MusicClient> self(this);
    m_transport->call(method, args,
                      [self](const QString &snapshot, bool failed) {
        if (!self)
            return;
        if (failed)
            self->fail();
        else
            self->apply(snapshot);
    });
}

void MusicClient::apply(const QString &snapshot)
{
    const QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8());
    if (!doc.isObject())
        return;
    const QVariantMap next = doc.object().toVariantMap();

    QVariantMap before = m_state;
    QVariantMap after = next;
    const QString position = QStringLiteral("position");
    const QString duration = QStringLiteral("duration");
    const bool positionMoved = before.value(position) != after.value(position)
        || before.value(duration) != after.value(duration);
    before.remove(position);
    before.remove(duration);
    after.remove(position);
    after.remove(duration);
    const bool otherMoved = before != after;

    m_state = next;
    if (otherMoved)
        emit changed();
    if (positionMoved)
        emit positionChanged();
    updatePoll();
}

// The service could not be reached or did not start.
void MusicClient::fail()
{
    m_state.insert(QStringLiteral("wantPlay"), false);
    m_state.insert(QStringLiteral("connecting"), false);
    m_state.insert(QStringLiteral("notice"), QStringLiteral("no-audio"));
    // An upload cannot be running in a service that is not there.
    QVariantMap upload = m_state.value(QStringLiteral("upload")).toMap();
    upload.insert(QStringLiteral("state"), QStringLiteral("error"));
    upload.insert(QStringLiteral("error"), QStringLiteral("service"));
    upload.insert(QStringLiteral("url"), QString());
    upload.insert(QStringLiteral("pin"), QString());
    m_state.insert(QStringLiteral("upload"), upload);
    emit changed();
    updatePoll();
}

void MusicClient::updatePoll()
{
    const bool wanted = m_tracking && wantPlay();
    if (wanted && !m_poll.isActive())
        m_poll.start();
    else if (!wanted && m_poll.isActive())
        m_poll.stop();
}
