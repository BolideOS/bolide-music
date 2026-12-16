#include "uploadserver.h"

#include "musiclibrary.h"
#include "musicstorage.h"
#include "uploadpage.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cstdio>
#include <unistd.h>

namespace {

// A rejected upload keeps reading (and discarding) the body up to this size so
// the browser sees the answer instead of a reset connection.
constexpr qint64 kMaxDrainBytes = 64LL * 1024 * 1024;

const char kPartPrefix[] = ".upload-";
const char kPartSuffix[] = ".part";

bool plainName(const QString &name)
{
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')) ||
        name.toUtf8().size() > UploadServer::kMaxNameBytes)
        return false;
    for (const QChar c : name) {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f || u == 0xfffd || c == QLatin1Char('/') ||
            c == QLatin1Char('\\'))
            return false;
    }
    return true;
}

const char *reasonPhrase(int status)
{
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    case 507: return "Insufficient Storage";
    default: return "Internal Server Error";
    }
}

} // namespace

class UploadServer::Connection : public QObject
{
    Q_OBJECT

public:
    Connection(UploadServer *server, QTcpSocket *socket)
        : QObject(server), m_server(server), m_socket(socket)
    {
        socket->setParent(this);
        m_idle.setSingleShot(true);
        m_idle.setInterval(server->m_idleTimeoutMs);
        connect(&m_idle, &QTimer::timeout, this, [this] { abort(); });
        connect(socket, &QTcpSocket::readyRead, this, &Connection::onReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &Connection::finish);
        m_idle.start();
    }

    // Only the part file: the server may already be gone.
    ~Connection() override { discardPart(); }

    void abort()
    {
        m_socket->abort();
        finish();
    }

private slots:
    void onReadyRead()
    {
        m_idle.start();
        emit m_server->activity();
        const QByteArray data = m_socket->readAll();
        switch (m_state) {
        case Headers:
            m_buf.append(data);
            readHeaders();
            break;
        case Body:
            consumeBody(data);
            break;
        case Draining:
            drain(data.size());
            break;
        case Done:
            break;
        }
    }

private:
    enum State { Headers, Body, Draining, Done };

    void finish()
    {
        if (m_finished)
            return;
        m_finished = true;
        discardPart();
        releaseUploadSlot();
        m_server->m_connections.removeOne(this);
        deleteLater();
    }

    void releaseUploadSlot()
    {
        if (m_ownsUpload) {
            m_ownsUpload = false;
            m_server->m_uploading = false;
        }
    }

    void discardPart()
    {
        if (m_partPath.isEmpty())
            return;
        m_file.close();
        QFile::remove(m_partPath);
        m_partPath.clear();
    }

    void readHeaders()
    {
        const int end = m_buf.indexOf("\r\n\r\n");
        if (end < 0 || end > kMaxHeaderBytes) {
            if (end > kMaxHeaderBytes || m_buf.size() > kMaxHeaderBytes)
                reply(431, "header-too-large", tr("Request too large."));
            return;
        }
        const QByteArray head = m_buf.left(end);
        m_pendingRest = m_buf.mid(end + 4);
        m_buf.clear();
        if (!parseHead(head))
            return;
        dispatch();
    }

    bool parseHead(const QByteArray &head)
    {
        QList<QByteArray> lines = head.split('\n');
        for (QByteArray &line : lines) {
            if (line.endsWith('\r'))
                line.chop(1);
        }
        const QList<QByteArray> request = lines.takeFirst().split(' ');
        if (request.size() != 3 || !request.at(2).startsWith("HTTP/1.") ||
            !request.at(1).startsWith('/')) {
            reply(400, "bad-request", tr("Bad request."));
            return false;
        }
        m_method = request.at(0);
        m_target = request.at(1);

        for (const QByteArray &line : qAsConst(lines)) {
            const int colon = line.indexOf(':');
            if (colon <= 0) {
                reply(400, "bad-request", tr("Bad request."));
                return false;
            }
            const QByteArray name = line.left(colon).trimmed().toLower();
            const QByteArray value = line.mid(colon + 1).trimmed();
            if (name == "content-length" && m_headers.contains(name) &&
                m_headers.value(name) != value) {
                reply(400, "bad-request", tr("Bad request."));
                return false;
            }
            m_headers.insert(name, value);
        }

        if (m_headers.contains("transfer-encoding")) {
            reply(501, "unsupported", tr("Chunked uploads are not supported."));
            return false;
        }
        if (m_headers.contains("content-length")) {
            bool ok = false;
            const qint64 length = m_headers.value("content-length").toLongLong(&ok);
            if (!ok || length < 0) {
                reply(400, "bad-request", tr("Bad request."));
                return false;
            }
            m_hasLength = true;
            m_bodyLeft = length;
            m_contentLength = length;
        }
        return true;
    }

