#ifndef UPLOADSERVER_H
#define UPLOADSERVER_H

#include <QDeadlineTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QVector>

#include <functional>

// A small HTTP/1.1 server for adding and removing songs from a browser on the
// same network. It serves one page and three PIN-protected endpoints:
//
//   GET  /                     the page
//   GET  /api/list             {files:[{name,size}], used, quota}
//   PUT  /api/upload?name=     raw body, streamed to disk
//   POST /api/delete?name=
//
// Everything is deliberately plain: one request per connection, no chunked
// bodies, no keep-alive. Uploads are streamed to a hidden ".upload-*.part"
// file and renamed over the target only when the whole body arrived, so the
// library never sees a half-written song. The quota and the free disk space
// above a reserve for the system are checked before the body is read.
//
// The X-Pin header is the only credential. It is a custom header, so a web
// page on another origin cannot send it without a CORS preflight, which this
// server never answers. A few wrong PINs in a row lock the API for a while.
class UploadServer : public QObject
{
    Q_OBJECT

public:
    struct FileEntry {
        QString name;
        qint64 size = 0;
    };

    static constexpr int kDefaultPort = 8080;
    static constexpr int kMaxConnections = 4;
    static constexpr int kMaxHeaderBytes = 16 * 1024;
    static constexpr int kIdleTimeoutMs = 30000;
    static constexpr int kMaxFailures = 5;
    static constexpr int kLockoutMs = 60000;
    static constexpr int kMaxNameBytes = 120;

    UploadServer(const QString &directory, qint64 quotaBytes,
                 QObject *parent = nullptr);
    ~UploadServer() override;

    void setPin(const QString &pin) { m_pin = pin; }
    QString pin() const { return m_pin; }
    void setIdleTimeoutMs(int ms) { m_idleTimeoutMs = ms; }
    void setLockoutMs(int ms) { m_lockoutMs = ms; }
    // Free space on the watch that uploads must leave alone (for the system,
    // the sensor data and the logs).
    void setReserveBytes(qint64 bytes) { m_reserve = bytes; }
    // Replaces the free-space reading, which is the real file system's.
    void setFreeBytesProvider(std::function<qint64()> provider)
    {
        m_freeBytes = std::move(provider);
    }
    // The most the songs may add up to right now: the quota, or less when the
    // free space above the reserve would run out first. This is what the page
    // shows as the size of the library.
    qint64 effectiveQuota(qint64 used) const;

    // Listens on `port`, or on any free port when that one is taken. Removes
    // stale partial uploads first.
    bool start(quint16 port = kDefaultPort);
    void stop();
    bool listening() const { return m_server.isListening(); }
    quint16 port() const { return m_server.serverPort(); }
    int connectionCount() const { return m_connections.size(); }

    // The audio files the library shows: the directory and one level of
    // sub-folders, named relative to the directory ("Album/song.mp3").
    static QVector<FileEntry> scan(const QString &directory);
    // A single file name (no folders): printable, not hidden, with a
    // supported audio suffix.
    static bool validFileName(const QString &name);
    // A name from scan(): a file name, optionally behind one folder name.
    static bool validRelativeName(const QString &name);

signals:
    // Any request or body data arrived: the session's idle timer restarts.
    void activity();
    // A song was added, replaced or deleted.
    void libraryChanged();

private:
    class Connection;
    friend class Connection;

    void onNewConnection();
    bool pinMatches(const QByteArray &given) const;
    void recordPinFailure();
    bool lockedOut() const { return !m_lockout.hasExpired(); }
    void removeStaleParts() const;

    QString m_directory;
    qint64 m_quota;
    qint64 m_reserve;
    std::function<qint64()> m_freeBytes;
    int m_idleTimeoutMs = kIdleTimeoutMs;
    int m_lockoutMs = kLockoutMs;
    QString m_pin;
    QTcpServer m_server;
    QList<Connection *> m_connections;
    int m_failures = 0;
    QDeadlineTimer m_lockout{qint64(0)};
    bool m_uploading = false;
};

#endif // UPLOADSERVER_H
