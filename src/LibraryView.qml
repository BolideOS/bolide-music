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

// The song list, the output chooser button and the now-playing bar.
Item {
    id: view

    property var style
    property var words
    // [{title, ...}]
    property var tracks: []
    property int currentIndex: -1
    property string currentTitle: ""
    property bool playing: false
    property string usage: ""
    property bool overQuota: false
    // {path: {pos, dur, fraction}}: where songs were left off.
    property var resume: ({})
    property string outputIcon: "ios-volume-up"

    signal trackChosen(int index)
    // The row was held: offers to delete the song.
    signal trackHeld(int index)
    signal playToggled()
    signal nowPlayingClicked()
    signal outputClicked()
    signal addClicked()

    Item {
        id: header

        objectName: "libraryHeader"

        height: view.style.barHeight
        anchors {
            top: parent.top
            topMargin: view.style.controlTop
            left: parent.left
            right: parent.right
            leftMargin: view.style.inset
            rightMargin: view.style.inset
        }

        Column {
            anchors {
                left: parent.left
                right: addButton.left
                verticalCenter: parent.verticalCenter
            }

            Label {
                objectName: "libraryTitle"

                width: parent.width
                text: view.words.title
                color: view.style.accent
                font.pixelSize: view.style.fontTitle
                font.bold: true
                elide: Text.ElideRight
            }

            Label {
                objectName: "libraryUsage"

                width: parent.width
                text: view.overQuota ? view.words.overQuota : view.usage
                color: view.overQuota ? view.style.danger : view.style.textSoft
                font.pixelSize: view.style.fontSmall
                elide: Text.ElideRight
            }
        }

        PillButton {
            id: addButton

            objectName: "libraryAdd"

            style: view.style
            iconName: "ios-add-circle-outline"
            anchors {
                right: outputButton.left
                verticalCenter: parent.verticalCenter
            }
            onClicked: view.addClicked()
        }

        PillButton {
            id: outputButton

            objectName: "libraryOutput"

            style: view.style
            iconName: view.outputIcon
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            onClicked: view.outputClicked()
        }
    }

    ListView {
        id: list

        objectName: "libraryList"

        clip: true
        model: view.tracks
        spacing: view.style.rowGap
        boundsBehavior: Flickable.StopAtBounds
        anchors {
            top: header.bottom
            topMargin: view.style.hitGap
            left: parent.left
            right: parent.right
            leftMargin: view.style.inset
            rightMargin: view.style.inset
            bottom: nowBar.visible ? nowBar.top : parent.bottom
            bottomMargin: nowBar.visible ? view.style.hitGap : view.style.bottomMargin
        }

        delegate: Rectangle {
            readonly property bool active: index === view.currentIndex
            readonly property var place: view.resume[modelData.path]

            width: list.width
            height: view.style.rowHeight
            radius: view.style.rowRadius
            color: touch.pressed ? view.style.buttonFillPressed
                : (active ? view.style.rowFillActive : view.style.rowFill)

            Label {
                anchors {
                    left: parent.left
                    right: marker.left
                    verticalCenter: parent.verticalCenter
                    verticalCenterOffset: place !== undefined ? -Dims.h(1) : 0
                    leftMargin: view.style.pillPadding * 2
                    rightMargin: Dims.w(1)
                }
                text: modelData.title
                color: view.style.text
                font.pixelSize: view.style.fontButton
                elide: Text.ElideRight
            }

            // How far the song got, shown only for songs that were left.
            Rectangle {
                objectName: "libraryPlace"

                visible: place !== undefined
                height: Dims.h(1.2)
                radius: height / 2
                color: view.style.barTrack
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                    leftMargin: view.style.pillPadding * 2
                    rightMargin: view.style.pillPadding * 2
                    bottomMargin: Dims.h(1.6)
                }

                Rectangle {
                    height: parent.height
                    radius: height / 2
                    color: view.style.barFill
                    width: place === undefined ? 0
                        : Math.max(parent.height, parent.width * Math.min(1, place.fraction))
                }
            }

            Icon {
                id: marker

                visible: active
                name: "ios-musical-notes"
                color: view.style.text
                width: visible ? view.style.iconSize : 0
                height: view.style.iconSize
                anchors {
                    right: parent.right
                    rightMargin: view.style.pillPadding * 2
                    verticalCenter: parent.verticalCenter
                    verticalCenterOffset: place !== undefined ? -Dims.h(1) : 0
                }
            }

            TapArea {
                id: touch

                anchors.fill: parent
                onClicked: view.trackChosen(index)
                onPressAndHold: view.trackHeld(index)
            }
        }
    }

    Column {
        objectName: "libraryEmpty"

        visible: view.tracks.length === 0
        spacing: Dims.h(2)
        width: view.width - 2 * view.style.inset
        anchors {
            horizontalCenter: parent.horizontalCenter
            verticalCenter: parent.verticalCenter
            verticalCenterOffset: view.style.barHeight / 2
        }

        Label {
            width: parent.width
            text: view.words.emptyTitle
            color: view.style.text
            font.pixelSize: view.style.fontTitle
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }

        Label {
            width: parent.width
            text: view.words.emptyBody
            color: view.style.textSoft
            font.pixelSize: view.style.fontSmall
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }

        PillButton {
            objectName: "libraryAddEmpty"

            style: view.style
            text: view.words.uploadTitle
            iconName: "ios-add-circle-outline"
            fill: view.style.primaryFill
            pressedFill: view.style.primaryFillPressed
            anchors.horizontalCenter: parent.horizontalCenter
            onClicked: view.addClicked()
        }
    }

    Item {
        id: nowBar

        objectName: "libraryNowPlaying"

        visible: view.currentIndex >= 0
        height: view.style.barHeight
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            leftMargin: view.style.inset
            rightMargin: view.style.inset
            bottomMargin: view.style.bottomMargin
        }

        Rectangle {
            anchors {
                fill: parent
                topMargin: view.style.hitGap
                bottomMargin: view.style.hitGap
            }
            radius: height / 2
            color: barTouch.pressed ? view.style.primaryFillPressed : view.style.primaryFill
        }

        Label {
            anchors {
                left: parent.left
                right: playButton.left
                verticalCenter: parent.verticalCenter
                leftMargin: view.style.pillPadding * 2
            }
            text: view.currentTitle
            color: view.style.text
            font.pixelSize: view.style.fontButton
            elide: Text.ElideRight
        }

        TapArea {
            id: barTouch

            anchors {
                left: parent.left
                right: playButton.left
                top: parent.top
                bottom: parent.bottom
            }
            onClicked: view.nowPlayingClicked()
        }

        PillButton {
            id: playButton

            objectName: "libraryPlay"

            style: view.style
            iconName: view.playing ? "ios-pause" : "ios-play"
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            onClicked: view.playToggled()
        }
    }
}
