#include "audiooutput.h"
#include "audiosession.h"
#include "musiclibrary.h"
#include "musicplayer.h"
#include "musicservice.h"
#include "powerdaudiolease.h"
#include "qtmediabackend.h"
#include "resumestore.h"
#include "uploadserver.h"
#include "uploadsession.h"
#include "wifinetwork.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>
#include <QSocketNotifier>

#include <csignal>
#include <unistd.h>

namespace {

int g_signalPipe[2] = {-1, -1};

void onSignal(int)
{
    const char byte = 1;
    if (write(g_signalPipe[1], &byte, 1) < 0) {
        // Nothing to do: the lease expires on its own.
    }
}

} // namespace

// The headless half of bolide-music: owns the audio path and the decoder, and
// answers the app over org.bolideos.Music on the session bus. It is started by
// the bus on the first call and exits when the audio path has been down for a
// while, so nothing runs while no one is listening to music.
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical() << "bolide-music-service: no session bus";
        return 1;
    }

    AudioOutput output;
    PowerdAudioLease lease(new PowerdBusAudioLeaseTransport());
    AudioSession session(&lease, &output);
    QtMediaBackend backend;
    MusicPlayer player(&session, &output, &backend);
    // Where each song was left, kept across restarts of this service.
    ResumeStore places(ResumeStore::defaultFile(), MusicLibrary::defaultDirectory());
    player.setResumeStore(&places);
    player.setMusicDirectory(MusicLibrary::defaultDirectory());
    MusicService service(&player);

    // Adding songs over Wi-Fi: one run at a time, started from the app and
    // ended by the user or by its own quiet-time limit.
    UploadServer uploadServer(MusicLibrary::defaultDirectory(),
                              MusicLibrary::kDefaultQuotaBytes);
    WifiNetwork wifi;
    PowerdAudioLease uploadLease(new PowerdBusAudioLeaseTransport(),
                                 QStringLiteral("Wake"));
    UploadSession upload(&uploadServer, &wifi, &uploadLease);
    service.setUpload(&upload);

    QObject::connect(&service, &MusicService::quitRequested, &app,
                     &QCoreApplication::quit);
    // Hand the lease back before exiting so PulseAudio and the Bluetooth link
    // do not outlive the service.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &player,
                     &MusicPlayer::releaseAudio);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &upload,
                     &UploadSession::stop);

    if (pipe(g_signalPipe) == 0) {
        auto *notifier = new QSocketNotifier(g_signalPipe[0],
                                             QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app,
                         &QCoreApplication::quit);
        std::signal(SIGTERM, onSignal);
        std::signal(SIGINT, onSignal);
    }

    if (!bus.registerObject(QString::fromLatin1(MusicService::objectPath()),
                            &service,
                            QDBusConnection::ExportScriptableSlots
                                | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(QString::fromLatin1(MusicService::serviceName()))) {
        qCritical() << "bolide-music-service: cannot own"
                    << MusicService::serviceName();
        return 1;
    }

    const int code = app.exec();
    // Give the asynchronous lease release a moment to reach powerd.
    QCoreApplication::processEvents(QEventLoop::AllEvents, 200);
    return code;
}
