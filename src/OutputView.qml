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

// Where the sound goes: the watch speaker or a paired Bluetooth speaker.
// One tap on a row chooses it and returns to the library.
Item {
    id: view

    property var style
    property var words
    // [{value: "speaker" | address, text: "..."}]
    property var options: []
    property string current: "speaker"
    // Shown under the list: why it may be short (Bluetooth off, nothing paired)
    property string note: ""

    signal backClicked()
    signal chosen(string value)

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

            objectName: "outputBack"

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
            objectName: "outputTitle"

            text: view.words.outputTitle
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

    ListView {
        id: list

        objectName: "outputList"

        clip: true
        model: view.options
        spacing: view.style.rowGap
        boundsBehavior: Flickable.StopAtBounds
        anchors {
            top: topRow.bottom
            topMargin: view.style.hitGap
            left: parent.left
            right: parent.right
            leftMargin: view.style.inset
            rightMargin: view.style.inset
            bottom: noteLabel.visible ? noteLabel.top : parent.bottom
            bottomMargin: noteLabel.visible ? view.style.hitGap : view.style.bottomMargin
        }

        delegate: Rectangle {
            readonly property bool selected: modelData.value === view.current

            width: list.width
            height: view.style.rowHeight
            radius: view.style.rowRadius
            color: touch.pressed ? view.style.buttonFillPressed
                : (selected ? view.style.primaryFill : view.style.buttonFill)

            Label {
                anchors {
                    left: parent.left
                    right: check.left
                    verticalCenter: parent.verticalCenter
                    leftMargin: view.style.pillPadding * 2
                    rightMargin: Dims.w(1)
                }
                text: modelData.text
                color: view.style.text
                font.pixelSize: view.style.fontButton
                elide: Text.ElideRight
            }

            Icon {
                id: check

                visible: selected
                name: "ios-checkmark"
                color: view.style.text
                width: visible ? view.style.iconSize : 0
                height: view.style.iconSize
                anchors {
                    right: parent.right
                    rightMargin: view.style.pillPadding * 2
                    verticalCenter: parent.verticalCenter
                }
            }

            TapArea {
                id: touch

                anchors.fill: parent
                onClicked: view.chosen(modelData.value)
            }
        }
    }

    Label {
        id: noteLabel

        objectName: "outputNote"

        visible: view.note !== ""
        text: view.note
        color: view.style.textSoft
        font.pixelSize: view.style.fontSmall
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        width: view.width - 2 * view.style.inset
        anchors {
            bottom: parent.bottom
            bottomMargin: view.style.bottomMargin
            horizontalCenter: parent.horizontalCenter
        }
    }
}