    void dispatch()
    {
        const QUrl url = QUrl::fromEncoded(m_target);
        const QString path = url.path();
        const QUrlQuery query(url);

        if (path == QLatin1String("/")) {
            if (m_method != "GET")
                return methodNotAllowed("GET");
            return page();
        }
        if (path == QLatin1String("/api/list")) {
            if (m_method != "GET")
                return methodNotAllowed("GET");
            if (authorize())
                list();
            return;
        }
        if (path == QLatin1String("/api/upload")) {
            if (m_method != "PUT")
                return methodNotAllowed("PUT");
            if (authorize())
                upload(query.queryItemValue(QStringLiteral("name"),
                                            QUrl::FullyDecoded));
            return;
        }
        if (path == QLatin1String("/api/delete")) {
            if (m_method != "POST")
                return methodNotAllowed("POST");
            if (authorize())
                remove(query.queryItemValue(QStringLiteral("name"),
                                            QUrl::FullyDecoded));
            return;
        }
        reply(404, "not-found", tr("Not found."));
    }

    void methodNotAllowed(const QByteArray &allow)
    {
        reply(405, "method-not-allowed", tr("Method not allowed."),
              "Allow: " + allow + "\r\n");
    }

    bool authorize()
    {
        if (m_server->lockedOut()) {
            reply(429, "locked",
                  tr("Too many wrong PINs. Wait a minute and try again."),
                  "Retry-After: 60\r\n");
            return false;
        }
        const QByteArray given = m_headers.value("x-pin");
        if (given.isEmpty()) {
            reply(401, "pin-required", tr("Enter the PIN shown on the watch."));
            return false;
        }
        if (!m_server->pinMatches(given)) {
            m_server->recordPinFailure();
            reply(401, "bad-pin", tr("Wrong PIN."));
            return false;
        }
        m_server->m_failures = 0;
        return true;
    }

    void page()
    {
        respond(200, "text/html; charset=utf-8", QByteArray(uploadPageHtml()),
                "Content-Security-Policy: default-src 'none'; "
                "style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                "connect-src 'self'; frame-ancestors 'none'\r\n");
    }

    void list()
    {
        const QVector<FileEntry> files = scan(m_server->m_directory);
        qint64 used = 0;
        QJsonArray array;
        for (const FileEntry &file : files) {
            used += file.size;
            array.append(QJsonObject{{QStringLiteral("name"), file.name},
                                     {QStringLiteral("size"), file.size}});
        }
        respondJson(200, QJsonObject{{QStringLiteral("ok"), true},
                                     {QStringLiteral("files"), array},
                                     {QStringLiteral("used"), used},
                                     {QStringLiteral("quota"),
                                      m_server->effectiveQuota(used)}});
    }

    void upload(const QString &name)
    {
        if (!validFileName(name)) {
            reply(400, "bad-name",
                  tr("That file name is not allowed. Use an mp3, flac, ogg or "
                     "wav file."));
            return;
        }
        if (!m_hasLength) {
            reply(411, "length-required", tr("The upload has no length."));
            return;
        }
        if (m_contentLength == 0) {
            reply(400, "empty", tr("The file is empty."));
            return;
        }
        if (m_server->m_uploading) {
            reply(503, "busy", tr("Another upload is in progress."),
                  "Retry-After: 1\r\n");
            return;
        }

        const QVector<FileEntry> files = scan(m_server->m_directory);
        qint64 used = 0;
        qint64 replaced = 0;
        bool exists = false;
        for (const FileEntry &file : files) {
            used += file.size;
            if (file.name == name) {
                exists = true;
                replaced = file.size;
            }
        }
        if (used - replaced + m_contentLength > m_server->m_quota) {
            reply(413, "quota",
                  tr("Not enough space left on the watch for this song."));
            return;
        }
        if (!exists && files.size() >= MusicLibrary::kMaxTracks) {
            reply(409, "library-full",
                  tr("The watch holds as many songs as it can show."));
            return;
        }
        // The old file stays until the new one is complete, so both count
        // against the free space.
        const qint64 free = m_server->m_freeBytes();
        if (free >= 0 && free < m_contentLength + m_server->m_reserve) {
            reply(507, "disk-full",
                  tr("The watch keeps free space for its system and data."));
            return;
        }

        const QDir dir(m_server->m_directory);
        const QString part = dir.filePath(
            QString::fromLatin1(kPartPrefix) +
            QString::number(QRandomGenerator::system()->generate64(), 16) +
            QString::fromLatin1(kPartSuffix));
        m_file.setFileName(part);
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            reply(500, "write-failed", tr("The watch could not store the file."));
            return;
        }
        m_partPath = part;
        m_finalPath = dir.filePath(name);
        m_name = name;
        m_ownsUpload = true;
        m_server->m_uploading = true;
        m_state = Body;
        if (m_headers.value("expect").toLower() == "100-continue")
            m_socket->write("HTTP/1.1 100 Continue\r\n\r\n");

        const QByteArray rest = m_pendingRest;
        m_pendingRest.clear();
        consumeBody(rest);
    }

