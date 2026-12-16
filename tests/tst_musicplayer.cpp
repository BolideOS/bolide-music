#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#include "audiooutput.h"
#include "audiosession.h"
#include "fakebackend.h"
#include "faketransport.h"
#include "musicplayer.h"
#include "musicservice.h"
#include "powerdaudiolease.h"

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(data);
}

// The whole headless side except the sound: the real player, audio session,
// output and service against a fake pactl, a fake powerd and a fake decoder.
struct Rig
{
    QTemporaryDir dir;
    std::unique_ptr<AudioOutput> output;
    FakeTransport *transport = nullptr;
    std::unique_ptr<PowerdAudioLease> lease;
    std::unique_ptr<AudioSession> session;
    std::unique_ptr<FakeBackend> backend;
    std::unique_ptr<MusicPlayer> player;
    std::unique_ptr<MusicService> service;
    QStringList paths;

    Rig()
    {
        for (const QString &name : {"Song A", "Song B", "Song C"})
            paths.append(dir.filePath(QStringLiteral("music/%1.mp3").arg(name)));
        writeFile(dir.filePath("pactl/sinks"),
                  "0\tsink.primary_output\tmodule-droid-card\ts16le 2ch 48000Hz\tSUSPENDED\n");
        writeFile(dir.filePath("pactl/up"), "x");
        qputenv("FAKE_PACTL_DIR", dir.filePath("pactl").toLocal8Bit());

        output.reset(new AudioOutput(dir.filePath("settings.ini")));
        transport = new FakeTransport;
        lease.reset(new PowerdAudioLease(transport));
        session.reset(new AudioSession(lease.get(), output.get()));
        backend.reset(new FakeBackend);
        player.reset(new MusicPlayer(session.get(), output.get(), backend.get()));
        service.reset(new MusicService(player.get()));
    }

    QVariantMap state() const { return player->snapshot(); }
    bool wantPlay() const { return state().value("wantPlay").toBool(); }
    QString notice() const { return state().value("notice").toString(); }
    QString path() const { return state().value("path").toString(); }
    QString source() const { return backend->source.toLocalFile(); }
};

} // namespace

class TstMusicPlayer : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<Rig> m_rig;

    Rig &rig() { return *m_rig; }

    void startFirstSong()
    {
        rig().player->playQueue(rig().paths, 0);
        QTRY_VERIFY_WITH_TIMEOUT(rig().backend->calls.contains("play"), 8000);
    }

