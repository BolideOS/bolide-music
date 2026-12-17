#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "audiooutput.h"
#include "audiosession.h"
#include "faketransport.h"
#include "powerdaudiolease.h"

namespace {

QString readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

void writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(data);
}

} // namespace

class TstAudio : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QString path(const QString &name) const { return m_dir.filePath(name); }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("BOLIDE_PACTL", FAKE_PACTL);
        qputenv("FAKE_PACTL_DIR", m_dir.path().toLocal8Bit());
    }

    void init()
    {
        QFile::remove(path("up"));
        QFile::remove(path("log"));
        writeFile(path("sinks"),
                  "0\tsink.primary_output\tmodule-droid-card\ts16le 2ch 48000Hz\tSUSPENDED\n");
    }

    void findsSinks()
    {
        const QString sinks = QStringLiteral(
            "0\tsink.primary_output\tmodule\ts16le\tSUSPENDED\n"
            "3\tbluez_sink.C8_24_78_B6_4D_20.a2dp_sink\tmodule-bluez5-device\ts16le\tRUNNING\n"
            "4\tbluez_sink.C8_24_78_B6_4D_20.headset_head_unit\tmodule-bluez5-device\ts16le\tIDLE\n");
        QCOMPARE(AudioOutput::findSink(sinks, QStringLiteral("speaker")),
                 QStringLiteral("sink.primary_output"));
        QCOMPARE(AudioOutput::findSink(sinks, QStringLiteral("c8:24:78:b6:4d:20")),
                 QStringLiteral("bluez_sink.C8_24_78_B6_4D_20.a2dp_sink"));
        QCOMPARE(AudioOutput::findSink(sinks, QStringLiteral("00:11:22:33:44:55")), QString());
        QCOMPARE(AudioOutput::findSink(QString(), QStringLiteral("speaker")), QString());
    }

    void volumeIsPerOutputAndPersistent()
    {
        const QString settings = path("volume.ini");
        {
            AudioOutput output(settings);
            QCOMPARE(output.selected(), QStringLiteral("speaker"));
            QVERIFY(qFuzzyCompare(output.volume(), qreal(0.3)));
            output.setVolume(0.52);
            QVERIFY(qFuzzyCompare(output.volume(), qreal(0.5)));
            output.adjustVolume(2.0);
            QVERIFY(qFuzzyCompare(output.volume(), qreal(1.0)));
            output.adjustVolume(-3.0);
            QCOMPARE(output.volume(), qreal(0.0));
            output.setVolume(0.4);

            QSignalSpy spy(&output, &AudioOutput::volumeChanged);
            output.setSelected(QStringLiteral("C8:24:78:B6:4D:20"));
            QCOMPARE(spy.count(), 1);
            QVERIFY(qFuzzyCompare(output.volume(), qreal(0.6)));
        }
        AudioOutput again(settings);
        QCOMPARE(again.selected(), QStringLiteral("C8:24:78:B6:4D:20"));
        QVERIFY(qFuzzyCompare(again.volume(), qreal(0.6)));
        again.setSelected(QStringLiteral("speaker"));
        QVERIFY(qFuzzyCompare(again.volume(), qreal(0.4)));
    }

    void speakerPrepareSelectsSinkAndUnmutes()
    {
        AudioOutput output(path("speaker.ini"));
        writeFile(path("up"), "x");
        QSignalSpy prepared(&output, &AudioOutput::prepared);
        output.prepare();
        QVERIFY(output.busy());
        QTRY_COMPARE_WITH_TIMEOUT(prepared.count(), 1, 5000);
        QVERIFY(!output.busy());
        const QString log = readFile(path("log"));
        QVERIFY(log.contains(QStringLiteral("set-default-sink sink.primary_output")));
        QVERIFY(log.contains(QStringLiteral("set-sink-mute sink.primary_output 0")));
    }

    void speakerPrepareFailsWithoutSink()
    {
        AudioOutput output(path("nosink.ini"));
        writeFile(path("sinks"), "");
        QSignalSpy failed(&output, &AudioOutput::prepareFailed);
        output.prepare();
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 8000);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("no-audio"));
        QVERIFY(!output.busy());
    }

    void sessionReachesReadyAndReleasesTheLease()
    {
        auto *transport = new FakeTransport;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("session.ini"));
        AudioSession session(&lease, &output);
        QCOMPARE(session.state(), AudioSession::Idle);

        // PulseAudio only answers after the lease, as with powerd.
        QTimer::singleShot(100, this, [this] { writeFile(path("up"), "x"); });
        session.start();
        QCOMPARE(session.state(), AudioSession::Starting);
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);
        QVERIFY(lease.held());
        QVERIFY(transport->methods.contains(QStringLiteral("AcquireAudioLease")));

        session.stop();
        QCOMPARE(session.state(), AudioSession::Idle);
        QVERIFY(!lease.held());
        QTRY_VERIFY(transport->methods.contains(QStringLiteral("ReleaseAudioLease")));
    }

    void anIdleRevokedLeaseIsNotAskedForAgain()
    {
        auto *transport = new FakeTransport;
        transport->ttlMs = 500;
        transport->renewRefusal = QStringLiteral("idle-revoked");
        PowerdAudioLease lease(transport);
        QSignalSpy held(&lease, &PowerdAudioLease::heldChanged);
        lease.acquire(QStringLiteral("music"), 500);
        QTRY_VERIFY(lease.held());
        QTRY_VERIFY_WITH_TIMEOUT(!lease.held(), 3000);
        QVERIFY(lease.idleRevoked());
        QTest::qWait(600);
        QCOMPARE(transport->methods.count(QStringLiteral("AcquireAudioLease")), 1);
        QVERIFY(!lease.held());
        QCOMPARE(held.count(), 2);

        // A new request starts clean.
        transport->renewRefusal.clear();
        lease.acquire(QStringLiteral("music"), 500);
        QTRY_VERIFY(lease.held());
        QVERIFY(!lease.idleRevoked());
    }

    void aReadySessionReclaimedByPowerdGoesIdleWithoutAnError()
    {
        auto *transport = new FakeTransport;
        transport->ttlMs = 500;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("reclaimed.ini"));
        writeFile(path("up"), "x");
        AudioSession session(&lease, &output);
        QSignalSpy reclaimed(&session, &AudioSession::reclaimed);
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);

        transport->renewRefusal = QStringLiteral("idle-revoked");
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Idle, 3000);
        QCOMPARE(reclaimed.count(), 1);
        QVERIFY(session.error().isEmpty());
        QVERIFY(!lease.held());
        QTest::qWait(600);
        QCOMPARE(transport->methods.count(QStringLiteral("AcquireAudioLease")), 1);

        // The next start brings the stack back.
        transport->renewRefusal.clear();
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);
        QVERIFY(lease.held());
        session.stop();
    }

    void aSessionThatLostItsLeaseDoesNotLeakAReacquiredOne()
    {
        auto *transport = new FakeTransport;
        transport->ttlMs = 500;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("lost.ini"));
        writeFile(path("up"), "x");
        AudioSession session(&lease, &output);
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);

        // powerd restarted and no longer knows the lease.
        transport->renewRefusal = QStringLiteral("unknown-lease");
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Failed, 3000);
        QCOMPARE(session.error(), QStringLiteral("lease-lost"));
        QTest::qWait(1200);
        QVERIFY(!lease.held());
        QVERIFY(!lease.renewTimerActive());
        QCOMPARE(transport->methods.count(QStringLiteral("AcquireAudioLease")), 1);
    }

    void aGrantNobodyWaitsForIsGivenBack()
    {
        auto *transport = new FakeTransport;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("stray.ini"));
        AudioSession session(&lease, &output);
        // A lease granted while the session is idle, as a late reacquire is.
        lease.acquire(QStringLiteral("music"), 90000);
        QTRY_VERIFY(transport->methods.contains(QStringLiteral("ReleaseAudioLease")));
        QVERIFY(!lease.held());
    }

    void sessionFailsWhenPowerdRefuses()
    {
        auto *transport = new FakeTransport;
        transport->grant = false;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("refused.ini"));
        AudioSession session(&lease, &output);
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Failed, 5000);
        QCOMPARE(session.error(), QStringLiteral("no-lease"));
        QVERIFY(!lease.held());
    }

    void failedSessionReleasesAndCanRestart()
    {
        auto *transport = new FakeTransport;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("restart.ini"));
        writeFile(path("sinks"), "");
        writeFile(path("up"), "x");
        AudioSession session(&lease, &output);
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Failed, 10000);
        QCOMPARE(session.error(), QStringLiteral("no-audio"));
        QVERIFY(!lease.held());

        writeFile(path("sinks"),
                  "0\tsink.primary_output\tmodule-droid-card\ts16le 2ch 48000Hz\tSUSPENDED\n");
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);
        session.stop();
    }
    void repreparingKeepsTheLeaseSoPulseAudioStaysUp()
    {
        auto *transport = new FakeTransport;
        PowerdAudioLease lease(transport);
        AudioOutput output(path("reprepare.ini"));
        AudioSession session(&lease, &output);

        session.reprepare();
        QCOMPARE(session.state(), AudioSession::Idle);

        writeFile(path("up"), "x");
        session.start();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);

        session.reprepare();
        QCOMPARE(session.state(), AudioSession::Starting);
        QVERIFY(lease.held());
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), AudioSession::Ready, 8000);
        QVERIFY(lease.held());
        QCOMPARE(transport->methods.count(QStringLiteral("AcquireAudioLease")), 1);
        QVERIFY(!transport->methods.contains(QStringLiteral("ReleaseAudioLease")));
        session.stop();
    }
};

QTEST_MAIN(TstAudio)
#include "tst_audio.moc"