    void consumeBody(const QByteArray &data)
    {
        if (data.isEmpty() || m_state != Body)
            return;
        const QByteArray chunk = data.left(int(qMin<qint64>(data.size(), m_bodyLeft)));
        if (m_file.write(chunk) != chunk.size()) {
            abandonUpload();
            reply(507, "disk-full", tr("The watch ran out of space."));
            return;
        }
        m_bodyLeft -= chunk.size();
        if (m_bodyLeft == 0)
            completeUpload();
    }

    void abandonUpload()
    {
        discardPart();
        releaseUploadSlot();
    }

    void completeUpload()
    {
        // The data must be on flash before the name points at it.
        const bool flushed = m_file.flush() && ::fsync(m_file.handle()) == 0;
        m_file.close();
        const bool renamed = flushed &&
            ::rename(QFile::encodeName(m_partPath).constData(),
                     QFile::encodeName(m_finalPath).constData()) == 0;
        if (!renamed) {
            abandonUpload();
            reply(500, "write-failed", tr("The watch could not store the file."));
            return;
        }
        m_partPath.clear();
        releaseUploadSlot();
        respondJson(200, QJsonObject{{QStringLiteral("ok"), true},
                                     {QStringLiteral("name"), m_name},
                                     {QStringLiteral("size"), m_contentLength}});
        emit m_server->libraryChanged();
    }

    void remove(const QString &name)
    {
        if (!validRelativeName(name)) {
            reply(400, "bad-name", tr("That file name is not allowed."));
            return;
        }
        const QDir dir(m_server->m_directory);
        const QFileInfo info(dir.filePath(name));
        if (!info.isFile()) {
            reply(404, "not-found", tr("That song is not on the watch."));
            return;
        }
        if (!QFile::remove(info.absoluteFilePath())) {
            reply(500, "delete-failed", tr("The watch could not delete the song."));
            return;
        }
        // An album folder with nothing left in it goes too.
        if (name.contains(QLatin1Char('/')))
            dir.rmdir(name.section(QLatin1Char('/'), 0, 0));
        respondJson(200, QJsonObject{{QStringLiteral("ok"), true}});
        emit m_server->libraryChanged();
    }

    void drain(qint64 bytes)
    {
        m_bodyLeft -= bytes;
        if (m_bodyLeft <= 0)
            closeAfterReply();
    }

    void reply(int status, const char *code, const QString &message,
               const QByteArray &extra = QByteArray())
    {
        respondJson(status,
                    QJsonObject{{QStringLiteral("ok"), false},
                                {QStringLiteral("error"), QString::fromLatin1(code)},
                                {QStringLiteral("message"), message}},
                    extra);
    }

    void respondJson(int status, const QJsonObject &object,
                     const QByteArray &extra = QByteArray())
    {
        respond(status, "application/json",
                QJsonDocument(object).toJson(QJsonDocument::Compact), extra);
    }

    void respond(int status, const QByteArray &type, const QByteArray &body,
                 const QByteArray &extra = QByteArray())
    {
        if (m_state == Done || m_state == Draining)
            return;
        QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' +
            reasonPhrase(status) + "\r\nContent-Type: " + type +
            "\r\nContent-Length: " + QByteArray::number(body.size()) +
            "\r\nConnection: close\r\nCache-Control: no-store\r\n"
            "X-Content-Type-Options: nosniff\r\n" + extra + "\r\n";
        out.append(body);
        m_socket->write(out);

        // Body bytes that came with the headers are already counted.
        m_bodyLeft -= qMin<qint64>(m_bodyLeft, m_pendingRest.size());
        m_pendingRest.clear();
        if (m_bodyLeft > 0 && m_bodyLeft <= kMaxDrainBytes) {
            m_state = Draining;
            return;
        }
        closeAfterReply();
    }

    void closeAfterReply()
    {
        m_state = Done;
        m_socket->disconnectFromHost();
    }

