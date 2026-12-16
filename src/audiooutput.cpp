#include "audiooutput.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QVariantMap>
#include <algorithm>

typedef QMap<QString, QVariantMap> InterfaceMap;
typedef QMap<QDBusObjectPath, InterfaceMap> ManagedObjects;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ManagedObjects)

namespace {

const char kBluezService[] = "org.bluez";
const char kA2dpSinkUuid[] = "0000110b-0000-1000-8000-00805f9b34fb";
const int kConnectAttempts = 3;
const int kConnectRetryMs = 2500;
const int kConnectCallTimeoutMs = 30000;
const int kSinkPollMs = 500;
const int kBluetoothSinkPolls = 20;
const int kSpeakerSinkPolls = 6;
const int kPactlTimeoutMs = 4000;
const qreal kSpeakerVolume = 0.3;
const qreal kBluetoothVolume = 0.6;

QString settingsFile(const QString &override)
{
    if (!override.isEmpty())
        return override;
    return QDir::home().filePath(QStringLiteral(".config/bolide-music/settings.ini"));
}

} // namespace

const QString AudioOutput::kSpeaker = QStringLiteral("speaker");

AudioOutput::AudioOutput(const QString &settingsPath, QObject *parent)
    : QObject(parent), m_settings(settingsFile(settingsPath), QSettings::IniFormat)
{
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ManagedObjects>();
    m_selected = m_settings.value(QStringLiteral("output"), kSpeaker).toString();
    if (m_selected.isEmpty())
        m_selected = kSpeaker;
}

QString AudioOutput::selectedName() const
{
    if (m_selected == kSpeaker)
        return QString();
    for (const QVariant &device : m_devices) {
        const QVariantMap map = device.toMap();
        if (map.value(QStringLiteral("address")).toString() == m_selected)
            return map.value(QStringLiteral("name")).toString();
    }
    const QString remembered = m_settings.value(QStringLiteral("outputName")).toString();
    return remembered.isEmpty() ? m_selected : remembered;
}

void AudioOutput::setSelected(const QString &selected)
{
    const QString value = selected.isEmpty() ? kSpeaker : selected;
    if (value == m_selected)
        return;
    cancel();
    m_selected = value;
    m_settings.setValue(QStringLiteral("output"), m_selected);
    m_settings.setValue(QStringLiteral("outputName"), selectedName());
    m_settings.sync();
    emit selectedChanged();
    emit volumeChanged();
}

QString AudioOutput::volumeKey() const
{
    return QStringLiteral("volume/") + (m_selected == kSpeaker ? m_selected : addressToken(m_selected));
}

qreal AudioOutput::volume() const
{
    const qreal fallback = m_selected == kSpeaker ? kSpeakerVolume : kBluetoothVolume;
    const qreal value = m_settings.value(volumeKey(), fallback).toReal();
    return qBound<qreal>(0.0, value, 1.0);
}

void AudioOutput::setVolume(qreal volume)
{
    const qreal value = qBound<qreal>(0.0, qRound(volume * 20) / 20.0, 1.0);
    if (qFuzzyCompare(value + 1, this->volume() + 1))
        return;
    m_settings.setValue(volumeKey(), value);
    m_settings.sync();
    emit volumeChanged();
}

QString AudioOutput::addressToken(const QString &address)
{
    return address.toUpper().replace(QLatin1Char(':'), QLatin1Char('_'));
}

QString AudioOutput::findSink(const QString &shortSinks, const QString &selected)
{
    const QStringList lines = shortSinks.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    const QString token = addressToken(selected);
    for (const QString &line : lines) {
        const QStringList columns = line.split(QLatin1Char('\t'));
        if (columns.size() < 2)
            continue;
        const QString name = columns.at(1);
        const bool bluetooth = name.startsWith(QLatin1String("bluez_"));
        if (selected == kSpeaker) {
            if (!bluetooth)
                return name;
        } else if (bluetooth && name.contains(token, Qt::CaseInsensitive)
                   && name.contains(QLatin1String("a2dp_sink"))) {
            return name;
        }
    }
    return QString();
}

