#ifndef FAKETRANSPORT_H
#define FAKETRANSPORT_H

#include <QStringList>
#include <QTimer>

#include "powerdaudiolease.h"

// Answers powerd calls from the event loop, like the real asynchronous bus.
class FakeTransport : public AudioLeaseTransport
{
public:
    bool grant = true;
    // When set, renewals are refused with this reason (what powerd answers
    // for a lease it reclaimed or forgot); the grant TTL sets the renew pace.
    QString renewRefusal;
    int ttlMs = 90000;
    QStringList methods;

    void call(const QString &method, const QVariantList &, Done done) override
    {
        methods.append(method);
        if (!done)
            return;
        QString reply = grant
            ? QStringLiteral("{\"ok\":true,\"leaseId\":\"L1\",\"ttlMs\":%1}").arg(ttlMs)
            : QStringLiteral("{\"ok\":false,\"reason\":\"busy\"}");
        if (method.startsWith(QLatin1String("Renew")) && !renewRefusal.isEmpty())
            reply = QStringLiteral("{\"ok\":false,\"reason\":\"%1\"}").arg(renewRefusal);
        QTimer::singleShot(0, this, [done, reply] { done(reply, false); });
    }
};

#endif // FAKETRANSPORT_H
