#include <QDir>
#include <QFile>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QtTest>
#include <qqml.h>

#include <memory>

#include "audiooutput.h"
#include "audiosession.h"
#include "faketransport.h"
#include "musiclibrary.h"
#include "powerdaudiolease.h"

namespace {

QStringList g_warnings;
QtMessageHandler g_previousHandler = nullptr;

void collectWarnings(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    // Qt 5.15 deprecates `Connections { onFoo: }`, the only form Qt 5.12 reads.
    if ((type == QtWarningMsg || type == QtCriticalMsg)
        && !message.contains(QStringLiteral("Implicitly defined onFoo properties"))) {
        g_warnings.append(message);
    }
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

// Everything the app runs on except the sound itself: the real C++ backends
// against a fake pactl and a fake powerd, and the real QML on a stubbed
// MediaPlayer.
struct Rig
{
    QTemporaryDir dir;
    std::unique_ptr<MusicLibrary> library;
    std::unique_ptr<AudioOutput> output;
    FakeTransport *transport = nullptr;
    std::unique_ptr<PowerdAudioLease> lease;
    std::unique_ptr<AudioSession> session;
    std::unique_ptr<QQuickView> view;

    QString path(const QString &name) const { return dir.filePath(name); }
    QQuickItem *root() const { return view->rootObject(); }
    QObject *player() const { return root()->findChild<QObject *>("player"); }
    QObject *idleTimer() const { return root()->findChild<QObject *>("idleTimer"); }
    QQuickItem *item(const QString &name) const { return findItem(root(), name); }

    QString viewName() const { return root()->property("view").toString(); }
    QStringList playerCalls() const { return player()->property("calls").toStringList(); }

    QString trackUrl(int index) const
    {
        return library->tracks().at(index).toMap().value("url").toString();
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
        m_rig->transport = new FakeTransport;
        m_rig->lease.reset(new PowerdAudioLease(m_rig->transport));
        m_rig->session.reset(new AudioSession(m_rig->lease.get(), m_rig->output.get()));
        m_rig->library->refresh();

        m_rig->view.reset(new QQuickView);
        QQmlEngine *engine = m_rig->view->engine();
        engine->addImportPath(QStringLiteral(STUB_QML_DIR));
        engine->addImportPath(QStringLiteral(UI_QML_DIR));
        engine->addImportPath(QStringLiteral(UI_MOCK_QML_DIR));
        QQmlContext *context = m_rig->view->rootContext();
        context->setContextProperty(QStringLiteral("musicLibrary"), m_rig->library.get());
        context->setContextProperty(QStringLiteral("audioOutput"), m_rig->output.get());
        context->setContextProperty(QStringLiteral("audioSession"), m_rig->session.get());
        m_rig->view->setResizeMode(QQuickView::SizeRootObjectToView);
        m_rig->view->resize(320, 360);
        m_rig->view->setSource(QUrl::fromLocalFile(QStringLiteral(MAIN_QML)));
        QVERIFY2(m_rig->view->status() == QQuickView::Ready, "main.qml did not load");
        m_rig->view->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_rig->view.get()));
        QVERIFY(m_rig->player());
        QVERIFY(m_rig->idleTimer());
    }

    // Taps the first song and waits until the stub player has been told to play.
    void startFirstSong()
    {
        rig().clickRow("libraryList", 0);
        QTRY_VERIFY_WITH_TIMEOUT(rig().playerCalls().contains("play"), 8000);
    }

private slots:
    void initTestCase()
    {
        qputenv("BOLIDE_PACTL", FAKE_PACTL);
        qmlRegisterUncreatableType<AudioSession>(
            "org.bolide.music", 1, 0, "AudioSession", QStringLiteral("backend"));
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
        QVERIFY(rig().root()->property("wantPlay").toBool());
        QCOMPARE(rig().item("playerStatus")->property("text").toString(),
                 QStringLiteral("Starting audio..."));

        QTRY_VERIFY_WITH_TIMEOUT(rig().playerCalls().contains("play"), 8000);
        QCOMPARE(rig().session->state(), AudioSession::Ready);
        QVERIFY(rig().lease->held());
        QCOMPARE(rig().player()->property("source").toString(), rig().trackUrl(0));
        QCOMPARE(rig().player()->property("audioRole").toInt(), 1); // MusicRole
        // Speaker volume 0.3, squared.
        QVERIFY(qAbs(rig().player()->property("volume").toReal() - 0.09) < 1e-6);
        QCOMPARE(rig().item("playerTitle")->property("text").toString(), QStringLiteral("Song A"));

        // Back in the library the song stays reachable from the now-playing bar.
        rig().clickNamed("playerBack");
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QCOMPARE(rig().item("libraryNowPlaying")->isVisible(), true);
    }

    void pausingArmsTheIdleReleaseAndPlayingDisarmsIt()
    {
        startFirstSong();
        QVERIFY(!rig().idleTimer()->property("running").toBool());

        rig().clickNamed("playerPlay");
        QVERIFY(rig().playerCalls().contains("pause"));
        QVERIFY(rig().idleTimer()->property("running").toBool());
        QVERIFY(!rig().root()->property("wantPlay").toBool());
        QVERIFY(rig().lease->held());

        rig().clickNamed("playerPlay");
        QCOMPARE(rig().playerCalls().last(), QStringLiteral("play"));
        QVERIFY(!rig().idleTimer()->property("running").toBool());
        QVERIFY(rig().root()->property("wantPlay").toBool());
    }