void AudioOutput::runPactl(QObject *context, const QStringList &args, PactlDone done)
{
    const QByteArray program = qgetenv("BOLIDE_PACTL");
    auto *process = new QProcess(context);
    QPointer<QProcess> guard(process);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    QObject::connect(timeout, &QTimer::timeout, process, [process] { process->kill(); });
    QObject::connect(process,
                     QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     process, [process, done](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromUtf8(process->readAllStandardOutput());
        process->deleteLater();
        if (done)
            done(status == QProcess::NormalExit ? code : -1, output);
    });
    QObject::connect(process, &QProcess::errorOccurred, process,
                     [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        if (done)
            done(-1, QString());
    });
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->start(program.isEmpty() ? QStringLiteral("pactl") : QString::fromLocal8Bit(program),
                   args);
    timeout->start(kPactlTimeoutMs);
}

void AudioOutput::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void AudioOutput::cancel()
{
    ++m_generation;
    stopWatching();
    setBusy(false);
}

void AudioOutput::stopWatching()
{
    if (!m_watcher)
        return;
    QProcess *watcher = m_watcher;
    m_watcher = nullptr;
    m_watchBuffer.clear();
    watcher->disconnect(this);
    watcher->kill();
    watcher->deleteLater();
}

void AudioOutput::watchSink(quint64 generation, const QString &sink)
{
    if (generation != m_generation)
        return;
    stopWatching();
    const QByteArray program = qgetenv("BOLIDE_PACTL");
    m_watcher = new QProcess(this);
    connect(m_watcher, &QProcess::readyReadStandardOutput, this, [this, sink] {
        if (!m_watcher)
            return;
        m_watchBuffer += m_watcher->readAllStandardOutput();
        bool removed = false;
        int newline;
        while ((newline = m_watchBuffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_watchBuffer.left(newline);
            m_watchBuffer.remove(0, newline + 1);
            if (line.contains("'remove' on sink "))
                removed = true;
        }
        if (removed)
            checkSinkStillThere(sink);
    });
    m_watcher->start(program.isEmpty() ? QStringLiteral("pactl") : QString::fromLocal8Bit(program),
                     {QStringLiteral("subscribe")});
}

void AudioOutput::checkSinkStillThere(const QString &sink)
{
    const QString selected = m_selected;
    runPactl(this, {QStringLiteral("list"), QStringLiteral("short"), QStringLiteral("sinks")},
             [this, sink, selected](int code, const QString &output) {
        if (code != 0 || !m_watcher || selected != m_selected)
            return;
        if (findSink(output, selected) == sink)
            return;
        stopWatching();
        emit outputLost();
    });
}

QString AudioOutput::devicePath(const QString &address) const
{
    for (const QVariant &device : m_devices) {
        const QVariantMap map = device.toMap();
        if (map.value(QStringLiteral("address")).toString() == address)
            return map.value(QStringLiteral("path")).toString();
    }
    return QString();
}

void AudioOutput::refreshDevices()
{
    fetchDevices(nullptr);
}

void AudioOutput::fetchDevices(std::function<void()> then)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(kBluezService), QStringLiteral("/"),
        QStringLiteral("org.freedesktop.DBus.ObjectManager"),
        QStringLiteral("GetManagedObjects"));
    // BlueZ only exists while the radio is on; never start it for a list.
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, then](QDBusPendingCallWatcher *) {
        QDBusPendingReply<ManagedObjects> reply = *watcher;
        watcher->deleteLater();

        QVariantList devices;
        bool available = false;
        if (!reply.isError()) {
            const ManagedObjects objects = reply.value();
            for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
                const InterfaceMap &interfaces = it.value();
                const QVariantMap adapter = interfaces.value(QStringLiteral("org.bluez.Adapter1"));
                if (!adapter.isEmpty() && adapter.value(QStringLiteral("Powered")).toBool())
                    available = true;
                const QVariantMap device = interfaces.value(QStringLiteral("org.bluez.Device1"));
                if (device.isEmpty() || !device.value(QStringLiteral("Paired")).toBool())
                    continue;
                const QStringList uuids = qdbus_cast<QStringList>(device.value(QStringLiteral("UUIDs")));
                if (!uuids.contains(QString::fromLatin1(kA2dpSinkUuid), Qt::CaseInsensitive))
                    continue;
                QString name = device.value(QStringLiteral("Alias")).toString();
                if (name.isEmpty())
                    name = device.value(QStringLiteral("Name")).toString();
                const QString address = device.value(QStringLiteral("Address")).toString();
                if (name.isEmpty())
                    name = address;
                QVariantMap entry;
                entry.insert(QStringLiteral("address"), address);
                entry.insert(QStringLiteral("name"), name);
                entry.insert(QStringLiteral("connected"),
                             device.value(QStringLiteral("Connected")).toBool());
                entry.insert(QStringLiteral("path"), it.key().path());
                devices.append(entry);
            }
        }
        setDevices(devices, available);
        if (then)
            then();
    });
}

