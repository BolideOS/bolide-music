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
import org.asteroid.controls 1.0
import org.asteroid.utils 1.0

// The window is a remote control: the songs play in the music service
// (musicClient), so the music goes on when the shell closes this window after
// the display turns off.
Application {
    id: app

    centerColor: "#1B1033"
    outerColor: "#07030F"

    // library | player | output | upload
    property string view: "library"

    readonly property var tracks: musicLibrary.tracks
    readonly property int index: {
        var path = musicClient.path
        for (var i = 0; path !== "" && i < tracks.length; ++i) {
            if (tracks[i].path === path)
                return i
        }
        return -1
    }
    readonly property bool bluetoothOutput: musicClient.selected !== "speaker"

    MusicStyle { id: musicStyle }
    MusicText { id: musicWords }

    // Poll the position only while the player is on screen.
    Binding {
        target: musicClient
        property: "tracking"
        value: app.view === "player"
    }

    Component.onCompleted: musicClient.refresh()

    // The first state after launch: a song is already loaded, or an upload is
    // running (the service outlives this window): go straight to it.
    property bool firstState: true
    property string lastPath: ""
    property int lastRevision: 0

    Connections {
        target: musicClient

        function onChanged() {
            var path = musicClient.path
            var uploading = musicClient.uploadState === "starting"
                || musicClient.uploadState === "waiting"
                || musicClient.uploadState === "ready"
            if (app.firstState) {
                app.firstState = false
                if (uploading && app.view === "library")
                    app.view = "upload"
                else if (path !== "" && app.view === "library")
                    app.view = "player"
                app.lastRevision = musicClient.uploadRevision
            } else if (path === "" && app.lastPath !== "" && app.view === "player") {
                // The service restarted and forgot the song: nothing to show.
                app.view = "library"
            }
            app.lastPath = path
            if (musicClient.uploadRevision !== app.lastRevision) {
                // A song was added or deleted from the browser.
                app.lastRevision = musicClient.uploadRevision
                musicLibrary.refresh()
            }
        }
    }

    function openUpload() {
        musicClient.startUpload()
        view = "upload"
    }

    function stopUpload() {
        musicClient.stopUpload()
        view = "library"
    }

    function playIndex(i) {
        var paths = []
        for (var n = 0; n < tracks.length; ++n)
            paths.push(tracks[n].path)
        musicClient.playQueue(paths, i)
    }

    function chooseOutput(value) {
        musicClient.setOutput(value)
        view = "library"
    }

    function openOutput() {
        musicClient.refreshDevices()
        view = "output"
    }

    readonly property var outputOptions: {
        var list = [{ value: "speaker", text: musicWords.speaker }]
        var devices = musicClient.devices
        var found = false
        for (var i = 0; i < devices.length; ++i) {
            list.push({ value: devices[i].address, text: devices[i].name })
            if (devices[i].address === musicClient.selected)
                found = true
        }
        if (!found && musicClient.selected !== "speaker")
            list.push({ value: musicClient.selected, text: musicClient.selectedName })
        return list
    }

    readonly property string outputNote: !musicClient.bluetoothAvailable ? musicWords.bluetoothOff
        : (musicClient.devices.length === 0 ? musicWords.noSpeakers : "")

    Item {
        anchors.fill: parent

        LibraryView {
            anchors.fill: parent
            visible: app.view === "library"
            style: musicStyle
            words: musicWords
            tracks: app.tracks
            currentIndex: app.index
            currentTitle: musicClient.title
            playing: musicClient.wantPlay
            usage: musicLibrary.usageText
            overQuota: musicLibrary.overQuota
            outputIcon: app.bluetoothOutput ? "ios-bluetooth" : "ios-volume-up"
            onTrackChosen: {
                if (index !== app.index || !musicClient.wantPlay)
                    app.playIndex(index)
                app.view = "player"
            }
            onPlayToggled: musicClient.toggle()
            onNowPlayingClicked: app.view = "player"
            onOutputClicked: app.openOutput()
            onAddClicked: app.openUpload()
        }

        PlayerView {
            anchors.fill: parent
            visible: app.view === "player"
            style: musicStyle
            title: musicClient.title
            position: musicClient.position
            duration: musicClient.duration
            playing: musicClient.wantPlay
            status: musicClient.connecting ? musicWords.starting
                : (musicClient.notice !== "" ? musicWords.errorText(musicClient.notice) : "")
            statusIsError: !musicClient.connecting && musicClient.notice !== ""
            volume: musicClient.volume
            onBackClicked: app.view = "library"
            onPlayToggled: musicClient.toggle()
            onPreviousClicked: musicClient.previous()
            onNextClicked: musicClient.next()
            onSeekRequested: musicClient.seekFraction(fraction)
            onVolumeStep: musicClient.adjustVolume(delta)
        }

        Loader {
            anchors.fill: parent
            active: app.view === "output"
            visible: active
            sourceComponent: OutputView {
                style: musicStyle
                words: musicWords
                options: app.outputOptions
                current: musicClient.selected
                note: app.outputNote
                onBackClicked: app.view = "library"
                onChosen: app.chooseOutput(value)
            }
        }

        Loader {
            anchors.fill: parent
            active: app.view === "upload"
            visible: active
            sourceComponent: UploadView {
                style: musicStyle
                words: musicWords
                phase: musicClient.uploadState
                url: musicClient.uploadUrl
                pin: musicClient.uploadPin
                error: musicClient.uploadError
                onBackClicked: app.view = "library"
                onStopClicked: app.stopUpload()
                onRetryClicked: musicClient.startUpload()
            }
        }
    }
}
