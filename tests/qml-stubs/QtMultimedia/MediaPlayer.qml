import QtQuick 2.12

// Host test stand-in for QtMultimedia's MediaPlayer. It plays nothing: it
// records the calls the app makes and lets a test drive the status, position
// and error the real player would report.
QtObject {
    enum Status { NoMedia, Loading, Loaded, Stalled, Buffering, Buffered, EndOfMedia, InvalidMedia, UnknownStatus }
    enum AudioRole { UnknownRole, MusicRole, VideoRole, VoiceCommunicationRole, AlarmRole, NotificationRole }

    property url source: ""
    property real volume: 1
    property int audioRole: MediaPlayer.UnknownRole
    property int status: MediaPlayer.NoMedia
    property real position: 0
    property real duration: 0
    property bool seekable: duration > 0
    property bool playing: false
    property var calls: []

    signal error(int error, string errorString)

    function note(name) {
        var list = calls.slice()
        list.push(name)
        calls = list
    }

    function play() {
        note("play")
        playing = true
    }

    function pause() {
        note("pause")
        playing = false
    }

    function stop() {
        note("stop")
        playing = false
        position = 0
    }

    function seek(ms) {
        note("seek:" + ms)
        position = ms
    }
}