    void idleReleaseHandsBackTheLeaseAndTheNextPlayResumes()
    {
        startFirstSong();
        rig().player()->setProperty("position", 42000);
        rig().clickNamed("playerPlay");

        QVERIFY(QMetaObject::invokeMethod(rig().root(), "releaseAudio"));
        QCOMPARE(rig().session->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        QVERIFY(rig().player()->property("source").toString().isEmpty());
        QVERIFY(!rig().idleTimer()->property("running").toBool());
        QCOMPARE(rig().root()->property("resumeMs").toInt(), 42000);
        QTRY_VERIFY(rig().transport->methods.contains(QStringLiteral("ReleaseAudioLease")));

        // The next play starts the audio path again and picks up at 0:42.
        rig().clickNamed("playerPlay");
        QTRY_COMPARE_WITH_TIMEOUT(rig().session->state(), AudioSession::Ready, 8000);
        QTRY_COMPARE_WITH_TIMEOUT(rig().player()->property("source").toString(),
                                  rig().trackUrl(0), 2000);
        rig().player()->setProperty("status", 2); // Loaded
        QTRY_VERIFY(rig().playerCalls().contains(QStringLiteral("seek:42000")));
    }

    void nextPreviousAndEndOfMediaMoveThroughTheList()
    {
        startFirstSong();
        rig().clickNamed("playerNext");
        QTRY_COMPARE_WITH_TIMEOUT(rig().player()->property("source").toString(),
                                  rig().trackUrl(1), 2000);
        QCOMPARE(rig().root()->property("index").toInt(), 1);

        // A song that has just started goes back to the previous one.
        rig().clickNamed("playerPrevious");
        QTRY_COMPARE_WITH_TIMEOUT(rig().root()->property("index").toInt(), 0, 2000);

        // The end of a song continues with the next one, the end of the last
        // one releases the audio path after the idle delay.
        rig().player()->setProperty("status", 6); // EndOfMedia
        QTRY_COMPARE(rig().root()->property("index").toInt(), 1);
        QMetaObject::invokeMethod(rig().root(), "playIndex", Q_ARG(QVariant, 2));
        QTRY_VERIFY_WITH_TIMEOUT(rig().playerCalls().last() == QLatin1String("play"), 2000);
        rig().player()->setProperty("status", 0);
        rig().player()->setProperty("status", 6);
        QTRY_VERIFY(!rig().root()->property("wantPlay").toBool());
        QVERIFY(rig().idleTimer()->property("running").toBool());
        QCOMPARE(rig().root()->property("index").toInt(), 2);
    }

    void aRefusedLeaseIsReportedAndRetryable()
    {
        rig().transport->grant = false;
        rig().clickRow("libraryList", 0);
        QTRY_COMPARE_WITH_TIMEOUT(rig().session->state(), AudioSession::Failed, 5000);
        QTRY_COMPARE(rig().item("playerStatus")->property("text").toString(),
                     QStringLiteral("The audio system did not start."));
        QVERIFY(!rig().root()->property("wantPlay").toBool());
        QVERIFY(!rig().playerCalls().contains("play"));

        rig().transport->grant = true;
        rig().clickNamed("playerPlay");
        QTRY_VERIFY_WITH_TIMEOUT(rig().playerCalls().contains("play"), 8000);
        QCOMPARE(rig().item("playerStatus")->property("text").toString().contains(" / "), true);
    }

    void aPlaybackErrorParksTheSongWithAMessage()
    {
        startFirstSong();
        QVERIFY(QMetaObject::invokeMethod(rig().player(), "error", Q_ARG(int, 1),
                                          Q_ARG(QString, QStringLiteral("boom"))));
        QCOMPARE(rig().item("playerStatus")->property("text").toString(),
                 QStringLiteral("Could not play this song."));
        QVERIFY(!rig().root()->property("wantPlay").toBool());
        QVERIFY(rig().idleTimer()->property("running").toBool());
    }

    void volumeButtonsStepTheOutputVolume()
    {
        startFirstSong();
        QVERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.3)));
        rig().clickNamed("playerVolumeUp");
        QVERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.4)));
        rig().clickNamed("playerVolumeDown");
        rig().clickNamed("playerVolumeDown");
        QVERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.2)));
        QCOMPARE(rig().item("playerVolume")->property("text").toString(), QStringLiteral("20%"));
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
        QCOMPARE(rig().output->selected(), QStringLiteral("C8:24:78:B6:4D:20"));
        QCOMPARE(rig().session->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QVERIFY(qAbs(rig().player()->property("volume").toReal() - 0.36) < 1e-6);

        // Choosing the row that is already selected just goes back.
        rig().clickNamed("libraryOutput");
        rig().clickRow("outputList", 0);
        QCOMPARE(rig().viewName(), QStringLiteral("library"));
        QCOMPARE(rig().output->selected(), QStringLiteral("speaker"));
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
        checkPills({"libraryOutput", "libraryPlay"});
        QVERIFY(rig().item("libraryNowPlaying")->isVisible());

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
