#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QtTest>

#include <memory>

#include "fakenetwork.h"
#include "faketransport.h"
#include "powerdaudiolease.h"
#include "uploadserver.h"
#include "uploadsession.h"
#include "wifinetwork.h"

namespace {

struct Response
{
    int status = 0;
    QByteArray head;
    QByteArray body;

    QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
    QString error() const { return json().value("error").toString(); }
    bool hasHeader(const QByteArray &line) const
    {
        return head.toLower().contains(line.toLower());
    }
};

Response parseResponse(QByteArray raw)
{
    Response response;
    // An interim "100 Continue" comes before the real answer.
    while (raw.startsWith("HTTP/1.1 100")) {
        const int end = raw.indexOf("\r\n\r\n");
        if (end < 0)
            return response;
        raw = raw.mid(end + 4);
    }
    const int end = raw.indexOf("\r\n\r\n");
    if (end < 0)
        return response;
    response.head = raw.left(end);
    response.body = raw.mid(end + 4);
    const QList<QByteArray> status = response.head.left(response.head.indexOf("\r\n")).split(' ');
    if (status.size() >= 2)
        response.status = status.at(1).toInt();
    return response;
}

// One request on its own connection; waits until the server closes it.
Response exchange(quint16 port, const QByteArray &request, int timeoutMs = 8000)
{
    QTcpSocket socket;
    QByteArray raw;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QTcpSocket::connected, &socket,
                     [&] { socket.write(request); });
    QObject::connect(&socket, &QTcpSocket::readyRead, &socket,
                     [&] { raw.append(socket.readAll()); });
    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QTcpSocket::errorOccurred, &loop, &QEventLoop::quit);
    socket.connectToHost(QStringLiteral("127.0.0.1"), port);
    timeout.start(timeoutMs);
    loop.exec();
    raw.append(socket.readAll());
    return parseResponse(raw);
}

QByteArray get(const QString &path, const QByteArray &pin = "123456")
{
    QByteArray request = "GET " + path.toUtf8() + " HTTP/1.1\r\nHost: watch\r\n";
    if (!pin.isEmpty())
        request += "X-Pin: " + pin + "\r\n";
    return request + "\r\n";
}

QByteArray post(const QString &path, const QByteArray &pin = "123456")
{
    QByteArray request = "POST " + path.toUtf8() + " HTTP/1.1\r\nHost: watch\r\n"
                         "Content-Length: 0\r\n";
    if (!pin.isEmpty())
        request += "X-Pin: " + pin + "\r\n";
    return request + "\r\n";
}

QByteArray putHead(const QString &name, qint64 length, const QByteArray &pin = "123456",
                   const QByteArray &extra = QByteArray())
{
    QByteArray request = "PUT /api/upload?name=" + QUrl::toPercentEncoding(name)
                         + " HTTP/1.1\r\nHost: watch\r\n";
    if (!pin.isEmpty())
        request += "X-Pin: " + pin + "\r\n";
    if (length >= 0)
        request += "Content-Length: " + QByteArray::number(length) + "\r\n";
    return request + extra + "\r\n";
}

QByteArray put(const QString &name, const QByteArray &body,
               const QByteArray &pin = "123456",
               const QByteArray &extra = QByteArray())
{
    return putHead(name, body.size(), pin, extra) + body;
}

QByteArray bytes(int size, char fill = 'a')
{
    return QByteArray(size, fill);
}

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(data);
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList partFiles(const QString &dir)
{
    return QDir(dir).entryList({QStringLiteral(".upload-*.part")},
                               QDir::Files | QDir::Hidden);
}

// Wi-Fi bring-up with the radio and the interface replaced by variables.
class TestWifi : public WifiNetwork
{
public:
    quint32 states = WifiNetwork::kMasterBit;
    bool queryWorks = true;
    bool changeWorks = true;
    QString address;
    QList<QPair<quint32, quint32>> changes;

    TestWifi() { setPollIntervalsMs(30, 30); }

protected:
    void queryStates(StatesDone done) override
    {
        const bool ok = queryWorks;
        const quint32 value = states;
        QTimer::singleShot(0, this, [done, ok, value] { done(ok, value); });
    }

