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

// Asks before a song is removed from the watch for good. Reached by holding a
// song in the list. Keep is first and Delete is the last control, both as wide
// as the screen allows.
Item {
    id: view

    property var style
    property var words
    property string songTitle: ""
    property string sizeText: ""
    // Where the song was left, in ms; 0 when it was not started.
    property real placeMs: 0

    signal backClicked()
    signal deleteClicked()

    readonly property string detail: placeMs > 0
        ? sizeText + "  -  " + words.deletePlace.replace("%1", clock(placeMs))
        : sizeText

    function clock(ms) {
        var total = Math.max(0, Math.floor(ms / 1000))
        var seconds = total % 60
        var minutes = Math.floor(total / 60) % 60
        var hours = Math.floor(total / 3600)
        var pad = function (n) { return (n < 10 ? "0" : "") + n }
        return hours > 0 ? hours + ":" + pad(minutes) + ":" + pad(seconds)
                         : minutes + ":" + pad(seconds)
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

            objectName: "deleteBack"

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
            objectName: "deleteTitle"

            text: view.words.deleteTitle
            color: view.style.accent
            font.pixelSize: view.style.fontTitle
            font.bold: true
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

    Flickable {
        id: flick

        objectName: "deleteScroll"

        clip: true
        contentWidth: width
        contentHeight: body.height
        boundsBehavior: Flickable.StopAtBounds
        anchors {
            top: topRow.bottom
            topMargin: view.style.hitGap
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            leftMargin: view.style.inset
            rightMargin: view.style.inset
            bottomMargin: view.style.bottomMargin
        }

        Column {
            id: body

            width: flick.width
            spacing: Dims.h(1.5)

            Label {
                objectName: "deleteSong"

                width: parent.width
                text: view.songTitle
                color: view.style.text
                font.pixelSize: view.style.fontButton
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
            }

            Label {
                objectName: "deleteDetail"

                width: parent.width
                text: view.detail
                color: view.style.textSoft
                font.pixelSize: view.style.fontSmall
                horizontalAlignment: Text.AlignHCenter
            }

            Label {
                objectName: "deleteNote"

                width: parent.width
                text: view.words.deleteNote
                color: view.style.textSoft
                font.pixelSize: view.style.fontSmall
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            PillButton {
                objectName: "deleteKeep"

                style: view.style
                text: view.words.deleteKeep
                iconName: "ios-checkmark"
                fill: view.style.primaryFill
                pressedFill: view.style.primaryFillPressed
                fixedWidth: parent.width
                onClicked: view.backClicked()
            }

            PillButton {
                objectName: "deleteConfirm"

                style: view.style
                text: view.words.deleteConfirm
                iconName: "ios-trash"
                contentColor: view.style.danger
                fixedWidth: parent.width
                onClicked: view.deleteClicked()
            }
        }
    }
}
