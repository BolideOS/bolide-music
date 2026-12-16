#ifndef FAKEBACKEND_H
#define FAKEBACKEND_H

#include <QStringList>

#include "playbackbackend.h"

// A decoder that only records what it was told and lets a test play the
// decoder's part: report that the file loaded, ended or failed.
class FakeBackend : public PlaybackBackend
{
    Q_OBJECT

public:
    QStringList calls;
    QUrl source;
    qint64 pos = 0;
    qint64 dur = 200000;
    bool canSeek = true;
    qreal gain = -1;

    void setSource(const QUrl &url) override
    {
        source = url;
        calls.append(url.isEmpty() ? QStringLiteral("clear")
                                   : QStringLiteral("source:") + url.toLocalFile());
        if (url.isEmpty())
            pos = 0;
    }
    bool hasSource() const override { return !source.isEmpty(); }
    void play() override { calls.append(QStringLiteral("play")); }
    void pause() override { calls.append(QStringLiteral("pause")); }
    void stop() override { calls.append(QStringLiteral("stop")); }
    qint64 position() const override { return pos; }
    qint64 duration() const override { return source.isEmpty() ? 0 : dur; }
    bool seekable() const override { return canSeek; }
    void seek(qint64 ms) override
    {
        calls.append(QStringLiteral("seek:%1").arg(ms));
        pos = ms;
    }
    void setVolume(qreal value) override { gain = value; }

    // The decoder's side.
    void finishLoading() { emit loaded(); }
    void reachEnd() { emit endOfMedia(); }
    void breakDown() { emit failed(); }
};

#endif // FAKEBACKEND_H
