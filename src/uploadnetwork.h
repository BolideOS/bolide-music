#ifndef UPLOADNETWORK_H
#define UPLOADNETWORK_H

#include <QObject>
#include <QString>

// What the upload session needs from the network: an IPv4 address on the
// watch's Wi-Fi, and a way to give the radio back afterwards.
class UploadNetwork : public QObject
{
    Q_OBJECT

public:
    explicit UploadNetwork(QObject *parent = nullptr) : QObject(parent) {}

    // Brings Wi-Fi up. Reports addressReady() once there is a usable address,
    // or failed() when there will not be one.
    virtual void start() = 0;
    // Gives back whatever start() took. Safe in any state.
    virtual void stop() = 0;

signals:
    // May repeat with a new address after the network changed.
    void addressReady(const QString &address);
    // The address is gone; the network may come back by itself.
    void addressLost();
    // "airplane": radios are off on purpose. "no-network": no Wi-Fi network
    // joined in time. "radio": the radio could not be switched on.
    void failed(const QString &reason);
};

#endif // UPLOADNETWORK_H