private slots:
    void initTestCase() { qputenv("BOLIDE_PACTL", FAKE_PACTL); }

    void init() { m_rig.reset(new Rig); }
    void cleanup() { m_rig.reset(); }

    void playingAQueueBringsUpAudioThenPlays()
    {
        QVERIFY(rig().player->idle());
        rig().player->playQueue(rig().paths, 0);

        QVERIFY(rig().wantPlay());
        QVERIFY(rig().state().value("connecting").toBool());
        QVERIFY(!rig().backend->calls.contains("play"));
        QVERIFY(!rig().player->idle());

        QTRY_VERIFY_WITH_TIMEOUT(rig().backend->calls.contains("play"), 8000);
        QCOMPARE(rig().session->state(), AudioSession::Ready);
        QVERIFY(rig().lease->held());
        QCOMPARE(rig().source(), rig().paths.at(0));
        QCOMPARE(rig().path(), rig().paths.at(0));
        QCOMPARE(rig().state().value("title").toString(), QStringLiteral("Song A"));
        QVERIFY(!rig().state().value("connecting").toBool());
        // Speaker volume 0.3, squared.
        QVERIFY(qAbs(rig().backend->gain - 0.09) < 1e-6);
    }

    void aQueueIndexOutOfRangeIsIgnored()
    {
        rig().player->playQueue(rig().paths, 3);
        rig().player->playQueue(QStringList(), 0);
        QVERIFY(!rig().wantPlay());
        QVERIFY(rig().player->idle());
        QVERIFY(rig().path().isEmpty());
    }

    void pausingKeepsTheAudioUntilTheIdleReleaseAndPlayingCancelsIt()
    {
        rig().player->setIdleReleaseMs(300);
        startFirstSong();

        rig().player->toggle();
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("pause"));
        QVERIFY(!rig().wantPlay());
        QVERIFY(!rig().player->idle());
        QVERIFY(rig().lease->held());

        // Playing again before the delay keeps the audio path up.
        rig().player->toggle();
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("play"));
        QVERIFY(rig().wantPlay());
        QTest::qWait(450);
        QCOMPARE(rig().session->state(), AudioSession::Ready);

        // Paused for the whole delay, the audio path is handed back.
        rig().player->toggle();
        QTRY_COMPARE_WITH_TIMEOUT(rig().session->state(), AudioSession::Idle, 2000);
        QVERIFY(!rig().lease->held());
        QVERIFY(!rig().backend->hasSource());
        QVERIFY(rig().player->idle());
        QTRY_VERIFY(rig().transport->methods.contains(QStringLiteral("ReleaseAudioLease")));
    }

    void aReleasedSongResumesWhereItWasLeftOff()
    {
        startFirstSong();
        rig().backend->pos = 42000;
        rig().player->toggle();
        rig().player->releaseAudio();

        QCOMPARE(rig().session->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        QVERIFY(!rig().backend->hasSource());
        QCOMPARE(rig().state().value("position").toLongLong(), 42000LL);
        QVERIFY(rig().player->idle());

        // The next play starts the audio path again and picks up at 0:42.
        rig().player->toggle();
        QVERIFY(rig().wantPlay());
        QTRY_COMPARE_WITH_TIMEOUT(rig().session->state(), AudioSession::Ready, 8000);
        QCOMPARE(rig().source(), rig().paths.at(0));
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("play"));
        rig().backend->finishLoading();
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("seek:42000"));
        // The seek happens once, not on every later load.
        rig().backend->finishLoading();
        QCOMPARE(rig().backend->calls.count(QStringLiteral("seek:42000")), 1);
    }

    void togglingWhileConnectingCancelsTheStart()
    {
        rig().player->playQueue(rig().paths, 0);
        QVERIFY(rig().wantPlay());
        rig().player->toggle();
        QVERIFY(!rig().wantPlay());
        QCOMPARE(rig().session->state(), AudioSession::Idle);
        QVERIFY(!rig().backend->calls.contains("play"));
    }

    void nextPreviousAndEndOfMediaMoveThroughTheQueue()
    {
        startFirstSong();
        rig().player->next();
        QTRY_COMPARE(rig().path(), rig().paths.at(1));
        QCOMPARE(rig().source(), rig().paths.at(1));

        // A song that has just started goes back to the previous one.
        rig().player->previous();
        QCOMPARE(rig().path(), rig().paths.at(0));

        // Past the first seconds, previous restarts the song instead.
        rig().backend->pos = 5000;
        rig().player->previous();
        QCOMPARE(rig().path(), rig().paths.at(0));
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("seek:0"));

        // The end of a song continues with the next one.
        rig().backend->reachEnd();
        QCOMPARE(rig().path(), rig().paths.at(1));
        QVERIFY(rig().wantPlay());

        // The end of the last song stops and starts the idle release.
        rig().player->playQueue(rig().paths, 2);
        rig().backend->reachEnd();
        QVERIFY(!rig().wantPlay());
        QCOMPARE(rig().path(), rig().paths.at(2));
        QVERIFY(!rig().backend->hasSource());
        QVERIFY(!rig().player->idle());

        // next() past the end does nothing.
        rig().player->next();
        QCOMPARE(rig().path(), rig().paths.at(2));
    }

    void aRefusedLeaseIsReportedAndRetryable()
    {
        rig().transport->grant = false;
        rig().player->playQueue(rig().paths, 0);
        QTRY_COMPARE_WITH_TIMEOUT(rig().session->state(), AudioSession::Failed, 5000);
        QCOMPARE(rig().notice(), QStringLiteral("no-lease"));
        QVERIFY(!rig().wantPlay());
        QVERIFY(!rig().backend->calls.contains("play"));
        QVERIFY(rig().player->idle());

        rig().transport->grant = true;
        rig().player->toggle();
        QTRY_VERIFY_WITH_TIMEOUT(rig().backend->calls.contains("play"), 8000);
        QVERIFY(rig().notice().isEmpty());
    }

    void aPlaybackErrorParksTheSongWithACode()
    {
        startFirstSong();
        rig().backend->pos = 1500;
        rig().backend->breakDown();
        QCOMPARE(rig().notice(), QStringLiteral("play"));
        QVERIFY(!rig().wantPlay());
        QVERIFY(!rig().backend->hasSource());
        QCOMPARE(rig().state().value("position").toLongLong(), 1500LL);
    }

    void aLostSpeakerStopsThePlayer()
    {
        startFirstSong();
        emit rig().output->outputLost();
        QCOMPARE(rig().session->state(), AudioSession::Failed);
        QCOMPARE(rig().notice(), QStringLiteral("output-lost"));
        QVERIFY(!rig().wantPlay());
        QVERIFY(rig().player->idle());
    }

    void seekingMovesWithinTheSong()
    {
        rig().player->seekFraction(0.5);
        QVERIFY(rig().backend->calls.isEmpty());

        startFirstSong();
        rig().player->seekFraction(0.25);
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("seek:50000"));
        rig().player->seekFraction(7);
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("seek:200000"));
        rig().backend->canSeek = false;
        rig().player->seekFraction(0.1);
        QCOMPARE(rig().backend->calls.last(), QStringLiteral("seek:200000"));
    }

    void volumeStepsTheOutputVolumeAndTheDecoderGain()
    {
        startFirstSong();
        QVERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.3)));
        rig().player->adjustVolume(0.1);
        QVERIFY(qFuzzyCompare(rig().output->volume(), qreal(0.4)));
        QVERIFY(qAbs(rig().backend->gain - 0.16) < 1e-6);
        QVERIFY(qAbs(rig().state().value("volume").toReal() - 0.4) < 1e-6);
    }

    void switchingTheOutputReleasesAudioAndKeepsTheVolumePerOutput()
    {
        startFirstSong();
        QSignalSpy changed(rig().player.get(), &MusicPlayer::changed);

        rig().player->chooseOutput(QStringLiteral("C8:24:78:B6:4D:20"));
        QCOMPARE(rig().output->selected(), QStringLiteral("C8:24:78:B6:4D:20"));
        QCOMPARE(rig().session->state(), AudioSession::Idle);
        QVERIFY(!rig().lease->held());
        QVERIFY(!rig().wantPlay());
        QVERIFY(!changed.isEmpty());
        QVERIFY(qAbs(rig().backend->gain - 0.36) < 1e-6);
        QCOMPARE(rig().state().value("selected").toString(),
                 QStringLiteral("C8:24:78:B6:4D:20"));

        // Choosing what is already selected changes nothing.
        changed.clear();
        rig().player->chooseOutput(QStringLiteral("C8:24:78:B6:4D:20"));
        QVERIFY(changed.isEmpty());
    }

    void theServiceReportsTheStateAsJson()
    {
        const QJsonObject empty =
            QJsonDocument::fromJson(rig().service->Snapshot().toUtf8()).object();
        QVERIFY(!empty.value("wantPlay").toBool());
        QCOMPARE(empty.value("selected").toString(), QStringLiteral("speaker"));
        QVERIFY(empty.value("devices").isArray());

        QSignalSpy pushed(rig().service.get(), &MusicService::Changed);
        const QJsonObject started = QJsonDocument::fromJson(
            rig().service->PlayQueue(rig().paths, 1).toUtf8()).object();
        QVERIFY(started.value("wantPlay").toBool());
        QVERIFY(started.value("connecting").toBool());
        QCOMPARE(started.value("title").toString(), QStringLiteral("Song B"));
        QVERIFY(!pushed.isEmpty());

        QTRY_VERIFY_WITH_TIMEOUT(rig().backend->calls.contains("play"), 8000);
        const QJsonObject last = QJsonDocument::fromJson(
            pushed.last().first().toString().toUtf8()).object();
        QVERIFY(!last.value("connecting").toBool());
        QCOMPARE(last.value("path").toString(), rig().paths.at(1));

        // Every control answers with the state after it ran.
        QVERIFY(!QJsonDocument::fromJson(rig().service->Toggle().toUtf8())
                     .object().value("wantPlay").toBool());
        QCOMPARE(QJsonDocument::fromJson(rig().service->Next().toUtf8())
                     .object().value("title").toString(), QStringLiteral("Song C"));
    }

    void theServiceAsksToQuitOnlyWhileTheAudioPathIsDown()
    {
        rig().service->setQuitIdleMs(150);
        QSignalSpy quit(rig().service.get(), &MusicService::quitRequested);

        // Playing, then paused with the audio path still up: no quit.
        rig().player->setIdleReleaseMs(60000);
        rig().service->PlayQueue(rig().paths, 0);
        QTRY_VERIFY_WITH_TIMEOUT(rig().backend->calls.contains("play"), 8000);
        rig().service->Toggle();
        QTest::qWait(400);
        QVERIFY(quit.isEmpty());

        // Once the audio path is released the quit timer runs out.
        rig().service->ReleaseAudio();
        QVERIFY(quit.wait(2000));
    }

    void anIdleServiceThatIsUsedStaysUp()
    {
        rig().service->setQuitIdleMs(300);
        QSignalSpy quit(rig().service.get(), &MusicService::quitRequested);
        for (int i = 0; i < 4; ++i) {
            QTest::qWait(150);
            rig().service->Snapshot();
        }
        QVERIFY(quit.isEmpty());
        QVERIFY(quit.wait(2000));
    }
};

QTEST_MAIN(TstMusicPlayer)
#include "tst_musicplayer.moc"
