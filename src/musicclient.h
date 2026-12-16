#ifndef MUSICCLIENT_H
#define MUSICCLIENT_H

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class MusicTransport;

// The app's view of the music service: the service's state as properties, and
// its controls as methods. It holds no playback logic of its own, so closing
// the app window never touches the music.
class MusicClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool wantPlay READ wantPlay NOTIFY changed)
    Q_PROPERTY(bool connecting READ connecting NOTIFY changed)
    // An error code for MusicText.errorText(), empty when there is none.
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(qreal volume READ volume NOTIFY changed)
    Q_PROPERTY(QString selected READ selected NOTIFY changed)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY changed)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    // The Wi-Fi upload page: off | starting | waiting | ready | error. The URL
    // and the PIN are set only while it runs, the error code only after a
    // failure, and the revision grows with every song added or deleted.
    Q_PROPERTY(QString uploadState READ uploadState NOTIFY changed)
    Q_PROPERTY(QString uploadUrl READ uploadUrl NOTIFY changed)
    Q_PROPERTY(QString uploadPin READ uploadPin NOTIFY changed)
    Q_PROPERTY(QString uploadError READ uploadError NOTIFY changed)
    Q_PROPERTY(int uploadRevision READ uploadRevision NOTIFY changed)
    // Grow when a place is kept (savedRevision) or a song is deleted
    // (libraryRevision): the app then reloads its list.
    Q_PROPERTY(int savedRevision READ savedRevision NOTIFY changed)
    Q_PROPERTY(int libraryRevision READ libraryRevision NOTIFY changed)
    Q_PROPERTY(qreal position READ position NOTIFY positionChanged)
    Q_PROPERTY(qreal duration READ duration NOTIFY positionChanged)
    // Set while the player is on screen: the position is then polled once a
    // second. Nothing is polled otherwise.
    Q_PROPERTY(bool tracking READ tracking WRITE setTracking NOTIFY trackingChanged)

public:
    static const int kPollMs = 1000;

    // Takes ownership of the transport.
    explicit MusicClient(MusicTransport *transport, QObject *parent = nullptr);

    bool wantPlay() const { return m_state.value(QStringLiteral("wantPlay")).toBool(); }
    bool connecting() const { return m_state.value(QStringLiteral("connecting")).toBool(); }
    QString notice() const { return m_state.value(QStringLiteral("notice")).toString(); }
    QString path() const { return m_state.value(QStringLiteral("path")).toString(); }
    QString title() const { return m_state.value(QStringLiteral("title")).toString(); }
    qreal volume() const { return m_state.value(QStringLiteral("volume"), 0).toReal(); }
    QString selected() const { return m_state.value(QStringLiteral("selected"), QStringLiteral("speaker")).toString(); }
    QString selectedName() const { return m_state.value(QStringLiteral("selectedName")).toString(); }
    bool bluetoothAvailable() const { return m_state.value(QStringLiteral("bluetoothAvailable")).toBool(); }
    QVariantList devices() const { return m_state.value(QStringLiteral("devices")).toList(); }
    QString uploadState() const { return upload(QStringLiteral("state"), QStringLiteral("off")).toString(); }
    QString uploadUrl() const { return upload(QStringLiteral("url")).toString(); }
    QString uploadPin() const { return upload(QStringLiteral("pin")).toString(); }
    QString uploadError() const { return upload(QStringLiteral("error")).toString(); }
    int uploadRevision() const { return upload(QStringLiteral("revision"), 0).toInt(); }
    int savedRevision() const { return m_state.value(QStringLiteral("savedRevision"), 0).toInt(); }
    int libraryRevision() const { return m_state.value(QStringLiteral("libraryRevision"), 0).toInt(); }
    qreal position() const { return m_state.value(QStringLiteral("position"), 0).toReal(); }
    qreal duration() const { return m_state.value(QStringLiteral("duration"), 0).toReal(); }
    bool tracking() const { return m_tracking; }
    void setTracking(bool tracking);

    // Asks for the current state (starts the service if it is not running).
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void playQueue(const QStringList &paths, int index);
    Q_INVOKABLE void toggle() { send(QStringLiteral("Toggle")); }
    Q_INVOKABLE void next() { send(QStringLiteral("Next")); }
    Q_INVOKABLE void previous() { send(QStringLiteral("Previous")); }
    Q_INVOKABLE void seekFraction(qreal fraction) { send(QStringLiteral("SeekFraction"), {fraction}); }
    Q_INVOKABLE void adjustVolume(qreal delta) { send(QStringLiteral("AdjustVolume"), {delta}); }
    Q_INVOKABLE void setOutput(const QString &selected) { send(QStringLiteral("SetOutput"), {selected}); }
    Q_INVOKABLE void refreshDevices() { send(QStringLiteral("RefreshDevices")); }
    Q_INVOKABLE void startUpload() { send(QStringLiteral("StartUpload")); }
    Q_INVOKABLE void stopUpload() { send(QStringLiteral("StopUpload")); }
    // Deletes a song from the watch for good.
    Q_INVOKABLE void deleteTrack(const QString &path) { send(QStringLiteral("DeleteTrack"), {path}); }

signals:
    void changed();
    void positionChanged();
    void trackingChanged();

private:
    QVariant upload(const QString &key, const QVariant &fallback = QVariant()) const
    {
        return m_state.value(QStringLiteral("upload")).toMap().value(key, fallback);
    }
    void send(const QString &method, const QVariantList &args = QVariantList());
    void apply(const QString &snapshot);
    void fail();
    void updatePoll();

    MusicTransport *m_transport;
    QTimer m_poll;
    QVariantMap m_state;
    bool m_tracking = false;
    bool m_pollInFlight = false;
};

#endif // MUSICCLIENT_H