    void changeStates(quint32 value, quint32 mask, ChangeDone done) override
    {
        changes.append({value, mask});
        const bool ok = changeWorks;
        if (ok)
            states = (states & ~mask) | (value & mask);
        if (done)
            QTimer::singleShot(0, this, [done, ok] { done(ok); });
    }

    QString currentAddress() const override { return address; }
};

struct ServerRig
{
    QTemporaryDir dir;
    UploadServer server;

    explicit ServerRig(qint64 quota = 1024 * 1024)
        : server(dir.filePath(QStringLiteral("music")), quota)
    {
        server.setPin(QStringLiteral("123456"));
        server.setReserveBytes(0);
    }

    QString music() const { return dir.filePath(QStringLiteral("music")); }
    quint16 start()
    {
        return server.start(0) ? server.port() : 0;
    }
};

struct SessionRig
{
    QTemporaryDir dir;
    UploadServer server;
    FakeNetwork net;
    FakeTransport *transport;
    PowerdAudioLease lease;
    UploadSession session;

    SessionRig()
        : server(dir.filePath(QStringLiteral("music")), 1024 * 1024),
          transport(new FakeTransport),
          lease(transport, QStringLiteral("Wake")),
          session(&server, &net, &lease)
    {
    }
};

} // namespace

class TstUpload : public QObject
{
    Q_OBJECT

private slots:
    // --- file names ---------------------------------------------------------

