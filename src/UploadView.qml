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

// Adding songs over Wi-Fi: shows the address and PIN to type into a browser on
// a computer on the same network. The service does the work, so going back
// leaves it running; Stop ends it and turns the radio off again.
Item {
    id: view

    property var style
    property var words
    // off | starting | waiting | ready | error
    property string phase: "off"
    property string url: ""
    property string pin: ""
    property string error: ""

    signal backClicked()
    signal stopClicked()
    signal retryClicked()

    readonly property bool failed: phase === "error"
    readonly property bool ready: phase === "ready"
    // "http://192.168.1.5:8080/" -> "192.168.1.5:8080"
    readonly property string address: url.replace(/^http:\/\//, "").replace(/\/$/, "")
    // "123456" -> "123 456"
    readonly property string pinText: pin.length === 6 ? pin.slice(0, 3) + " " + pin.slice(3) : pin
    readonly property string progress: phase === "waiting" ? words.uploadJoining : words.uploadStarting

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

            objectName: "uploadBack"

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
            objectName: "uploadTitle"

            text: view.words.uploadTitle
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

        objectName: "uploadScroll"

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
                objectName: "uploadProgress"

                visible: !view.ready && !view.failed
                width: parent.width
                text: view.progress
                color: view.style.text
                font.pixelSize: view.style.fontButton
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            Label {
                objectName: "uploadOpen"

                visible: view.ready
                width: parent.width
                text: view.words.uploadOpen
                color: view.style.textSoft
                font.pixelSize: view.style.fontSmall
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            Label {
                objectName: "uploadAddress"

                visible: view.ready
                width: parent.width
                text: view.address
                color: view.style.accent
                font.pixelSize: view.style.fontTitle
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAnywhere
            }

            Label {
                objectName: "uploadPinLabel"

                visible: view.ready
                width: parent.width
                text: view.words.uploadPin
                color: view.style.textSoft
                font.pixelSize: view.style.fontSmall
                horizontalAlignment: Text.AlignHCenter
            }

            Label {
                objectName: "uploadPin"

                visible: view.ready
                width: parent.width
                text: view.pinText
                color: view.style.text
                font.pixelSize: view.style.fontTitle * 1.8
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
            }

            Label {
                objectName: "uploadFormats"

                visible: view.ready
                width: parent.width
                text: view.words.uploadFormats
                color: view.style.textSoft
                font.pixelSize: view.style.fontSmall
                horizontalAlignment: Text.AlignHCenter
            }

            Label {
                objectName: "uploadError"

                visible: view.failed
                width: parent.width
                text: view.words.uploadErrorText(view.error)
                color: view.style.danger
                font.pixelSize: view.style.fontButton
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            PillButton {
                objectName: "uploadRetry"

                visible: view.failed
                style: view.style
                text: view.words.uploadRetry
                iconName: "ios-wifi"
                fixedWidth: parent.width
                onClicked: view.retryClicked()
            }

            PillButton {
                objectName: "uploadStop"

                visible: !view.failed
                style: view.style
                text: view.words.uploadStop
                iconName: "ios-close"
                contentColor: view.style.danger
                fixedWidth: parent.width
                onClicked: view.stopClicked()
            }
        }
    }
}
