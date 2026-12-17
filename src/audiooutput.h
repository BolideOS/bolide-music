#ifndef AUDIOOUTPUT_H
#define AUDIOOUTPUT_H

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>

// Where the sound goes: the watch speaker, or a paired Bluetooth speaker or
// headset. Choosing an output never switches a radio. prepare() connects the
// chosen device through BlueZ, waits for its PulseAudio sink and makes that
// sink the default, so the next stream is created on it. It never changes the
// selection itself: when the sink goes away it only reports outputLost(), and
// MusicPlayer moves playback to the watch speaker.
class AudioOutput : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY devicesChanged)
    Q_PROPERTY(QString selected READ selected WRITE setSelected NOTIFY selectedChanged)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY selectedChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // 0..1, remembered per output. The speaker starts quiet (it is next to the
    // ear), a Bluetooth speaker starts at a level that is clearly audible.
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)

public:
    static const QString kSpeaker;

    // `settingsPath` overrides the persisted-choice file (tests).
    explicit AudioOutput(const QString &settingsPath = QString(),
                         QObject *parent = nullptr);

    QVariantList devices() const { return m_devices; }
    bool bluetoothAvailable() const { return m_bluetoothAvailable; }
    QString selected() const { return m_selected; }
    QString selectedName() const;
    bool busy() const { return m_busy; }
    void setSelected(const QString &selected);
    qreal volume() const;
    void setVolume(qreal volume);
    Q_INVOKABLE void adjustVolume(qreal delta) { setVolume(volume() + delta); }

    // Lists the paired audio sinks. Quiet when Bluetooth is off.
    Q_INVOKABLE void refreshDevices();
    // Replaces the device list ({address, name, connected, path}); what
    // refreshDevices() does with BlueZ's answer, and the tests' seam.
    void setDevices(QVariantList devices, bool bluetoothAvailable);
    // Asynchronous; ends in prepared() or prepareFailed().
    Q_INVOKABLE void prepare();
    Q_INVOKABLE void cancel();

    // Runs `pactl` (BOLIDE_PACTL overrides the program, for tests).
    using PactlDone = std::function<void(int exitCode, const QString &output)>;
    static void runPactl(QObject *context, const QStringList &args,
                         PactlDone done);
    // Picks the sink for `selected` from `pactl list short sinks` output.
    static QString findSink(const QString &shortSinks, const QString &selected);
    static QString addressToken(const QString &address);

signals:
    void devicesChanged();
    void selectedChanged();
    void busyChanged();
    void volumeChanged();
    void prepared();
    void prepareFailed(const QString &message);
    // The prepared Bluetooth sink disappeared (speaker switched off, out of
    // range or disconnected) while it was in use.
    void outputLost();

private:
    void watchSink(quint64 generation, const QString &sink);
    void stopWatching();
    void checkSinkStillThere(const QString &sink);
    QString volumeKey() const;
    void fetchDevices(std::function<void()> then);
    void finish(const QString &error);
    void connectDevice(quint64 generation, int attemptsLeft);
    void waitForSink(quint64 generation, int pollsLeft);
    void applySink(quint64 generation, const QString &sink);
    QString devicePath(const QString &address) const;
    void setBusy(bool busy);

    QSettings m_settings;
    QVariantList m_devices;
    bool m_bluetoothAvailable = false;
    QString m_selected;
    bool m_busy = false;
    quint64 m_generation = 0;
    QProcess *m_watcher = nullptr;
    QByteArray m_watchBuffer;
};

#endif // AUDIOOUTPUT_H
