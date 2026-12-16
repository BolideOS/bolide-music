#include "musictransport.h"

#include "musicservice.h"

#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {

// The first call may have to start the service and the audio stack's client
// libraries; later calls answer at once.
const int kCallTimeoutMs = 10000;

} // namespace

DBusMusicTransport::DBusMusicTransport(const QDBusConnection &bus,
                                       QObject *parent)
    : MusicTransport(parent), m_bus(bus)
{
    m_bus.connect(QString::fromLatin1(MusicService::serviceName()),
                  QString::fromLatin1(MusicService::objectPath()),
                  QString::fromLatin1(MusicService::interfaceName()),
                  QStringLiteral("Changed"), this,
                  SLOT(onChanged(QString)));
}

void DBusMusicTransport::call(const QString &method, const QVariantList &args,
                              Done done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(MusicService::serviceName()),
        QString::fromLatin1(MusicService::objectPath()),
        QString::fromLatin1(MusicService::interfaceName()), method);
    message.setArguments(args);
    message.setAutoStartService(true);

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
