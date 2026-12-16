#include <QDir>
#include <QFile>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#include "audiooutput.h"
#include "audiosession.h"
#include "directtransport.h"
#include "fakebackend.h"
#include "faketransport.h"
#include "musicclient.h"
#include "musiclibrary.h"
#include "musicplayer.h"
#include "musicservice.h"
#include "powerdaudiolease.h"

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
    std::unique_ptr<MusicService> service;

    Service(PowerdAudioLease *lease, AudioOutput *output)
        : session(new AudioSession(lease, output)),
          backend(new FakeBackend),
          player(new MusicPlayer(session.get(), output, backend.get())),
          service(new MusicService(player.get()))
    {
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
        QQuickItem *list = item(listName);
        QVERIFY2(list, qPrintable(listName));
        QQuickItem *content = list->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        QQuickItem *delegate = content->childItems().value(row);
        QVERIFY(delegate);
        click(delegate);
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
        m_rig->output.reset(new AudioOutput(m_rig->path("settings.ini")));
        m_rig->powerd = new FakeTransport;
        m_rig->lease.reset(new PowerdAudioLease(m_rig->powerd));
        m_rig->music.reset(new Service(m_rig->lease.get(), m_rig->output.get()));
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

    void switchingTheOutputReleasesAudioAndKeepsTheVolumePerOutput()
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
        QCOMPARE(rig().session()->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        QVERIFY(qAbs(rig().backend()->gain - 0.36) < 1e-6);
        QTRY_COMPARE(rig().client->selected(), QStringLiteral("C8:24:78:B6:4D:20"));

        // The speaker is the first row, and picking it goes back to it.
        rig().clickNamed("libraryOutput");
        QCOMPARE(rig().item("outputList")->property("count").toInt(), 2);
        rig().clickRow("outputList", 0);
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QTRY_COMPARE(rig().output->selected(), QStringLiteral("speaker"));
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
        checkPills({"libraryOutput"});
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
        checkPills({"libraryOutput", "libraryPlay"});

        rig().clickNamed("libraryOutput");
        QCOMPARE(rig().viewName(), QStringLiteral("output"));
        checkPills({"outputBack"});
        const QPointF outputBack = rig().item("outputBack")->mapToScene(QPointF(0, 0));
        QVERIFY(outputBack.x() >= edge);
        QVERIFY(outputBack.y() >= edge);
    }
};

QTEST_MAIN(TstUi)
#include "tst_ui.moc"
