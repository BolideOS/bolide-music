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

// A MouseArea for taps that survive a wobbling finger. Anything that scrolls
// takes the press from its children once the finger has moved Qt's global
// start-drag distance, which turns a slightly sloppy tap into a cancelled
// click. Outside a scrolling view this area keeps the press while the finger
// stays within `slop` of where it landed. Inside one it must not: a child
// that holds the grab makes the Flickable abandon the whole gesture, so a list
// could no longer be scrolled by a finger that starts on a row.
MouseArea {
    id: area

    property real slop: Math.round(Math.min(Dims.w(100), Dims.h(100)) * 0.07)
    property real startX: 0
    property real startY: 0
    property bool far: false
    property bool scrolls: false

    preventStealing: pressed && !far && !scrolls

    function insideScroller() {
        for (var p = area.parent; p; p = p.parent) {
            if (p.interactive === true && p.contentY !== undefined)
                return true
        }
        return false
    }

    onPressed: {
        startX = mouse.x
        startY = mouse.y
        far = false
        scrolls = insideScroller()
    }

    onPositionChanged: {
        if (Math.abs(mouse.x - startX) > slop || Math.abs(mouse.y - startY) > slop)
            far = true
    }

    onCanceled: far = false
}
