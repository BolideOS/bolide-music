#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#include "audiooutput.h"
#include "audiosession.h"
#include "directtransport.h"
#include "fakebackend.h"
#include "fakenetwork.h"
#include "faketransport.h"
#include "musicclient.h"
#include "musiclibrary.h"
#include "musicplayer.h"
#include "musicservice.h"
#include "powerdaudiolease.h"
#include "resumestore.h"
#include "uploadserver.h"
#include "uploadsession.h"

namespace {

QStringList g_warnings;
QtMessageHandler g_previousHandler = nullptr;

void collectWarnings(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (type == QtWarningMsg || type == QtCriticalMsg)
        g_warnings.append(message);
    if (g_previousHandler)
        g_previousHandler(type, context, message);
}

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(data);
}

QQuickItem *findItem(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name)
        return parent;
    const auto children = parent->childItems();
    for (QQuickItem *child : children) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

// The music service without the sound: the real player, audio session and
// output against a fake pactl, a fake powerd and a fake decoder.
struct Service
{
    std::unique_ptr<AudioSession> session;
    std::unique_ptr<FakeBackend> backend;
    std::unique_ptr<MusicPlayer> player;
    std::unique_ptr<ResumeStore> places;
    std::unique_ptr<MusicService> service;

    Service(PowerdAudioLease *lease, AudioOutput *output, UploadSession *upload = nullptr,
            const QString &musicDir = QString(), const QString &stateFile = QString())
        : session(new AudioSession(lease, output)),
          backend(new FakeBackend),
          player(new MusicPlayer(session.get(), output, backend.get())),
          service(new MusicService(player.get()))
    {
        if (!musicDir.isEmpty()) {
            places.reset(new ResumeStore(stateFile, musicDir));
            player->setResumeStore(places.get());
            player->setMusicDirectory(musicDir);
        }
        service->setUpload(upload);
    }
};

// The Wi-Fi upload on fakes for the radio and the wake lease.
struct Upload
{
    UploadServer server;
    FakeNetwork net;
    FakeTransport *wake;
    PowerdAudioLease lease;
    UploadSession session;

    explicit Upload(const QString &musicDir)
        : server(musicDir, 1024LL * 1024),
          wake(new FakeTransport),
          lease(wake, QStringLiteral("Wake")),
          session(&server, &net, &lease)
    {
        server.setReserveBytes(0);
    }
};

// Everything the app runs on except the sound itself: the real QML and
// MusicClient talking to the real service object through an in-process
// transport. The window can be closed and opened again while the service,
// and with it the music, goes on.
struct Rig
{
    QTemporaryDir dir;
    std::unique_ptr<MusicLibrary> library;
    std::unique_ptr<AudioOutput> output;
    FakeTransport *powerd = nullptr;
    std::unique_ptr<PowerdAudioLease> lease;
    std::unique_ptr<Upload> upload;
    std::unique_ptr<Service> music;
    std::unique_ptr<Service> restarted;
    DirectTransport *transport = nullptr;
    std::unique_ptr<MusicClient> client;
    std::unique_ptr<QQuickView> view;

    QString path(const QString &name) const { return dir.filePath(name); }
    QQuickItem *root() const { return view->rootObject(); }
    QQuickItem *item(const QString &name) const { return findItem(root(), name); }
    FakeBackend *backend() const { return music->backend.get(); }
    AudioSession *session() const { return music->session.get(); }

    QString viewName() const { return root()->property("view").toString(); }
    QString text(const QString &name) const { return item(name)->property("text").toString(); }

    QString trackPath(int index) const
    {
        return library->tracks().at(index).toMap().value("path").toString();
    }

    void click(QQuickItem *item, qreal x = -1, qreal y = -1)
    {
        const QPointF local(x < 0 ? item->width() / 2 : x, y < 0 ? item->height() / 2 : y);
        QTest::mouseClick(view.get(), Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(local).toPoint());
    }

    void clickNamed(const QString &name)
    {
        QQuickItem *target = item(name);
        QVERIFY2(target, qPrintable(name));
        click(target);
    }

    void clickRow(const QString &listName, int row)
    {
        QQuickItem *delegate = rowItem(listName, row);
        QVERIFY(delegate);
        click(delegate);
    }