    UploadServer *m_server;
    QTcpSocket *m_socket;
    QTimer m_idle;
    State m_state = Headers;
    bool m_finished = false;
    QByteArray m_buf;
    QByteArray m_pendingRest;
    QByteArray m_method;
    QByteArray m_target;
    QHash<QByteArray, QByteArray> m_headers;
    bool m_hasLength = false;
    qint64 m_contentLength = 0;
    qint64 m_bodyLeft = 0;
    QFile m_file;
    QString m_partPath;
    QString m_finalPath;
    QString m_name;
    bool m_ownsUpload = false;
};

UploadServer::UploadServer(const QString &directory, qint64 quotaBytes,
                           QObject *parent)
    : QObject(parent), m_directory(directory), m_quota(quotaBytes),
      m_reserve(MusicStorage::kReserveBytes)
{
    m_freeBytes = [this] { return MusicStorage::freeBytes(m_directory); };
    connect(&m_server, &QTcpServer::newConnection, this,
            &UploadServer::onNewConnection);
}

UploadServer::~UploadServer()
{
    stop();
}

qint64 UploadServer::effectiveQuota(qint64 used) const
{
    return MusicStorage::limitBytes(m_quota, used, m_freeBytes(), m_reserve);
}

bool UploadServer::start(quint16 port)
{
    if (m_server.isListening())
        return true;
    QDir().mkpath(m_directory);
    removeStaleParts();
    m_failures = 0;
    m_lockout = QDeadlineTimer(qint64(0));
    if (m_server.listen(QHostAddress::AnyIPv4, port))
        return true;
    return m_server.listen(QHostAddress::AnyIPv4, 0);
}

void UploadServer::stop()
{
    m_server.close();
    const QList<Connection *> connections = m_connections;
    for (Connection *connection : connections)
        connection->abort();
    m_uploading = false;
    removeStaleParts();
}

void UploadServer::onNewConnection()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        emit activity();
        if (m_connections.size() >= kMaxConnections) {
            socket->write("HTTP/1.1 503 Service Unavailable\r\n"
                          "Connection: close\r\nContent-Length: 0\r\n"
                          "Retry-After: 1\r\n\r\n");
            connect(socket, &QTcpSocket::disconnected, socket,
                    &QObject::deleteLater);
            socket->disconnectFromHost();
            continue;
        }
        m_connections.append(new Connection(this, socket));
    }
}

bool UploadServer::pinMatches(const QByteArray &given) const
{
    const QByteArray want = m_pin.toUtf8();
    if (want.isEmpty())
        return false;
    // Compare every byte regardless of where the first difference is.
    int diff = want.size() ^ given.size();
    for (int i = 0; i < given.size(); ++i)
        diff |= given.at(i) ^ want.at(i % want.size());
    return diff == 0;
}

void UploadServer::recordPinFailure()
{
    if (++m_failures >= kMaxFailures) {
        m_failures = 0;
        m_lockout = QDeadlineTimer(qint64(m_lockoutMs));
    }
}

void UploadServer::removeStaleParts() const
{
    const QDir dir(m_directory);
    const QStringList stale = dir.entryList(
        {QString::fromLatin1(kPartPrefix) + QLatin1Char('*') +
         QString::fromLatin1(kPartSuffix)},
        QDir::Files | QDir::Hidden);
    for (const QString &name : stale)
        QFile::remove(dir.filePath(name));
}

QVector<UploadServer::FileEntry> UploadServer::scan(const QString &directory)
{
    QVector<FileEntry> files;
    const QDir root(directory);
    if (!root.exists())
        return files;
    QDirIterator it(root.absolutePath(), QDir::Files | QDir::Readable,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (!MusicLibrary::isSupportedSuffix(info.suffix()))
            continue;
        const QString relative = root.relativeFilePath(info.absoluteFilePath());
        // The library shows one level of album folders only.
        if (relative.count(QLatin1Char('/')) > 1)
            continue;
        files.append({relative, info.size()});
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(files.begin(), files.end(),
              [&collator](const FileEntry &a, const FileEntry &b) {
        return collator.compare(a.name, b.name) < 0;
    });
    return files;
}

bool UploadServer::validFileName(const QString &name)
{
    return plainName(name) &&
        MusicLibrary::isSupportedSuffix(QFileInfo(name).suffix());
}

bool UploadServer::validRelativeName(const QString &name)
{
    const QStringList parts = name.split(QLatin1Char('/'));
    if (parts.size() == 1)
        return validFileName(name);
    return parts.size() == 2 && plainName(parts.at(0)) &&
        validFileName(parts.at(1));
}

#include "uploadserver.moc"
