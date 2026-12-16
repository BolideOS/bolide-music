/*
 * Copyright (C) 2026 - BolideOS contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

import QtQuick 2.12
import QtMultimedia 5.12
import org.asteroid.controls 1.0
import org.asteroid.utils 1.0
import org.bolide.music 1.0

Application {
    id: app

    centerColor: "#1B1033"
    outerColor: "#07030F"

    // library | player | output
    property string view: "library"
    property int index: -1
    // The user wants sound: playing, or waiting for the audio path to come up
    property bool wantPlay: false
    // Audio is released (idle timeout, failure): the next play starts it again
    property bool parked: false
    property real resumeMs: 0
    property real pendingSeek: 0
    property string notice: ""

    readonly property var tracks: musicLibrary.tracks
    readonly property var current: index >= 0 && index < tracks.length ? tracks[index] : null
    readonly property bool audioReady: audioSession.state === AudioSession.Ready
    readonly property bool connecting: wantPlay && !audioReady
    readonly property bool bluetoothOutput: audioOutput.selected !== "speaker"

    MusicStyle { id: musicStyle }
    MusicText { id: musicWords }

    function startPlayback() {
        if (!current)
            return
        pendingSeek = resumeMs
        player.source = current.url
        player.play()
    }

    // Plays `current` from resumeMs, bringing the audio path up first if needed.
    function begin() {
        if (!current)
            return
        notice = ""
        wantPlay = true
        parked = false
        idleTimer.stop()
        if (audioReady) {
            startPlayback()
        } else {
            player.stop()
            audioSession.start()
        }
    }

    function playIndex(i) {
        if (i < 0 || i >= tracks.length)
            return
        index = i
        resumeMs = 0
        begin()
    }

    // Stops the player but remembers where it was, so the next play resumes.
    function park() {
        if (player.source != "" && player.position > 0)
            resumeMs = player.position
        player.stop()
        player.source = ""
        wantPlay = false
        parked = true
    }

    function releaseAudio() {
        idleTimer.stop()
        park()
        audioSession.stop()
    }

    function toggle() {
        if (!current)
            return
        if (wantPlay) {
            if (audioReady && player.source != "") {
                player.pause()
                wantPlay = false
                idleTimer.restart()
            } else {
                // Cancel while still connecting
                wantPlay = false
                audioSession.stop()
                parked = true
            }
        } else if (audioReady && player.source != "" && !parked) {
            wantPlay = true
            idleTimer.stop()
            player.play()
        } else {
            begin()
        }
    }

    function previous() {
        if (player.position > 3000 || index <= 0) {
            if (player.source != "")
                player.seek(0)
            else
                resumeMs = 0
        } else {
            playIndex(index - 1)
        }
    }

    function next() {
        if (index + 1 < tracks.length)
            playIndex(index + 1)
    }

    function finished() {
        if (index + 1 < tracks.length) {
            playIndex(index + 1)
            return
        }
        player.stop()
        player.source = ""
        resumeMs = 0
        wantPlay = false
        idleTimer.restart()
    }

    function chooseOutput(value) {
        if (value !== audioOutput.selected) {
            releaseAudio()
            audioOutput.selected = value
        }
        view = "library"
    }

    function openOutput() {
        audioOutput.refreshDevices()
        view = "output"
    }

    readonly property var outputOptions: {
        var list = [{ value: "speaker", text: musicWords.speaker }]
        var devices = audioOutput.devices
        var found = false
        for (var i = 0; i < devices.length; ++i) {
            list.push({ value: devices[i].address, text: devices[i].name })
            if (devices[i].address === audioOutput.selected)
                found = true
        }
        if (!found && audioOutput.selected !== "speaker")
            list.push({ value: audioOutput.selected, text: audioOutput.selectedName })
        return list
    }

    readonly property string outputNote: !audioOutput.bluetoothAvailable ? musicWords.bluetoothOff
        : (audioOutput.devices.length === 0 ? musicWords.noSpeakers : "")

    MediaPlayer {
        id: player

        objectName: "player"
        audioRole: MediaPlayer.MusicRole
        // Perceived loudness is roughly the cube root of amplitude; a square
        // keeps the low end usable on both the speaker and a headset.
        volume: Math.pow(audioOutput.volume, 2)

        onStatusChanged: {
            if (status === MediaPlayer.EndOfMedia) {
                app.finished()
            } else if ((status === MediaPlayer.Loaded || status === MediaPlayer.Buffered)
                       && app.pendingSeek > 0) {
                seek(app.pendingSeek)
                app.pendingSeek = 0
            }
        }

        onError: {
            app.park()
            app.notice = musicWords.errorText("play")
            idleTimer.restart()
        }
    }

    Connections {
        target: audioSession

        function onStateChanged() {
            if (audioSession.state === AudioSession.Ready) {
                if (app.wantPlay)
                    app.startPlayback()
            } else if (audioSession.state === AudioSession.Failed) {
                app.park()
                app.notice = musicWords.errorText(audioSession.error)
            }
        }
    }

    // A paused or finished player releases the audio path, and with it the
    // power lease, PulseAudio and the Bluetooth link.
    Timer {
        id: idleTimer

        objectName: "idleTimer"
        interval: 60000
        onTriggered: app.releaseAudio()
    }

    Item {
        anchors.fill: parent

        LibraryView {
            anchors.fill: parent
            visible: app.view === "library"
            style: musicStyle
            words: musicWords
            tracks: app.tracks
            currentIndex: app.index
            currentTitle: app.current ? app.current.title : ""
            playing: app.wantPlay
            usage: musicLibrary.usageText
            overQuota: musicLibrary.overQuota
            outputIcon: app.bluetoothOutput ? "ios-bluetooth" : "ios-volume-up"
            onTrackChosen: {
                if (index !== app.index || !app.wantPlay)
                    app.playIndex(index)
                app.view = "player"
            }
            onPlayToggled: app.toggle()
            onNowPlayingClicked: app.view = "player"
            onOutputClicked: app.openOutput()
        }

        PlayerView {
            anchors.fill: parent
            visible: app.view === "player"
            style: musicStyle
            title: app.current ? app.current.title : ""
            position: player.source != "" ? player.position : app.resumeMs
            duration: player.source != "" ? player.duration : 0
            playing: app.wantPlay
            status: app.connecting ? musicWords.starting : app.notice
            statusIsError: !app.connecting && app.notice !== ""
            volume: audioOutput.volume
            onBackClicked: app.view = "library"
            onPlayToggled: app.toggle()
            onPreviousClicked: app.previous()
            onNextClicked: app.next()
            onSeekRequested: {
                if (player.source != "" && player.seekable && player.duration > 0)
                    player.seek(Math.round(fraction * player.duration))
            }
            onVolumeStep: audioOutput.adjustVolume(delta)
        }

        Loader {
            anchors.fill: parent
            active: app.view === "output"
            visible: active
            sourceComponent: OutputView {
                style: musicStyle
                words: musicWords
                options: app.outputOptions
                current: audioOutput.selected
                note: app.outputNote
                onBackClicked: app.view = "library"
                onChosen: app.chooseOutput(value)
            }
        }
    }
}
