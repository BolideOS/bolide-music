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

// The playing song: title, progress, transport and volume.
Item {
    id: view

    property var style
    property string title: ""
    property real position: 0
    property real duration: 0
    property bool playing: false
    // A connection message or an error; replaces the time while set.
    property string status: ""
    property bool statusIsError: false
    // 0..1
    property real volume: 0

    signal backClicked()
    signal playToggled()
    signal previousClicked()
    signal nextClicked()
    signal seekRequested(real fraction)
    signal volumeStep(real delta)

    function clock(ms) {
        var total = Math.max(0, Math.floor(ms / 1000))
        var seconds = total % 60
        return Math.floor(total / 60) + ":" + (seconds < 10 ? "0" : "") + seconds
    }

    Item {
        id: topRow

        height: view.style.barHeight
        anchors {
            top: parent.top
            topMargin: view.style.controlTop
            left: parent.left
            right: parent.right
        }

        PillButton {
            id: backButton

            objectName: "playerBack"

            style: view.style
            iconName: "ios-arrow-back"
            anchors {
                left: parent.left
                leftMargin: view.style.controlInset
                verticalCenter: parent.verticalCenter
            }
            onClicked: view.backClicked()
        }

        Label {
            objectName: "playerTitle"

            text: view.title
            color: view.style.text
            font.pixelSize: view.style.fontButton
            font.bold: true
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            anchors {
                left: backButton.right
                right: parent.right
                top: parent.top
                bottom: parent.bottom
                leftMargin: view.style.pillPadding
                rightMargin: view.style.inset
            }
        }
    }

    Label {
        id: statusLabel

        objectName: "playerStatus"

        text: view.status !== "" ? view.status
            : view.clock(view.position) + " / " + view.clock(view.duration)
        color: view.statusIsError ? view.style.danger : view.style.textSoft
        font.pixelSize: view.style.fontSmall
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        width: parent.width - 2 * view.style.inset
        anchors {
            top: topRow.bottom
            topMargin: view.style.hitGap
            horizontalCenter: parent.horizontalCenter
        }
    }

    Item {
        id: progress

        objectName: "playerProgress"

        height: view.style.hitBar * 0.6
        anchors {
            top: statusLabel.bottom
            left: parent.left
            right: parent.right
            leftMargin: view.style.inset
            rightMargin: view.style.inset
        }

        Rectangle {
            id: track

            height: Dims.h(2.4)
            radius: height / 2
            color: view.style.barTrack
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
            }

            Rectangle {
                height: parent.height
                radius: height / 2
                color: view.style.barFill
                width: view.duration > 0
                    ? parent.width * Math.min(1, Math.max(0, view.position / view.duration)) : 0
            }
        }

        TapArea {
            anchors.fill: parent
            onClicked: view.seekRequested(Math.max(0, Math.min(1, mouse.x / width)))
        }
    }

    Row {
        id: transport

        spacing: Dims.w(1.5)
        anchors {
            top: progress.bottom
            horizontalCenter: parent.horizontalCenter
        }

        PillButton {
            objectName: "playerPrevious"

            style: view.style
            iconName: "ios-skip-backward"
            anchors.verticalCenter: parent.verticalCenter
            onClicked: view.previousClicked()
        }

        PillButton {
            objectName: "playerPlay"

            style: view.style
            iconName: view.playing ? "ios-pause" : "ios-play"
            fill: view.style.primaryFill
            pressedFill: view.style.primaryFillPressed
            fixedWidth: view.style.hitMin * 1.35
            sizeFactor: 1.1
            anchors.verticalCenter: parent.verticalCenter
            onClicked: view.playToggled()
        }

        PillButton {
            objectName: "playerNext"

            style: view.style
            iconName: "ios-skip-forward"
            anchors.verticalCenter: parent.verticalCenter
            onClicked: view.nextClicked()
        }
    }

    Row {
        id: volumeRow

        spacing: Dims.w(1.5)
        anchors {
            top: transport.bottom
            horizontalCenter: parent.horizontalCenter
        }

        PillButton {
            objectName: "playerVolumeDown"

            style: view.style
            iconName: "ios-volume-down"
            anchors.verticalCenter: parent.verticalCenter
            onClicked: view.volumeStep(-0.1)
        }

        Label {
            objectName: "playerVolume"

            text: Math.round(view.volume * 100) + "%"
            color: view.style.text
            font.pixelSize: view.style.fontButton
            horizontalAlignment: Text.AlignHCenter
            width: view.style.hitMin
            anchors.verticalCenter: parent.verticalCenter
        }

        PillButton {
            objectName: "playerVolumeUp"

            style: view.style
            iconName: "ios-volume-up"
            anchors.verticalCenter: parent.verticalCenter
            onClicked: view.volumeStep(0.1)
        }
    }
}
