#ifndef DIRECTTRANSPORT_H
#define DIRECTTRANSPORT_H

#include <QMetaObject>
#include <QTimer>

#include "musicservice.h"
#include "musictransport.h"

// The app's transport wired straight to an in-process MusicService, answering
// from the event loop like the asynchronous session bus does.
class DirectTransport : public MusicTransport
{
    Q_OBJECT

public:
    QStringList methods;
    bool reachable = true;

    explicit DirectTransport(MusicService *service) { setService(service); }

    // Points the app at another service object, like a restarted service.
    void setService(MusicService *service)
    {
        if (m_service)
            disconnect(m_service, &MusicService::Changed, this, &MusicTransport::snapshotPushed);
        m_service = service;
        connect(service, &MusicService::Changed, this, &MusicTransport::snapshotPushed);
    }

    void call(const QString &method, const QVariantList &args, Done done) override
    {
        methods.append(method);
        if (!reachable) {
            QTimer::singleShot(0, this, [done] { done(QString(), true); });
            return;
        }
        QString reply;
        if (method == QLatin1String("Snapshot"))
            reply = m_service->Snapshot();
        else if (method == QLatin1String("PlayQueue"))
            reply = m_service->PlayQueue(args.value(0).toStringList(), args.value(1).toInt());
        else if (method == QLatin1String("Toggle"))
            reply = m_service->Toggle();
        else if (method == QLatin1String("Next"))
            reply = m_service->Next();
        else if (method == QLatin1String("Previous"))
            reply = m_service->Previous();
        else if (method == QLatin1String("SeekFraction"))
            reply = m_service->SeekFraction(args.value(0).toDouble());
        else if (method == QLatin1String("AdjustVolume"))
            reply = m_service->AdjustVolume(args.value(0).toDouble());
        else if (method == QLatin1String("SetOutput"))
            reply = m_service->SetOutput(args.value(0).toString());
        else if (method == QLatin1String("RefreshDevices"))
            reply = m_service->RefreshDevices();
        else if (method == QLatin1String("StartUpload"))
            reply = m_service->StartUpload();
        else if (method == QLatin1String("StopUpload"))
            reply = m_service->StopUpload();
        else if (method == QLatin1String("ReleaseAudio"))
            reply = m_service->ReleaseAudio();
        else if (method == QLatin1String("DeleteTrack"))
            reply = m_service->DeleteTrack(args.value(0).toString());
        else
            qFatal("unknown method %s", qPrintable(method));
        QTimer::singleShot(0, this, [done, reply] { done(reply, false); });
    }

private:
    MusicService *m_service = nullptr;
};

#endif // DIRECTTRANSPORT_H
