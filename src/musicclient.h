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

signals:
    void changed();
    void positionChanged();
    void trackingChanged();

private:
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
