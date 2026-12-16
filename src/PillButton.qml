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

// A rounded button with an optional icon and text. The item is the hit area
// (at least style.hitMin x style.barHeight); the drawn pill is centred inside
// it, hitGap smaller on each side. Colours are opaque; the pressed state
// swaps to a second opaque fill. Never dimmed or disabled.
Item {
    id: pill

    property var style
    property string text: ""
    property string iconName: ""
    property color fill: style.buttonFill
    property color pressedFill: style.buttonFillPressed
    property color contentColor: style.text
    // 0 sizes the pill to its content; otherwise the hit area is this wide
    property real fixedWidth: 0
    // Scales the pill and icon, for the one big play button
    property real sizeFactor: 1
    signal clicked()

    height: style.barHeight * sizeFactor
    width: fixedWidth > 0 ? fixedWidth
        : Math.max(style.hitMin, content.width + 2 * style.pillPadding + 2 * style.hitGap)

    Rectangle {
        id: shape

        anchors.centerIn: parent
        height: pill.height - 2 * pill.style.hitGap
        width: pill.width - 2 * pill.style.hitGap
        radius: height / 2
        color: touch.pressed ? pill.pressedFill : pill.fill
    }

    Row {
        id: content

        anchors.centerIn: parent
        spacing: Dims.w(1.5)

        Icon {
            visible: pill.iconName !== ""
            name: pill.iconName
            color: pill.contentColor
            width: shape.height * 0.5
            height: width
            anchors.verticalCenter: parent.verticalCenter
        }

        Label {
            id: label

            visible: pill.text !== ""
            text: pill.text
            color: pill.contentColor
            font.pixelSize: pill.style.fontButton
            // Long text shrinks to the pill instead of spilling out of it.
            width: pill.fixedWidth <= 0 ? implicitWidth
                : Math.min(implicitWidth, Math.max(0, shape.width
                    - 2 * pill.style.pillPadding
                    - (pill.iconName !== "" ? shape.height * 0.5 + content.spacing : 0)))
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    TapArea {
        id: touch

        anchors.fill: parent
        onClicked: pill.clicked()
    }
}