void AudioOutput::setDevices(QVariantList devices, bool bluetoothAvailable)
{
    std::sort(devices.begin(), devices.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("name")).toString().toLower()
             < b.toMap().value(QStringLiteral("name")).toString().toLower();
    });
    m_devices = devices;
    m_bluetoothAvailable = bluetoothAvailable;
    emit devicesChanged();
    if (m_selected != kSpeaker) {
        const QString name = selectedName();
        if (!name.isEmpty() && name != m_selected
            && m_settings.value(QStringLiteral("outputName")).toString() != name) {
            m_settings.setValue(QStringLiteral("outputName"), name);
            m_settings.sync();
        }
        emit selectedChanged();
    }
}

void AudioOutput::prepare()
{
    if (m_busy)
        return;
    stopWatching();
    const quint64 generation = ++m_generation;
    setBusy(true);

    if (m_selected == kSpeaker) {
        waitForSink(generation, kSpeakerSinkPolls);
        return;
    }
    fetchDevices([this, generation] {
        if (generation != m_generation)
            return;
        if (!m_bluetoothAvailable)
            finish(QStringLiteral("bluetooth-off"));
        else if (devicePath(m_selected).isEmpty())
            finish(QStringLiteral("not-paired"));
        else
            connectDevice(generation, kConnectAttempts);
    });
}

void AudioOutput::connectDevice(quint64 generation, int attemptsLeft)
{
    // ConnectProfile works from both states: with the link down it connects
    // the device first, with only the ACL link up it adds the A2DP sink that
    // PulseAudio's endpoint can now serve.
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(kBluezService), devicePath(m_selected),
        QStringLiteral("org.bluez.Device1"), QStringLiteral("ConnectProfile"));
    message << QString::fromLatin1(kA2dpSinkUuid);
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, kConnectCallTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, generation, attemptsLeft](QDBusPendingCallWatcher *) {
        QDBusPendingReply<> reply = *watcher;
        watcher->deleteLater();
        if (generation != m_generation)
            return;
        const bool already = reply.isError()
            && reply.error().name() == QLatin1String("org.bluez.Error.AlreadyConnected");
        if (!reply.isError() || already) {
            waitForSink(generation, kBluetoothSinkPolls);
            return;
        }
        if (attemptsLeft > 1) {
            QTimer::singleShot(kConnectRetryMs, this, [this, generation, attemptsLeft] {
                if (generation == m_generation)
                    connectDevice(generation, attemptsLeft - 1);
            });
            return;
        }
        finish(QStringLiteral("connect-failed"));
    });
}

void AudioOutput::waitForSink(quint64 generation, int pollsLeft)
{
    runPactl(this, {QStringLiteral("list"), QStringLiteral("short"), QStringLiteral("sinks")},
             [this, generation, pollsLeft](int code, const QString &output) {
        if (generation != m_generation)
            return;
        const QString sink = code == 0 ? findSink(output, m_selected) : QString();
        if (!sink.isEmpty()) {
            applySink(generation, sink);
            return;
        }
        if (pollsLeft > 1) {
            QTimer::singleShot(kSinkPollMs, this, [this, generation, pollsLeft] {
                if (generation == m_generation)
                    waitForSink(generation, pollsLeft - 1);
            });
            return;
        }
        finish(m_selected == kSpeaker ? QStringLiteral("no-audio")
                                      : QStringLiteral("connect-failed"));
    });
}

void AudioOutput::applySink(quint64 generation, const QString &sink)
{
    runPactl(this, {QStringLiteral("set-default-sink"), sink},
             [this, generation, sink](int code, const QString &) {
        if (generation != m_generation)
            return;
        if (code != 0) {
            finish(QStringLiteral("no-audio"));
            return;
        }
        // A sink left muted by an earlier session would play silence.
        runPactl(this, {QStringLiteral("set-sink-mute"), sink, QStringLiteral("0")},
                 [this, generation, sink](int, const QString &) {
            if (generation != m_generation)
                return;
            // The speaker sink never goes away; a Bluetooth one does when the
            // device switches off.
            if (m_selected != kSpeaker)
                watchSink(generation, sink);
            finish(QString());
        });
    });
}

void AudioOutput::finish(const QString &error)
{
    setBusy(false);
    if (error.isEmpty())
        emit prepared();
    else
        emit prepareFailed(error);
}