    void validNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("file");
        QTest::addColumn<bool>("relative");
        QTest::newRow("plain") << "Song.mp3" << true << true;
        QTest::newRow("spaces and unicode") << QString::fromUtf8("Été 01.flac") << true << true;
        QTest::newRow("album") << "Album/Song.ogg" << false << true;
        QTest::newRow("deeper") << "A/B/Song.wav" << false << false;
        QTest::newRow("parent") << "../Song.mp3" << false << false;
        QTest::newRow("absolute") << "/etc/Song.mp3" << false << false;
        QTest::newRow("hidden") << ".Song.mp3" << false << false;
        QTest::newRow("backslash") << "a\\b.mp3" << false << false;
        QTest::newRow("control") << QString::fromUtf8("a\nb.mp3") << false << false;
        QTest::newRow("not audio") << "notes.txt" << false << false;
        QTest::newRow("no suffix") << "song" << false << false;
        QTest::newRow("empty") << "" << false << false;
        QTest::newRow("too long") << QString(130, 'a') + ".mp3" << false << false;
    }

    void validNames()
    {
        QFETCH(QString, name);
        QFETCH(bool, file);
        QFETCH(bool, relative);
        QCOMPARE(UploadServer::validFileName(name), file);
        QCOMPARE(UploadServer::validRelativeName(name), relative);
    }

    void scanMatchesWhatTheLibraryShows()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("b.mp3"), bytes(10));
        writeFile(dir.filePath("A.flac"), bytes(20));
        writeFile(dir.filePath("Album/c.ogg"), bytes(30));
        writeFile(dir.filePath("Album/Deeper/d.mp3"), bytes(5));
        writeFile(dir.filePath(".hidden.mp3"), bytes(5));
        writeFile(dir.filePath("notes.txt"), bytes(5));
        const auto files = UploadServer::scan(dir.path());
        QStringList names;
        qint64 total = 0;
        for (const auto &file : files) {
            names << file.name;
            total += file.size;
        }
        QCOMPARE(names, (QStringList{"A.flac", "Album/c.ogg", "b.mp3"}));
        QCOMPARE(total, qint64(60));
        QVERIFY(UploadServer::scan(dir.filePath("missing")).isEmpty());
    }

    // --- the page and the PIN ----------------------------------------------

    void theWholeApiIsBehindThePinButThePageIsNot()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QVERIFY(port != 0);

        const Response page = exchange(port, get("/", ""));
        QCOMPARE(page.status, 200);
        QVERIFY(page.hasHeader("content-type: text/html"));
        QVERIFY(page.hasHeader("content-security-policy:"));
        QVERIFY(page.body.contains("<html"));

        QCOMPARE(exchange(port, get("/api/list", "")).error(), QStringLiteral("pin-required"));
        const Response wrong = exchange(port, get("/api/list", "000000"));
        QCOMPARE(wrong.status, 401);
        QCOMPARE(wrong.error(), QStringLiteral("bad-pin"));
        QCOMPARE(exchange(port, put("a.mp3", bytes(10), "")).status, 401);
        QCOMPARE(exchange(port, post("/api/delete?name=a.mp3", "")).status, 401);
        // A prefix or a longer PIN is no match either.
        QCOMPARE(exchange(port, get("/api/list", "12345")).status, 401);
        QCOMPARE(exchange(port, get("/api/list", "1234567")).status, 401);

        QCOMPARE(exchange(port, get("/api/list")).status, 200);
        QVERIFY(QDir(rig.music()).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }

    void aServerWithoutAPinRefusesEverything()
    {
        ServerRig rig;
        rig.server.setPin(QString());
        const quint16 port = rig.start();
        QCOMPARE(exchange(port, get("/api/list", "")).status, 401);
        QCOMPARE(exchange(port, get("/api/list", "x")).status, 401);
    }

    void tooManyWrongPinsLockTheApiForAWhile()
    {
        ServerRig rig;
        rig.server.setLockoutMs(400);
        const quint16 port = rig.start();
        for (int i = 0; i < UploadServer::kMaxFailures; ++i)
            QCOMPARE(exchange(port, get("/api/list", "000000")).status, 401);

        const Response locked = exchange(port, get("/api/list"));
        QCOMPARE(locked.status, 429);
        QVERIFY(locked.hasHeader("retry-after:"));
        // The page stays reachable so the user can read the message.
        QCOMPARE(exchange(port, get("/", "")).status, 200);

        QTest::qWait(500);
        QCOMPARE(exchange(port, get("/api/list")).status, 200);
    }

    void aRightPinClearsTheFailureCount()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        for (int round = 0; round < 3; ++round) {
            for (int i = 0; i < UploadServer::kMaxFailures - 1; ++i)
                QCOMPARE(exchange(port, get("/api/list", "000000")).status, 401);
            QCOMPARE(exchange(port, get("/api/list")).status, 200);
        }
    }

    void unknownPathsAndWrongMethods()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QCOMPARE(exchange(port, get("/nope")).status, 404);
        QCOMPARE(exchange(port, get("/api/upload")).status, 405);
        QCOMPARE(exchange(port, get("/api/delete?name=a.mp3")).status, 405);
        QCOMPARE(exchange(port, post("/api/list")).status, 405);
        QCOMPARE(exchange(port, "garbage\r\n\r\n").status, 400);
        QCOMPARE(exchange(port, "GET / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n").status, 501);
    }

    // --- uploads -----------------------------------------------------------

    void anUploadLandsWholeAndShowsInTheList()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QSignalSpy changed(&rig.server, &UploadServer::libraryChanged);

        QByteArray song;
        for (int i = 0; i < 300000; ++i)
            song.append(char(i * 7));
        const Response sent = exchange(port, put(QString::fromUtf8("Été & more.mp3"), song));
        QCOMPARE(sent.status, 200);
        QVERIFY(sent.json().value("ok").toBool());
        QCOMPARE(sent.json().value("size").toInt(), song.size());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(readFile(rig.music() + QString::fromUtf8("/Été & more.mp3")), song);
        QVERIFY(partFiles(rig.music()).isEmpty());

        const QJsonObject list = exchange(port, get("/api/list")).json();
        QCOMPARE(list.value("files").toArray().size(), 1);
        QCOMPARE(list.value("files").toArray().at(0).toObject().value("name").toString(),
                 QString::fromUtf8("Été & more.mp3"));
        QCOMPARE(list.value("used").toInt(), song.size());
        QCOMPARE(list.value("quota").toInt(), 1024 * 1024);
    }

    void aSecondUploadOfTheSameNameReplacesIt()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QCOMPARE(exchange(port, put("a.mp3", bytes(100, 'x'))).status, 200);
        QCOMPARE(exchange(port, put("a.mp3", bytes(40, 'y'))).status, 200);
        QCOMPARE(readFile(rig.music() + "/a.mp3"), bytes(40, 'y'));
        QCOMPARE(UploadServer::scan(rig.music()).size(), 1);
    }

    void unsafeOrUnsupportedNamesAreRefused()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        for (const QString &name : {QStringLiteral("../escape.mp3"), QStringLiteral("a/b.mp3"),
                                    QStringLiteral(".hidden.mp3"), QStringLiteral("notes.txt"),
                                    QStringLiteral("noext"), QStringLiteral("")}) {
            const Response sent = exchange(port, put(name, bytes(10)));
            QCOMPARE(sent.status, 400);
            QCOMPARE(sent.error(), QStringLiteral("bad-name"));
        }
        QVERIFY(!QFile::exists(rig.dir.filePath("escape.mp3")));
        QVERIFY(UploadServer::scan(rig.music()).isEmpty());
    }

    void anUploadNeedsALengthAndABody()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        const Response noLength = exchange(port, putHead("a.mp3", -1));
        QCOMPARE(noLength.status, 411);
        QCOMPARE(exchange(port, putHead("a.mp3", 0)).status, 400);
        QVERIFY(UploadServer::scan(rig.music()).isEmpty());
    }

    void expectContinueIsAnswered()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        const Response sent = exchange(port, put("a.mp3", bytes(1000), "123456",
                                                 "Expect: 100-continue\r\n"));
        QCOMPARE(sent.status, 200);
        QCOMPARE(UploadServer::scan(rig.music()).size(), 1);
    }

    void theQuotaCountsReplacedFilesOnlyOnce()
    {
        ServerRig rig(1000);
        const quint16 port = rig.start();
        QCOMPARE(exchange(port, put("a.mp3", bytes(600))).status, 200);

        const Response tooMuch = exchange(port, put("b.mp3", bytes(600)));
        QCOMPARE(tooMuch.status, 413);
        QCOMPARE(tooMuch.error(), QStringLiteral("quota"));
        QVERIFY(!QFile::exists(rig.music() + "/b.mp3"));
        QVERIFY(partFiles(rig.music()).isEmpty());

        // Replacing a.mp3 frees its own 600 bytes first.
        QCOMPARE(exchange(port, put("a.mp3", bytes(900))).status, 200);
        QCOMPARE(exchange(port, put("a.mp3", bytes(1001))).status, 413);
        QCOMPARE(readFile(rig.music() + "/a.mp3"), bytes(900));
    }

    void aRefusedUploadStillReadsTheWholeBodySoTheBrowserSeesWhy()
    {
        ServerRig rig(1000);
        const quint16 port = rig.start();
        const Response sent = exchange(port, put("a.mp3", bytes(3 * 1024 * 1024)));
        QCOMPARE(sent.status, 413);
        QCOMPARE(sent.error(), QStringLiteral("quota"));
    }

    void aFullDiskIsReportedBeforeAnythingIsWritten()
    {
        ServerRig rig;
        rig.server.setReserveBytes(1LL << 60);
        const quint16 port = rig.start();
        const Response sent = exchange(port, put("a.mp3", bytes(100)));
        QCOMPARE(sent.status, 507);
        QCOMPARE(sent.error(), QStringLiteral("disk-full"));
        QVERIFY(partFiles(rig.music()).isEmpty());
    }

    void theReserveOfFreeSpaceIsNeverUsed()
    {
        ServerRig rig(10000);
        qint64 free = 1500;
        rig.server.setReserveBytes(1000);
        rig.server.setFreeBytesProvider([&free] { return free; });
        const quint16 port = rig.start();

        QCOMPARE(exchange(port, put("a.mp3", bytes(400))).status, 200);
        free = 1100;
        const Response tooMuch = exchange(port, put("b.mp3", bytes(200)));
        QCOMPARE(tooMuch.status, 507);
        QCOMPARE(tooMuch.error(), QStringLiteral("disk-full"));
        QVERIFY(!QFile::exists(rig.music() + "/b.mp3"));
        QCOMPARE(exchange(port, put("b.mp3", bytes(100))).status, 200);

        // The library limit shrinks to what the free space allows: the 500
        // bytes already there plus the 100 spare bytes above the reserve.
        free = 1100;
        const Response list = exchange(port, get("/api/list"));
        QCOMPARE(list.status, 200);
        QCOMPARE(list.json().value("quota").toInt(), 600);
    }

    void theLibrarySizeIsLimited()
    {
        ServerRig rig(1LL << 30);
        const quint16 port = rig.start();
        for (int i = 0; i < 500; ++i)
            writeFile(rig.music() + QStringLiteral("/s%1.mp3").arg(i), bytes(1));
        const Response sent = exchange(port, put("new.mp3", bytes(10)));
        QCOMPARE(sent.status, 409);
        QCOMPARE(sent.error(), QStringLiteral("library-full"));
        // Replacing one of the 500 is still fine.
        QCOMPARE(exchange(port, put("s7.mp3", bytes(10))).status, 200);
    }

    // --- interrupted and concurrent uploads -------------------------------

    void aDroppedUploadLeavesNothingBehind()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QSignalSpy changed(&rig.server, &UploadServer::libraryChanged);
        {
            QTcpSocket client;
            client.connectToHost(QStringLiteral("127.0.0.1"), port);
            QVERIFY(client.waitForConnected(2000));
            client.write(putHead("a.mp3", 1000) + bytes(100));
            client.flush();
            QTRY_VERIFY(!partFiles(rig.music()).isEmpty());
            QCOMPARE(rig.server.connectionCount(), 1);
            client.abort();
        }
        QTRY_VERIFY(partFiles(rig.music()).isEmpty());
        QTRY_COMPARE(rig.server.connectionCount(), 0);
        QVERIFY(!QFile::exists(rig.music() + "/a.mp3"));
        QCOMPARE(changed.count(), 0);
        // The upload slot is free again.
        QCOMPARE(exchange(port, put("a.mp3", bytes(10))).status, 200);
    }

    void onlyOneUploadRunsAtATime()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QTcpSocket first;
        first.connectToHost(QStringLiteral("127.0.0.1"), port);
        QVERIFY(first.waitForConnected(2000));
        first.write(putHead("a.mp3", 1000) + bytes(100));
        first.flush();
        QTRY_VERIFY(!partFiles(rig.music()).isEmpty());

        const Response second = exchange(port, put("b.mp3", bytes(10)));
        QCOMPARE(second.status, 503);
        QCOMPARE(second.error(), QStringLiteral("busy"));
        // Lists and deletes are not held up by it.
        QCOMPARE(exchange(port, get("/api/list")).status, 200);

        first.write(bytes(900));
        first.flush();
        QTRY_VERIFY(QFile::exists(rig.music() + "/a.mp3"));
        QTRY_VERIFY(partFiles(rig.music()).isEmpty());
        QCOMPARE(exchange(port, put("b.mp3", bytes(10))).status, 200);
    }

    void aSilentConnectionIsDropped()
    {
        ServerRig rig;
        rig.server.setIdleTimeoutMs(150);
        const quint16 port = rig.start();
        QTcpSocket client;
        client.connectToHost(QStringLiteral("127.0.0.1"), port);
        QVERIFY(client.waitForConnected(2000));
        QTRY_COMPARE_WITH_TIMEOUT(client.state(), QAbstractSocket::UnconnectedState, 3000);
        QTRY_COMPARE(rig.server.connectionCount(), 0);
    }

    void stoppingTheServerAbortsUploadsAndRemovesPartFiles()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        QTcpSocket client;
        client.connectToHost(QStringLiteral("127.0.0.1"), port);
        QVERIFY(client.waitForConnected(2000));
        client.write(putHead("a.mp3", 1000) + bytes(100));
        client.flush();
        QTRY_VERIFY(!partFiles(rig.music()).isEmpty());

        rig.server.stop();
        QVERIFY(!rig.server.listening());
        QVERIFY(partFiles(rig.music()).isEmpty());
        QTRY_COMPARE(client.state(), QAbstractSocket::UnconnectedState);
    }

    void startRemovesPartFilesLeftByACrash()
    {
        ServerRig rig;
        writeFile(rig.music() + "/.upload-abc.part", bytes(50));
        writeFile(rig.music() + "/keep.mp3", bytes(50));
        QVERIFY(rig.start() != 0);
        QVERIFY(partFiles(rig.music()).isEmpty());
        QVERIFY(QFile::exists(rig.music() + "/keep.mp3"));
    }

    void aTakenPortFallsBackToAFreeOne()
    {
        ServerRig first;
        QVERIFY(first.server.start(0));
        ServerRig second;
        QVERIFY(second.server.start(first.server.port()));
        QVERIFY(second.server.port() != first.server.port());
    }

    // --- deleting ----------------------------------------------------------

    void deleteRemovesTheSongAndAnEmptiedAlbum()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        writeFile(rig.music() + "/a.mp3", bytes(10));
        writeFile(rig.music() + "/Album/one.flac", bytes(10));
        writeFile(rig.music() + "/Album/two.flac", bytes(10));
        QSignalSpy changed(&rig.server, &UploadServer::libraryChanged);

        QCOMPARE(exchange(port, post("/api/delete?name=a.mp3")).status, 200);
        QVERIFY(!QFile::exists(rig.music() + "/a.mp3"));
        QCOMPARE(exchange(port, post("/api/delete?name=Album%2Fone.flac")).status, 200);
        QVERIFY(QDir(rig.music() + "/Album").exists());
        QCOMPARE(exchange(port, post("/api/delete?name=Album%2Ftwo.flac")).status, 200);
        QVERIFY(!QDir(rig.music() + "/Album").exists());
        QCOMPARE(changed.count(), 3);
    }

    void deleteRefusesMissingAndUnsafeNames()
    {
        ServerRig rig;
        const quint16 port = rig.start();
        writeFile(rig.dir.filePath("outside.mp3"), bytes(10));
        writeFile(rig.music() + "/a.mp3", bytes(10));
        QCOMPARE(exchange(port, post("/api/delete?name=missing.mp3")).status, 404);
        QCOMPARE(exchange(port, post("/api/delete?name=..%2Foutside.mp3")).status, 400);
        QCOMPARE(exchange(port, post("/api/delete?name=%2Fetc%2Fpasswd.mp3")).status, 400);
        QCOMPARE(exchange(port, post("/api/delete?name=")).status, 400);
        QVERIFY(QFile::exists(rig.dir.filePath("outside.mp3")));
        QVERIFY(QFile::exists(rig.music() + "/a.mp3"));
    }

    // --- Wi-Fi bring-up -----------------------------------------------------

    void wifiRefusesToStartUnderAirplaneMode()
    {
        TestWifi wifi;
        wifi.states = 0;
        QSignalSpy failed(&wifi, &UploadNetwork::failed);
        wifi.start();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("airplane"));
        QVERIFY(wifi.changes.isEmpty());
    }

    void wifiSwitchesTheRadioOnAndBackOffWhenItWasOff()
    {
        TestWifi wifi;
        wifi.address = QStringLiteral("192.168.1.20");
        QSignalSpy ready(&wifi, &UploadNetwork::addressReady);
        wifi.start();
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.at(0).at(0).toString(), QStringLiteral("192.168.1.20"));
        QCOMPARE(wifi.changes.size(), 1);
        QCOMPARE(wifi.changes.at(0), qMakePair(WifiNetwork::kWifiBit, WifiNetwork::kWifiBit));

        wifi.stop();
        QCOMPARE(wifi.changes.size(), 2);
        QCOMPARE(wifi.changes.at(1), qMakePair(quint32(0), WifiNetwork::kWifiBit));
        QVERIFY(!(wifi.states & WifiNetwork::kWifiBit));
        wifi.stop();
        QCOMPARE(wifi.changes.size(), 2);
    }

    void wifiLeavesARadioItDidNotSwitchOnAlone()
    {
        TestWifi wifi;
        wifi.states |= WifiNetwork::kWifiBit;
        wifi.address = QStringLiteral("10.0.0.7");
        QSignalSpy ready(&wifi, &UploadNetwork::addressReady);
        wifi.start();
        QTRY_COMPARE(ready.count(), 1);
        wifi.stop();
        QVERIFY(wifi.changes.isEmpty());
        QVERIFY(wifi.states & WifiNetwork::kWifiBit);
    }

    void wifiGivesUpWhenNoNetworkIsJoined()
    {
        TestWifi wifi;
        wifi.setJoinTimeoutMs(150);
        QSignalSpy failed(&wifi, &UploadNetwork::failed);
        wifi.start();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("no-network"));
        // It took the radio, so it gives it back.
        QCOMPARE(wifi.changes.last(), qMakePair(quint32(0), WifiNetwork::kWifiBit));
        QVERIFY(!(wifi.states & WifiNetwork::kWifiBit));
    }

    void wifiReportsAFailedRadioRequestAndGivesTheRadioBack()
    {
        TestWifi wifi;
        wifi.changeWorks = false;
        QSignalSpy failed(&wifi, &UploadNetwork::failed);
        wifi.start();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("radio"));

        TestWifi blind;
        blind.queryWorks = false;
        QSignalSpy blindFailed(&blind, &UploadNetwork::failed);
        blind.start();
        QTRY_COMPARE(blindFailed.count(), 1);
        QCOMPARE(blindFailed.at(0).at(0).toString(), QStringLiteral("radio"));
    }

    void wifiFollowsTheAddressWhileItRuns()
    {
        TestWifi wifi;
        wifi.states |= WifiNetwork::kWifiBit;
        wifi.address = QStringLiteral("10.0.0.7");
        QSignalSpy ready(&wifi, &UploadNetwork::addressReady);
        QSignalSpy lost(&wifi, &UploadNetwork::addressLost);
        QSignalSpy failed(&wifi, &UploadNetwork::failed);
        wifi.start();
        QTRY_COMPARE(ready.count(), 1);

        wifi.address = QStringLiteral("10.0.0.9");
        QTRY_COMPARE(ready.count(), 2);
        QCOMPARE(ready.at(1).at(0).toString(), QStringLiteral("10.0.0.9"));

        wifi.address.clear();
        QTRY_COMPARE(lost.count(), 1);
        QVERIFY(failed.isEmpty());
        wifi.address = QStringLiteral("10.0.0.9");
        QTRY_COMPARE(ready.count(), 3);

        // Airplane mode switched on while it runs ends it.
        wifi.states = 0;
        wifi.address.clear();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("airplane"));
        wifi.stop();
    }

    // --- the session -------------------------------------------------------

    void aSessionBringsEverythingUpAndPutsItBack()
    {
        SessionRig rig;
        QSignalSpy changed(&rig.session, &UploadSession::changed);
        QCOMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("off"));

        rig.session.start();
        QCOMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("starting"));
        QCOMPARE(rig.net.starts, 1);
        const QString pin = rig.session.snapshot().value("pin").toString();
        QCOMPARE(pin.size(), 6);
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9]{6}$")).match(pin).hasMatch());
        QCOMPARE(rig.server.pin(), pin);
        QTRY_VERIFY(rig.lease.held());
        QVERIFY(rig.transport->methods.contains("AcquireWakeLease"));

        emit rig.net.addressReady(QStringLiteral("192.168.1.5"));
        const QVariantMap ready = rig.session.snapshot();
        QCOMPARE(ready.value("state").toString(), QStringLiteral("ready"));
        QVERIFY(rig.server.listening());
        QCOMPARE(ready.value("url").toString(),
                 QStringLiteral("http://192.168.1.5:%1/").arg(rig.server.port()));
        QVERIFY(changed.count() >= 2);

        // And the page really is served there.
        QCOMPARE(exchange(rig.server.port(), get("/", "")).status, 200);

        rig.session.stop();
        const QVariantMap off = rig.session.snapshot();
        QCOMPARE(off.value("state").toString(), QStringLiteral("off"));
        QVERIFY(off.value("pin").toString().isEmpty());
        QVERIFY(off.value("url").toString().isEmpty());
        QVERIFY(!rig.server.listening());
        QVERIFY(rig.net.stops >= 1);
        QTRY_VERIFY(rig.transport->methods.contains("ReleaseWakeLease"));
        QVERIFY(!rig.session.active());
    }

    void everyRunGetsItsOwnPin()
    {
        SessionRig rig;
        QSet<QString> pins;
        for (int i = 0; i < 6; ++i) {
            rig.session.start();
            pins.insert(rig.session.snapshot().value("pin").toString());
            rig.session.stop();
        }
        QVERIFY(pins.size() > 1);
    }

    void startingAgainWhileRunningChangesNothing()
    {
        SessionRig rig;
        rig.session.start();
        const QString pin = rig.session.snapshot().value("pin").toString();
        rig.session.start();
        QCOMPARE(rig.net.starts, 1);
        QCOMPARE(rig.session.snapshot().value("pin").toString(), pin);
        rig.session.stop();
    }

    void aFailedNetworkEndsTheRunWithItsReason()
    {
        SessionRig rig;
        rig.session.start();
        emit rig.net.failed(QStringLiteral("airplane"));
        const QVariantMap error = rig.session.snapshot();
        QCOMPARE(error.value("state").toString(), QStringLiteral("error"));
        QCOMPARE(error.value("error").toString(), QStringLiteral("airplane"));
        QVERIFY(error.value("pin").toString().isEmpty());
        QVERIFY(!rig.server.listening());
        QVERIFY(rig.net.stops >= 1);
        QTRY_VERIFY(rig.transport->methods.contains("ReleaseWakeLease"));
        QVERIFY(!rig.session.active());

        // Try again works.
        rig.session.start();
        QCOMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("starting"));
        QVERIFY(rig.session.snapshot().value("error").toString().isEmpty());
        QCOMPARE(rig.net.starts, 2);
        rig.session.stop();
    }

    void aRefusedWakeLeaseEndsTheRun()
    {
        SessionRig rig;
        rig.transport->grant = false;
        rig.session.start();
        QTRY_COMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("error"));
        QCOMPARE(rig.session.snapshot().value("error").toString(), QStringLiteral("power"));
        QVERIFY(rig.net.stops >= 1);
    }

    void theAddressGoingAwayAndComingBackIsFollowed()
    {
        SessionRig rig;
        rig.session.start();
        emit rig.net.addressReady(QStringLiteral("192.168.1.5"));
        emit rig.net.addressLost();
        const QVariantMap waiting = rig.session.snapshot();
        QCOMPARE(waiting.value("state").toString(), QStringLiteral("waiting"));
        QVERIFY(waiting.value("url").toString().isEmpty());
        QVERIFY(rig.session.active());

        emit rig.net.addressReady(QStringLiteral("10.1.1.9"));
        QCOMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("ready"));
        QVERIFY(rig.session.snapshot().value("url").toString().startsWith("http://10.1.1.9:"));
        rig.session.stop();
    }

    void aQuietSessionStopsItself()
    {
        SessionRig rig;
        rig.session.setIdleStopMs(150);
        rig.session.start();
        emit rig.net.addressReady(QStringLiteral("192.168.1.5"));
        QTRY_COMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("error"));
        QCOMPARE(rig.session.snapshot().value("error").toString(), QStringLiteral("idle"));
        QVERIFY(!rig.server.listening());
        QVERIFY(rig.net.stops >= 1);
    }

    void trafficKeepsASessionAliveUntilTheHardLimit()
    {
        SessionRig rig;
        rig.session.setIdleStopMs(300);
        rig.session.setMaxSessionMs(900);
        rig.session.start();
        emit rig.net.addressReady(QStringLiteral("192.168.1.5"));
        for (int i = 0; i < 5; ++i) {
            QTest::qWait(100);
            emit rig.server.activity();
        }
        QCOMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("ready"));
        // The idle timer never runs out here, but the hard limit does.
        for (int i = 0; i < 12 && rig.session.active(); ++i) {
            QTest::qWait(100);
            emit rig.server.activity();
        }
        QCOMPARE(rig.session.snapshot().value("state").toString(), QStringLiteral("error"));
        QCOMPARE(rig.session.snapshot().value("error").toString(), QStringLiteral("limit"));
    }

    void anUploadBumpsTheLibraryRevision()
    {
        SessionRig rig;
        rig.session.start();
        emit rig.net.addressReady(QStringLiteral("127.0.0.1"));
        QSignalSpy library(&rig.session, &UploadSession::libraryChanged);
        const int before = rig.session.snapshot().value("revision").toInt();

        const QByteArray pin = rig.session.snapshot().value("pin").toString().toUtf8();
        QCOMPARE(exchange(rig.server.port(), put("a.mp3", bytes(10), pin)).status, 200);
        QCOMPARE(library.count(), 1);
        QCOMPARE(rig.session.snapshot().value("revision").toInt(), before + 1);
        rig.session.stop();
    }
};

QTEST_MAIN(TstUpload)
#include "tst_upload.moc"
