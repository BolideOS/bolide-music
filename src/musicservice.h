#ifndef MUSICSERVICE_H
#define MUSICSERVICE_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class MusicPlayer;
class UploadSession;

// org.bolideos.Music on the session bus: the app's remote control for the
// headless MusicPlayer. Every method returns the fresh state as JSON, and
// Changed carries it whenever something other than the playback position
// changes (the app polls for the position, only while it is on screen).
//
// The service exits a while after the audio path went down with nothing
// playing and no upload is running; the bus starts it again on the next call.
class MusicService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bolideos.Music")

public:
    static const int kQuitIdleMs = 30000;

    static const char *serviceName() { return "org.bolideos.Music"; }
    static const char *objectPath() { return "/org/bolideos/Music"; }
    static const char *interfaceName() { return "org.bolideos.Music"; }

    // Not owned.
    explicit MusicService(MusicPlayer *player, QObject *parent = nullptr);

    void setQuitIdleMs(int ms) { m_quitTimer.setInterval(ms); }
    // Adds the Wi-Fi upload to the state as "upload" and keeps the service
    // alive while it runs. Not owned.
    void setUpload(UploadSession *upload);
    static QString toJson(const QVariantMap &map);

public slots:
    Q_SCRIPTABLE QString Snapshot();
    Q_SCRIPTABLE QString PlayQueue(const QStringList &paths, int index);
    Q_SCRIPTABLE QString Toggle();
    Q_SCRIPTABLE QString Next();
    Q_SCRIPTABLE QString Previous();
    Q_SCRIPTABLE QString SeekFraction(double fraction);
    Q_SCRIPTABLE QString AdjustVolume(double delta);
    Q_SCRIPTABLE QString SetOutput(const QString &selected);
    Q_SCRIPTABLE QString RefreshDevices();
    Q_SCRIPTABLE QString ReleaseAudio();
    // Deletes a song from the watch. The state's "libraryRevision" changes.
    Q_SCRIPTABLE QString DeleteTrack(const QString &path);
    Q_SCRIPTABLE QString StartUpload();
    Q_SCRIPTABLE QString StopUpload();

signals:
    Q_SCRIPTABLE void Changed(const QString &snapshot);
    // Idle for kQuitIdleMs: the process may exit.
    void quitRequested();

private:
    QString reply();
    QString currentJson() const;
    void armQuitTimer();

    MusicPlayer *m_player;
    UploadSession *m_upload = nullptr;
    QTimer m_quitTimer;
};

#endif // MUSICSERVICE_H