    QQuickItem *rowItem(const QString &listName, int row)
    {
        QQuickItem *list = item(listName);
        if (!list)
            return nullptr;
        QQuickItem *content = list->property("contentItem").value<QQuickItem *>();
        if (!content)
            return nullptr;
        // The content item also holds placeholders that are not delegates;
        // the view stacks its delegates above them. Rows are the visible
        // delegates, top to bottom.
        QList<QQuickItem *> rows;
        const auto children = content->childItems();
        for (QQuickItem *child : children) {
            if (child->width() > 0 && child->z() > 0)
                rows.append(child);
        }
        std::sort(rows.begin(), rows.end(),
                  [](QQuickItem *a, QQuickItem *b) { return a->y() < b->y(); });
        return rows.value(row);
    }

    // The progress bar under a song, or null when the row has none yet.
    QQuickItem *placeBar(int row)
    {
        QQuickItem *delegate = rowItem(QStringLiteral("libraryList"), row);
        return delegate ? findItem(delegate, QStringLiteral("libraryPlace")) : nullptr;
    }

    bool placeShown(int row)
    {
        QQuickItem *bar = placeBar(row);
        return bar && bar->isVisible();
    }

    // Holds a finger on the row until the press-and-hold fires.
    void holdRow(const QString &listName, int row)
    {
        QQuickItem *delegate = rowItem(listName, row);
        QVERIFY(delegate);
        const QPoint at = delegate->mapToScene(QPointF(delegate->width() / 2,
                                                       delegate->height() / 2)).toPoint();
        QTest::mousePress(view.get(), Qt::LeftButton, Qt::NoModifier, at);
        QTest::qWait(1100);
        QTest::mouseRelease(view.get(), Qt::LeftButton, Qt::NoModifier, at);
    }

    // Opens the app window on the running service, as invoker would.
    bool openWindow()
    {
        client.reset(new MusicClient(transport));
        view.reset(new QQuickView);
        QQmlEngine *engine = view->engine();
        engine->addImportPath(QStringLiteral(STUB_QML_DIR));
        engine->addImportPath(QStringLiteral(UI_QML_DIR));
        engine->addImportPath(QStringLiteral(UI_MOCK_QML_DIR));
        QQmlContext *context = view->rootContext();
        context->setContextProperty(QStringLiteral("musicLibrary"), library.get());
        context->setContextProperty(QStringLiteral("musicClient"), client.get());
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->resize(320, 360);
        view->setSource(QUrl::fromLocalFile(QStringLiteral(MAIN_QML)));
        if (view->status() != QQuickView::Ready)
            return false;
        view->show();
        return QTest::qWaitForWindowExposed(view.get());
    }

    // Closes the window, as the shell does when the display turns off. The
    // transport belongs to the client, so it is detached first.
    void closeWindow()
    {
        view.reset();
        transport->setParent(nullptr);
        client.reset();
    }
};

} // namespace

class TstUi : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<Rig> m_rig;

    Rig &rig() { return *m_rig; }

    void buildRig(int trackCount)
    {
        m_rig.reset(new Rig);
        QVERIFY(m_rig->dir.isValid());
        for (int i = 0; i < trackCount; ++i) {
            writeFile(m_rig->path(QStringLiteral("music/Song %1.mp3").arg(QChar('A' + i))),
                      QByteArray(2048, 'x'));
        }
        writeFile(m_rig->path("pactl/sinks"),
                  "0\tsink.primary_output\tmodule-droid-card\ts16le 2ch 48000Hz\tSUSPENDED\n");
        writeFile(m_rig->path("pactl/up"), "x");
        qputenv("FAKE_PACTL_DIR", m_rig->path("pactl").toLocal8Bit());

        m_rig->library.reset(new MusicLibrary(m_rig->path("music"), 1024LL * 1024));
        m_rig->library->setResumeFile(m_rig->path("state/positions.json"));
        m_rig->output.reset(new AudioOutput(m_rig->path("settings.ini")));
        m_rig->powerd = new FakeTransport;
        m_rig->lease.reset(new PowerdAudioLease(m_rig->powerd));
        m_rig->upload.reset(new Upload(m_rig->path("music")));
        m_rig->music.reset(new Service(m_rig->lease.get(), m_rig->output.get(),
                                       &m_rig->upload->session, m_rig->path("music"),
                                       m_rig->path("state/positions.json")));
        m_rig->transport = new DirectTransport(m_rig->music->service.get());
        m_rig->library->refresh();

        QVERIFY2(m_rig->openWindow(), "main.qml did not load");
    }

    // Taps the first song and waits until the decoder has been told to play.
    void startFirstSong()
    {
        rig().clickRow("libraryList", 0);
        QTRY_VERIFY_WITH_TIMEOUT(rig().backend()->calls.contains("play"), 8000);
    }

