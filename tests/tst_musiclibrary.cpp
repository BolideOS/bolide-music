#include <QFile>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QtTest>

#include "musiclibrary.h"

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
