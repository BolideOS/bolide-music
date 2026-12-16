#ifndef MUSICTRANSPORT_H
#define MUSICTRANSPORT_H

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <functional>

// How the app reaches the music service. The real one is the session bus;
// tests use an in-process transport.
class MusicTransport : public QObject
{
    Q_OBJECT

public:
    // `snapshot` is the service's JSON state; failed=true when the call could
    // not be made (the service did not start).
    using Done = std::function<void(const QString &snapshot, bool failed)>;

    explicit MusicTransport(QObject *parent = nullptr) : QObject(parent) {}

    virtual void call(const QString &method, const QVariantList &args,
                      Done done) = 0;

signals:
    // The service reported a state change on its own.
    void snapshotPushed(const QString &snapshot);
};

class DBusMusicTransport : public MusicTransport
{
    Q_OBJECT

public:
    explicit DBusMusicTransport(
        const QDBusConnection &bus = QDBusConnection::sessionBus(),
        QObject *parent = nullptr);

    // Starts the service through the bus if it is not running.
    void call(const QString &method, const QVariantList &args,
              Done done) override;

private slots:
    void onChanged(const QString &snapshot) { emit snapshotPushed(snapshot); }

private:
    QDBusConnection m_bus;
};

#endif // MUSICTRANSPORT_H
