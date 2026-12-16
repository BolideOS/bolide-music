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
    QStringList methods;

    void call(const QString &method, const QVariantList &, Done done) override
    {
        methods.append(method);
        if (!done)
            return;
        const QString reply = grant
            ? QStringLiteral("{\"ok\":true,\"leaseId\":\"L1\",\"ttlMs\":90000}")
            : QStringLiteral("{\"ok\":false,\"reason\":\"busy\"}");
        QTimer::singleShot(0, this, [done, reply] { done(reply, false); });
    }
};

#endif // FAKETRANSPORT_H
