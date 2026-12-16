#include <QFile>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QtTest>

#include "musiclibrary.h"
#include "resumestore.h"

class TstMusicLibrary : public QObject
{
    Q_OBJECT

private:
    static void touch(const QString &path, qint64 size)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(int(size), 'x'));
    }

private slots:
    void missingDirectoryIsEmpty()
    {
        MusicLibrary library(QStringLiteral("/nonexistent/bolide-music"), 1000);
        QSignalSpy spy(&library, &MusicLibrary::changed);
        library.refresh();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(library.count(), 0);
        QCOMPARE(library.usedBytes(), qint64(0));
        QVERIFY(!library.overQuota());
    }

    void scansSupportedFilesOneFolderDeep()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        touch(dir.filePath("b_song.mp3"), 10);
        touch(dir.filePath("a song.FLAC"), 20);
        touch(dir.filePath("notes.txt"), 99);
        touch(dir.filePath("cover.jpg"), 99);
        touch(dir.filePath("Album_One/02 two.ogg"), 5);
        touch(dir.filePath("Album_One/01 one.wav"), 5);
        touch(dir.filePath("Album_One/Deep/03 hidden.mp3"), 5);

        MusicLibrary library(dir.path(), 1000);
        library.refresh();
        const QVariantList tracks = library.tracks();
        QCOMPARE(tracks.size(), 4);
        // Loose files first, then albums; natural order inside each.
        QCOMPARE(tracks.at(0).toMap().value("title").toString(), QStringLiteral("a song"));
        QCOMPARE(tracks.at(1).toMap().value("title").toString(), QStringLiteral("b song"));
        QCOMPARE(tracks.at(2).toMap().value("title").toString(), QStringLiteral("01 one"));
        QCOMPARE(tracks.at(2).toMap().value("folder").toString(), QStringLiteral("Album One"));
        QCOMPARE(tracks.at(3).toMap().value("title").toString(), QStringLiteral("02 two"));
        QVERIFY(tracks.at(0).toMap().value("url").toString().startsWith(QStringLiteral("file://")));
        QCOMPARE(library.usedBytes(), qint64(40));
    }

    void reportsQuota()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        touch(dir.filePath("one.mp3"), 600);
        touch(dir.filePath("two.mp3"), 600);

        MusicLibrary library(dir.path(), 1000);
        library.refresh();
        QCOMPARE(library.usedBytes(), qint64(1200));
        QVERIFY(library.overQuota());

        MusicLibrary roomy(dir.path(), 5000);
        roomy.refresh();
        QVERIFY(!roomy.overQuota());
    }

    void theFreeSpaceReserveShrinksTheLimit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        touch(dir.filePath("one.mp3"), 600);

        MusicLibrary library(dir.path(), 5000, 1000);
        qint64 free = 1300;
        library.setFreeBytesProvider([&free] { return free; });
        library.refresh();
        QCOMPARE(library.quotaBytes(), qint64(900));
        QVERIFY(!library.overQuota());

        free = 5000;
        library.refresh();
        QCOMPARE(library.quotaBytes(), qint64(4600));

        // Songs already there are never counted as over a shrunken limit
        // just because the system took some of the space.
        free = 200;
        library.refresh();
        QCOMPARE(library.quotaBytes(), qint64(600));
        QVERIFY(!library.overQuota());

        free = -1;
        library.refresh();
        QCOMPARE(library.quotaBytes(), qint64(5000));
    }

    void keepsOnlyRealPlacesInTheStore()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        touch(dir.filePath("music/book.mp3"), 100);
        touch(dir.filePath("music/Album/ch1.mp3"), 100);
        const QString book = dir.filePath("music/book.mp3");
        const QString file = dir.filePath("state/positions.json");

        ResumeStore store(file, dir.filePath("music"));
        // The first and last seconds count as not started / finished.
        QVERIFY(!store.save(book, 4000, 600000));
        QCOMPARE(store.count(), 0);
        QVERIFY(store.save(book, 300000, 600000));
        QVERIFY(!store.save(book, 300000, 600000));
        QCOMPARE(store.resumeMs(book), qint64(300000));
        QVERIFY(store.save(book, 598000, 600000));
        QCOMPARE(store.resumeMs(book), qint64(0));
        QCOMPARE(store.count(), 0);

        // Outside the music folder nothing is kept.
        touch(dir.filePath("other.mp3"), 100);
        QVERIFY(!store.save(dir.filePath("other.mp3"), 60000, 600000));
        QVERIFY(!store.save(dir.filePath("music/../other.mp3"), 60000, 600000));

        QVERIFY(store.save(book, 120000, 600000));
        QVERIFY(store.save(dir.filePath("music/Album/ch1.mp3"), 30000, 90000));

        // A new store reads the same file; the app's view lists absolute paths.
        const ResumeStore again(file, dir.filePath("music"));
        QCOMPARE(again.resumeMs(book), qint64(120000));
        const QVariantMap all = ResumeStore::readAll(file, dir.filePath("music"));
        QCOMPARE(all.size(), 2);
        QCOMPARE(all.value(dir.filePath("music/Album/ch1.mp3")).toMap().value("fraction").toDouble(),
                 30000.0 / 90000.0);

        // A file replaced by another one with the same name starts over.
        touch(book, 250);
        QCOMPARE(again.resumeMs(book), qint64(0));
        QCOMPARE(ResumeStore::readAll(file, dir.filePath("music")).size(), 1);
    }

    void theStoreForgetsDeletedFilesAndKeepsTheNewestPlaces()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("positions.json");
        touch(dir.filePath("music/gone.mp3"), 10);
        {
            ResumeStore store(file, dir.filePath("music"));
            QVERIFY(store.save(dir.filePath("music/gone.mp3"), 60000, 600000));
        }
        QVERIFY(QFile::remove(dir.filePath("music/gone.mp3")));
        const ResumeStore reopened(file, dir.filePath("music"));
        QCOMPARE(reopened.count(), 0);

        ResumeStore many(dir.filePath("many.json"), dir.filePath("music"));
        for (int i = 0; i < ResumeStore::kMaxEntries + 20; ++i) {
            const QString path = dir.filePath(QStringLiteral("music/b%1.mp3").arg(i));
            touch(path, 10 + i);
            QVERIFY(many.save(path, 60000, 600000));
        }
        QCOMPARE(many.count(), int(ResumeStore::kMaxEntries));

        // A damaged file is an empty store, not a crash.
        QFile bad(dir.filePath("bad.json"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{not json");
        bad.close();
        QCOMPARE(ResumeStore(dir.filePath("bad.json"), dir.filePath("music")).count(), 0);
    }

    void theLibraryShowsSavedPlacesAndReloadsThem()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        touch(dir.filePath("music/a.mp3"), 100);
        touch(dir.filePath("music/b.mp3"), 100);
        const QString file = dir.filePath("positions.json");

        MusicLibrary library(dir.filePath("music"), 100000);
        library.setResumeFile(file);
        library.refresh();
        QVERIFY(library.resume().isEmpty());

        ResumeStore store(file, dir.filePath("music"));
        QVERIFY(store.save(dir.filePath("music/b.mp3"), 30000, 120000));
        QSignalSpy spy(&library, &MusicLibrary::resumeChanged);
        library.reloadResume();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(library.resume().value(dir.filePath("music/b.mp3")).toMap()
                     .value("fraction").toDouble(), 0.25);
        // Nothing changed: no signal.
        library.reloadResume();
        QCOMPARE(spy.count(), 1);
    }

    void onlySongsOneFolderDeepAreTracks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        touch(dir.filePath("a.mp3"), 1);
        touch(dir.filePath("Album/b.FLAC"), 1);
        touch(dir.filePath("Album/Deep/c.mp3"), 1);
        touch(dir.filePath("notes.txt"), 1);
        touch(dir.filePath("../outside-bolide-test.mp3"), 1);

        QVERIFY(MusicLibrary::isTrackPath(dir.path(), dir.filePath("a.mp3")));
        QVERIFY(MusicLibrary::isTrackPath(dir.path(), dir.filePath("Album/b.FLAC")));
        QVERIFY(!MusicLibrary::isTrackPath(dir.path(), dir.filePath("Album/Deep/c.mp3")));
        QVERIFY(!MusicLibrary::isTrackPath(dir.path(), dir.filePath("notes.txt")));
        QVERIFY(!MusicLibrary::isTrackPath(dir.path(), dir.filePath("Album")));
        QVERIFY(!MusicLibrary::isTrackPath(dir.path(), dir.filePath("../outside-bolide-test.mp3")));
        QVERIFY(!MusicLibrary::isTrackPath(dir.path(), QString()));
        QFile::remove(dir.filePath("../outside-bolide-test.mp3"));
    }

    void capsTrackCount()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (int i = 0; i < MusicLibrary::kMaxTracks + 5; ++i)
            touch(dir.filePath(QStringLiteral("t%1.mp3").arg(i)), 1);
        MusicLibrary library(dir.path(), 1000000);
        library.refresh();
        QCOMPARE(library.count(), int(MusicLibrary::kMaxTracks));
    }

    void formatsUsage()
    {
        QCOMPARE(MusicLibrary::formatBytes(300LL * 1024 * 1024), QStringLiteral("300 MB"));
        QCOMPARE(MusicLibrary::formatBytes(1024LL * 1024 * 1024), QStringLiteral("1.0 GB"));
        QCOMPARE(MusicLibrary::titleFromBaseName(QStringLiteral("  a__b_c ")),
                 QStringLiteral("a b c"));
    }
};

QTEST_MAIN(TstMusicLibrary)
#include "tst_musiclibrary.moc"