private slots:
    void initTestCase()
    {
        qputenv("BOLIDE_PACTL", FAKE_PACTL);
        g_previousHandler = qInstallMessageHandler(collectWarnings);
    }

    void cleanupTestCase() { qInstallMessageHandler(g_previousHandler); }

    void init()
    {
        g_warnings.clear();
        buildRig(3);
    }

    void cleanup()
    {
        // The client owns the transport; the rig must not delete it twice.
        m_rig.reset();
        // Binding loops, type errors and unassignable properties are only
        // warnings to QML: any at all fails the test.
        QVERIFY2(g_warnings.isEmpty(), qPrintable(g_warnings.join('\n')));
    }

    void libraryListsTheSongsAndTheUsage()
    {
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QCOMPARE(rig().root()->property("tracks").toList().size(), 3);
        QVERIFY(!rig().item("libraryEmpty")->isVisible());
        QVERIFY(!rig().item("libraryNowPlaying")->isVisible());
        QCOMPARE(rig().item("libraryList")->property("count").toInt(), 3);
        QVERIFY(rig().item("libraryUsage")->property("text").toString().contains(" of "));
    }

    void anEmptyLibraryShowsHowToFillIt()
    {
        buildRig(0);
        QVERIFY(rig().item("libraryEmpty")->isVisible());
        QCOMPARE(rig().item("libraryList")->property("count").toInt(), 0);
    }

    void tappingASongBringsUpAudioAndPlaysIt()
    {
        rig().clickRow("libraryList", 0);
        QCOMPARE(rig().viewName(), QStringLiteral("player"));
        QTRY_COMPARE(rig().text("playerStatus"), QStringLiteral("Starting audio..."));
        QVERIFY(rig().client->wantPlay());

        QTRY_VERIFY_WITH_TIMEOUT(rig().backend()->calls.contains("play"), 8000);
        QCOMPARE(rig().session()->state(), AudioSession::Ready);
        QVERIFY(rig().lease->held());
        QCOMPARE(rig().backend()->source.toLocalFile(), rig().trackPath(0));
        // Speaker volume 0.3, squared.
        QVERIFY(qAbs(rig().backend()->gain - 0.09) < 1e-6);
        QTRY_COMPARE(rig().text("playerTitle"), QStringLiteral("Song A"));
        QTRY_VERIFY(rig().text("playerStatus").contains(" / "));
        QCOMPARE(rig().root()->property("index").toInt(), 0);

        // Back in the library the song stays reachable from the now-playing bar.
        rig().clickNamed("playerBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(rig().item("libraryNowPlaying")->isVisible());
    }

    void pausingAndPlayingGoThroughTheService()
    {
        startFirstSong();
        QTRY_VERIFY(rig().client->wantPlay());

        rig().clickNamed("playerPlay");
        QTRY_COMPARE(rig().backend()->calls.last(), QStringLiteral("pause"));
        QTRY_VERIFY(!rig().client->wantPlay());
        QVERIFY(rig().lease->held());

        rig().clickNamed("playerPlay");
        QTRY_COMPARE(rig().backend()->calls.last(), QStringLiteral("play"));
        QTRY_VERIFY(rig().client->wantPlay());
    }

    void aReleasedSongShowsWhereItWasAndResumesThere()
    {
        startFirstSong();
        rig().backend()->pos = 42000;
        rig().clickNamed("playerPlay");
        QTRY_VERIFY(!rig().client->wantPlay());

        // The idle release in the service handed the audio path back.
        rig().music->player->releaseAudio();
        QCOMPARE(rig().session()->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        QTRY_VERIFY(rig().text("playerStatus").startsWith("0:42"));
        QCOMPARE(rig().viewName(), QStringLiteral("player"));

        rig().clickNamed("playerPlay");
        QTRY_COMPARE_WITH_TIMEOUT(rig().session()->state(), AudioSession::Ready, 8000);
        QTRY_COMPARE(rig().backend()->source.toLocalFile(), rig().trackPath(0));
        rig().backend()->finishLoading();
        QCOMPARE(rig().backend()->calls.last(), QStringLiteral("seek:42000"));
    }

    void nextPreviousAndEndOfMediaMoveThroughTheList()
    {
        startFirstSong();
        rig().clickNamed("playerNext");
        QTRY_COMPARE(rig().backend()->source.toLocalFile(), rig().trackPath(1));
        QTRY_COMPARE(rig().root()->property("index").toInt(), 1);
        QTRY_COMPARE(rig().text("playerTitle"), QStringLiteral("Song B"));

        // A song that has just started goes back to the previous one.
        rig().clickNamed("playerPrevious");
        QTRY_COMPARE(rig().root()->property("index").toInt(), 0);

        // The end of a song continues with the next one.
        rig().backend()->reachEnd();
        QTRY_COMPARE(rig().root()->property("index").toInt(), 1);

        // The end of the last one stops, and the song stays shown.
        QMetaObject::invokeMethod(rig().root(), "playIndex", Q_ARG(QVariant, 2));
        QTRY_COMPARE(rig().root()->property("index").toInt(), 2);
        rig().backend()->reachEnd();
        QTRY_VERIFY(!rig().client->wantPlay());
        QCOMPARE(rig().root()->property("index").toInt(), 2);
    }

    void aRefusedLeaseIsReportedAndRetryable()
    {
        rig().powerd->grant = false;
        rig().clickRow("libraryList", 0);
        QTRY_COMPARE_WITH_TIMEOUT(rig().session()->state(), AudioSession::Failed, 5000);
        QTRY_COMPARE(rig().text("playerStatus"),
                     QStringLiteral("The audio system did not start."));
        QVERIFY(!rig().client->wantPlay());
        QVERIFY(!rig().backend()->calls.contains("play"));

        rig().powerd->grant = true;
        rig().clickNamed("playerPlay");
        QTRY_VERIFY_WITH_TIMEOUT(rig().backend()->calls.contains("play"), 8000);
        QTRY_VERIFY(rig().text("playerStatus").contains(" / "));
    }

    void aPlaybackErrorParksTheSongWithAMessage()
    {
        startFirstSong();
        rig().backend()->breakDown();
        QTRY_COMPARE(rig().text("playerStatus"), QStringLiteral("Could not play this song."));
        QVERIFY(!rig().client->wantPlay());
    }

    void volumeButtonsStepTheOutputVolume()
    {
        startFirstSong();
        QVERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.3)));
        rig().clickNamed("playerVolumeUp");
        QTRY_VERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.4)));
        rig().clickNamed("playerVolumeDown");
        rig().clickNamed("playerVolumeDown");
        QTRY_VERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.2)));
        QTRY_COMPARE(rig().text("playerVolume"), QStringLiteral("20%"));
    }

    void switchingTheOutputKeepsAudioUpAndKeepsTheVolumePerOutput()
    {
        startFirstSong();
        rig().clickNamed("playerBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        rig().clickNamed("libraryOutput");
        QCOMPARE(rig().viewName(), QStringLiteral("output"));
        QCOMPARE(rig().item("outputList")->property("count").toInt(), 1);
        QVERIFY(rig().item("outputNote")->isVisible());

        QVERIFY(QMetaObject::invokeMethod(rig().root(), "chooseOutput",
                                          Q_ARG(QVariant, QStringLiteral("C8:24:78:B6:4D:20"))));
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_COMPARE(rig().output->selected(), QStringLiteral("C8:24:78:B6:4D:20"));
        // The switch keeps the audio lease so PulseAudio and the Bluetooth
        // link stay up while the new output connects.
        QVERIFY(rig().lease->held());
        QCOMPARE(rig().session()->state(), AudioSession::Starting);
        rig().music->player->releaseAudio();
        QCOMPARE(rig().session()->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        // Let the cancelled session's last pactl call finish before the rig goes.
        QTest::qWait(300);
        QVERIFY(qAbs(rig().backend()->gain - 0.36) < 1e-6);
        QTRY_COMPARE(rig().client->selected(), QStringLiteral("C8:24:78:B6:4D:20"));

        // The speaker is the first row, and picking it goes back to it. A
        // chosen speaker that is not connected is not listed.
        rig().clickNamed("libraryOutput");
        QCOMPARE(rig().item("outputList")->property("count").toInt(), 1);
        rig().clickRow("outputList", 0);
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_COMPARE(rig().output->selected(), QStringLiteral("speaker"));
    }

    void onlyConnectedSpeakersAreOffered()
    {
        const auto device = [](const QString &name, const QString &address, bool connected) {
            return QVariantMap{{"name", name}, {"address", address},
                               {"connected", connected}, {"path", QString()}};
        };
        // Set the view directly: opening it asks BlueZ again, and the test
        // machine has none.
        rig().root()->setProperty("view", QStringLiteral("output"));
        rig().output->setDevices({device("EDIFIER", "C8:24:78:B6:4D:20", false),
                                  device("JBL Go", "11:22:33:44:55:66", true)}, true);
        QTRY_COMPARE(rig().item("outputList")->property("count").toInt(), 2);
        QVERIFY(!rig().item("outputNote")->isVisible());
        QTRY_VERIFY(rig().rowItem("outputList", 1));
        rig().clickRow("outputList", 1);
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_COMPARE(rig().output->selected(), QStringLiteral("11:22:33:44:55:66"));

        rig().root()->setProperty("view", QStringLiteral("output"));
        rig().output->setDevices({device("EDIFIER", "C8:24:78:B6:4D:20", false),
                                  device("JBL Go", "11:22:33:44:55:66", false)}, true);
        QTRY_COMPARE(rig().item("outputList")->property("count").toInt(), 1);
        QVERIFY(rig().item("outputNote")->isVisible());
    }

    void closingTheWindowLeavesTheMusicPlaying()
    {
        startFirstSong();
        QTRY_VERIFY(rig().client->wantPlay());
        const QStringList before = rig().backend()->calls;

        // The shell closes the app five seconds after the display turns off.
        rig().closeWindow();
        QTest::qWait(100);
        QCOMPARE(rig().backend()->calls, before);
        QCOMPARE(rig().session()->state(), AudioSession::Ready);
        QVERIFY(rig().lease->held());

        // Opening the app again lands on the song that is playing.
        QVERIFY(rig().openWindow());
        QTRY_COMPARE(rig().viewName(), QStringLiteral("player"));
        QTRY_COMPARE(rig().text("playerTitle"), QStringLiteral("Song A"));
        QVERIFY(rig().client->wantPlay());
        QCOMPARE(rig().backend()->calls, before);
    }

    void aWindowOpenedOnAnIdleServiceStaysOnTheList()
    {
        rig().closeWindow();
        QVERIFY(rig().openWindow());
        QTest::qWait(50);
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(!rig().item("libraryNowPlaying")->isVisible());
    }

    void aRestartedServiceThatForgotTheSongSendsTheWindowBackToTheList()
    {
        startFirstSong();
        QTRY_COMPARE(rig().text("playerTitle"), QStringLiteral("Song A"));

        rig().restarted.reset(new Service(rig().lease.get(), rig().output.get()));
        rig().transport->setService(rig().restarted->service.get());
        rig().clickNamed("playerPlay");
        QTRY_COMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(!rig().item("libraryNowPlaying")->isVisible());
    }

    void anUnreachableServiceIsReportedInsteadOfHanging()
    {
        rig().transport->reachable = false;
        rig().clickRow("libraryList", 0);
        QTRY_COMPARE(rig().text("playerStatus"),
                     QStringLiteral("The audio system did not start."));
        QVERIFY(!rig().client->wantPlay());
    }

    // --- where songs were left, and deleting them ----------------------------

    void aSongThatWasLeftShowsHowFarItGot()
    {
        QVERIFY(rig().placeBar(1));
        QVERIFY(!rig().placeShown(1));

        QVERIFY(rig().music->places->save(rig().trackPath(1), 60000, 240000));
        rig().library->reloadResume();
        QTRY_VERIFY(rig().placeShown(1));
        QVERIFY(!rig().placeShown(0));
        QQuickItem *fill = rig().placeBar(1)->childItems().value(0);
        QVERIFY(fill);
        QVERIFY(qAbs(fill->width() / fill->parentItem()->width() - 0.25) < 0.02);

        // Tapping the song resumes it there, through the service.
        rig().clickRow("libraryList", 1);
        QTRY_VERIFY_WITH_TIMEOUT(rig().backend()->calls.contains("play"), 8000);
        rig().backend()->finishLoading();
        QCOMPARE(rig().backend()->calls.last(), QStringLiteral("seek:60000"));
    }

    void pausingASongUpdatesTheListWhenYouGoBack()
    {
        startFirstSong();
        rig().backend()->pos = 100000;
        rig().clickNamed("playerPlay");
        QTRY_VERIFY(!rig().client->wantPlay());
        rig().clickNamed("playerBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_VERIFY(rig().placeShown(0));
    }

    void holdingASongAsksAndKeepKeepsIt()
    {
        rig().holdRow("libraryList", 1);
        QCOMPARE(rig().viewName(), QStringLiteral("delete"));
        // The hold did not also start the song.
        QVERIFY(!rig().backend()->calls.contains("play"));
        QCOMPARE(rig().text("deleteSong"), QStringLiteral("Song B"));
        QVERIFY(rig().text("deleteDetail").contains("MB"));

        rig().clickNamed("deleteKeep");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(QFile::exists(rig().trackPath(1)));
        QCOMPARE(rig().item("libraryList")->property("count").toInt(), 3);

        rig().holdRow("libraryList", 1);
        QCOMPARE(rig().viewName(), QStringLiteral("delete"));
        rig().clickNamed("deleteBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(QFile::exists(rig().trackPath(1)));
    }

    void theDeletePageNamesWhereTheSongWasLeft()
    {
        QVERIFY(rig().music->places->save(rig().trackPath(2), 3725000, 7200000));
        rig().library->reloadResume();
        rig().holdRow("libraryList", 2);
        QCOMPARE(rig().viewName(), QStringLiteral("delete"));
        QVERIFY(rig().text("deleteDetail").endsWith("Stopped at 1:02:05"));
    }

    void deletingASongRemovesTheFileTheEntryAndTheRow()
    {
        const QString doomed = rig().trackPath(1);
        QVERIFY(rig().music->places->save(doomed, 60000, 240000));
        rig().library->reloadResume();

        rig().holdRow("libraryList", 1);
        rig().clickNamed("deleteConfirm");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_COMPARE(rig().item("libraryList")->property("count").toInt(), 2);
        QVERIFY(!QFile::exists(doomed));
        QCOMPARE(rig().music->places->resumeMs(doomed), 0LL);
        QVERIFY(!rig().library->resume().contains(doomed));
        QCOMPARE(rig().library->tracks().size(), 2);
    }

    void deletingTheSongThatPlaysStopsTheMusic()
    {
        startFirstSong();
        const QString playing = rig().trackPath(0);
        rig().clickNamed("playerBack");
        QTRY_VERIFY(rig().item("libraryNowPlaying")->isVisible());

        rig().holdRow("libraryList", 0);
        QCOMPARE(rig().viewName(), QStringLiteral("delete"));
        rig().clickNamed("deleteConfirm");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_VERIFY(!rig().item("libraryNowPlaying")->isVisible());
        QVERIFY(!QFile::exists(playing));
        QVERIFY(!rig().client->wantPlay());
        QVERIFY(rig().client->path().isEmpty());
        QVERIFY(!rig().backend()->hasSource());
        QTRY_COMPARE(rig().item("libraryList")->property("count").toInt(), 2);
    }

    void everyControlIsBigAndOutsideTheShellGestureBand()
    {
        // At least 44 px wide and tall (the item is the touch box), and the
        // top-left controls start clear of the shell's edge-swipe band.
        const qreal edge = 360 * 0.1;
        const auto checkPills = [this](const QStringList &names) {
            for (const QString &name : names) {
                QQuickItem *pill = rig().item(name);
                QVERIFY2(pill, qPrintable(name));
                QVERIFY2(pill->isVisible(), qPrintable(name));
                QVERIFY2(pill->width() >= 44, qPrintable(name));
                QVERIFY2(pill->height() >= 44, qPrintable(name));
            }
        };

        // The library has no song playing: only the output button.
        checkPills({"libraryOutput", "libraryAdd"});
        QVERIFY(rig().item("libraryAdd")->mapToScene(QPointF(0, 0)).y() >= edge);
        // Neither pill is squeezed out of the header or onto the other.
        QVERIFY(rig().item("libraryAdd")->mapToScene(QPointF(0, 0)).x()
                + rig().item("libraryAdd")->width()
                <= rig().item("libraryOutput")->mapToScene(QPointF(0, 0)).x());
        QVERIFY(rig().item("libraryOutput")->mapToScene(QPointF(0, 0)).y() >= edge);

        startFirstSong();
        checkPills({"playerBack", "playerPrevious", "playerPlay", "playerNext",
                    "playerVolumeDown", "playerVolumeUp"});
        const QPointF back = rig().item("playerBack")->mapToScene(QPointF(0, 0));
        QVERIFY(back.x() >= edge);
        QVERIFY(back.y() >= edge);

        rig().clickNamed("playerBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_VERIFY(rig().item("libraryNowPlaying")->isVisible());
        checkPills({"libraryOutput", "libraryAdd", "libraryPlay"});

        rig().clickNamed("libraryOutput");
        QCOMPARE(rig().viewName(), QStringLiteral("output"));
        checkPills({"outputBack"});
        const QPointF outputBack = rig().item("outputBack")->mapToScene(QPointF(0, 0));
        QVERIFY(outputBack.x() >= edge);
        QVERIFY(outputBack.y() >= edge);

        rig().clickNamed("outputBack");
        rig().clickNamed("libraryAdd");
        QCOMPARE(rig().viewName(), QStringLiteral("upload"));
        checkPills({"uploadBack", "uploadStop"});
        const QPointF uploadBack = rig().item("uploadBack")->mapToScene(QPointF(0, 0));
        QVERIFY(uploadBack.x() >= edge);
        QVERIFY(uploadBack.y() >= edge);

        rig().clickNamed("uploadBack");
        rig().holdRow("libraryList", 0);
        QCOMPARE(rig().viewName(), QStringLiteral("delete"));
        checkPills({"deleteBack", "deleteKeep", "deleteConfirm"});
        const QPointF deleteBack = rig().item("deleteBack")->mapToScene(QPointF(0, 0));
        QVERIFY(deleteBack.x() >= edge);
        QVERIFY(deleteBack.y() >= edge);
        // Both choices are on screen without scrolling.
        QQuickItem *confirm = rig().item("deleteConfirm");
        QVERIFY(confirm->mapToScene(QPointF(0, confirm->height())).y() <= 360);
    }

    void theServiceReportsTheUploadAndDoesNotQuitWhileItRuns()
    {
        MusicService *service = rig().music->service.get();
        service->setQuitIdleMs(150);
        QSignalSpy quit(service, &MusicService::quitRequested);

        const QJsonObject idle = QJsonDocument::fromJson(service->Snapshot().toUtf8()).object();
        QCOMPARE(idle.value("upload").toObject().value("state").toString(), QStringLiteral("off"));

        service->StartUpload();
        QTRY_VERIFY(rig().upload->session.active());
        emit rig().upload->net.addressReady(QStringLiteral("192.168.1.5"));
        const QJsonObject up = QJsonDocument::fromJson(service->Snapshot().toUtf8()).object();
        QCOMPARE(up.value("upload").toObject().value("state").toString(), QStringLiteral("ready"));
        QCOMPARE(up.value("upload").toObject().value("pin").toString().size(), 6);

        QTest::qWait(500);
        QVERIFY(quit.isEmpty());

        service->StopUpload();
        QVERIFY(quit.wait(2000));
    }

    void theEmptyLibraryOffersAddingSongs()
    {
        buildRig(0);
        QVERIFY(rig().item("libraryAddEmpty")->isVisible());
        QVERIFY(rig().item("libraryAddEmpty")->height() >= 44);
        rig().clickNamed("libraryAddEmpty");
        QCOMPARE(rig().viewName(), QStringLiteral("upload"));
        QVERIFY(rig().transport->methods.contains("StartUpload"));
    }

    void theUploadViewShowsTheAddressAndPinAndStopEndsIt()
    {
        rig().clickNamed("libraryAdd");
        QCOMPARE(rig().viewName(), QStringLiteral("upload"));
        QTRY_VERIFY(rig().upload->session.active());
        QTRY_VERIFY(rig().item("uploadProgress")->isVisible());
        QCOMPARE(rig().text("uploadProgress"), QStringLiteral("Connecting to Wi-Fi..."));
        QVERIFY(!rig().item("uploadAddress")->isVisible());

        emit rig().upload->net.addressReady(QStringLiteral("192.168.1.5"));
        const QString port = QString::number(rig().upload->server.port());
        QTRY_COMPARE(rig().text("uploadAddress"), QStringLiteral("192.168.1.5:") + port);
        const QString pin = rig().upload->session.snapshot().value("pin").toString();
        QCOMPARE(rig().text("uploadPin"), pin.left(3) + " " + pin.mid(3));
        QVERIFY(!rig().item("uploadProgress")->isVisible());
        QVERIFY(!rig().item("uploadRetry")->isVisible());

        rig().clickNamed("uploadStop");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_VERIFY(!rig().upload->session.active());
        QVERIFY(rig().transport->methods.contains("StopUpload"));
        QVERIFY(rig().upload->net.stops >= 1);
    }

    void leavingTheUploadViewLeavesItRunningAndReopeningFindsIt()
    {
        rig().clickNamed("libraryAdd");
        QTRY_VERIFY(rig().upload->session.active());
        emit rig().upload->net.addressReady(QStringLiteral("192.168.1.5"));
        QTRY_VERIFY(rig().item("uploadAddress")->isVisible());

        rig().clickNamed("uploadBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(rig().upload->session.active());

        // The shell closes the window after the display turns off; the
        // service and the upload go on, and the new window shows it.
        rig().closeWindow();
        QVERIFY(rig().openWindow());
        QTRY_COMPARE(rig().viewName(), QStringLiteral("upload"));
        QVERIFY(rig().item("uploadAddress")->isVisible());
        QVERIFY(rig().upload->session.active());
    }

    void aFailedUploadIsExplainedAndCanBeRetried()
    {
        rig().clickNamed("libraryAdd");
        QTRY_VERIFY(rig().upload->session.active());
        emit rig().upload->net.failed(QStringLiteral("airplane"));
        QTRY_VERIFY(rig().item("uploadError")->isVisible());
        QCOMPARE(rig().text("uploadError"),
                 QStringLiteral("Airplane mode is on. Turn it off to add songs."));
        QVERIFY(!rig().item("uploadStop")->isVisible());

        rig().clickNamed("uploadRetry");
        QTRY_COMPARE(rig().upload->net.starts, 2);
        QTRY_VERIFY(rig().item("uploadProgress")->isVisible());
        QVERIFY(!rig().item("uploadError")->isVisible());
    }

    void anUnreachableServiceIsReportedOnTheUploadView()
    {
        rig().transport->reachable = false;
        rig().clickNamed("libraryAdd");
        QTRY_VERIFY(rig().item("uploadRetry")->isVisible());
        QCOMPARE(rig().text("uploadError"), QStringLiteral("Could not start the upload page."));
    }

    void songsAddedFromTheBrowserAppearInTheList()
    {
        QCOMPARE(rig().item("libraryList")->property("count").toInt(), 3);
        rig().clickNamed("libraryAdd");
        QTRY_VERIFY(rig().upload->session.active());
        emit rig().upload->net.addressReady(QStringLiteral("127.0.0.1"));

        const QByteArray pin = rig().upload->session.snapshot().value("pin").toString().toUtf8();
        QTcpSocket client;
        client.connectToHost(QStringLiteral("127.0.0.1"), rig().upload->server.port());
        QVERIFY(client.waitForConnected(2000));
        client.write("PUT /api/upload?name=Song%20D.mp3 HTTP/1.1\r\nHost: watch\r\nX-Pin: " + pin
                     + "\r\nContent-Length: 2048\r\n\r\n" + QByteArray(2048, 'x'));
        QTRY_COMPARE_WITH_TIMEOUT(rig().item("libraryList")->property("count").toInt(), 4, 5000);
        QCOMPARE(rig().library->tracks().size(), 4);
    }
};

QTEST_MAIN(TstUi)
#include "tst_ui.moc"
