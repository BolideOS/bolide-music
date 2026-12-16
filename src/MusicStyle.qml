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
import org.bolide.ui 1.0

// Every size, font and colour of the player lives here. Colours are opaque:
// foreground is never faded, only backgrounds are tinted. Nothing in the app
// is ever greyed out.
QtObject {
    readonly property bool round: DeviceSpecs.hasRoundScreen

    readonly property color text: "#FFFFFF"
    readonly property color textSoft: "#D6CBEE"
    readonly property color accent: "#B794FF"
    readonly property color danger: "#FF8A80"
    readonly property color rowFill: "#241442"
    readonly property color rowFillActive: "#46288A"
    readonly property color buttonFill: "#3F2A6B"
    readonly property color buttonFillPressed: "#5E3FA3"
    readonly property color primaryFill: "#7C4DFF"
    readonly property color primaryFillPressed: "#9C73FF"
    readonly property color barTrack: "#3A2D5A"
    readonly property color barFill: "#B794FF"

    readonly property real shortSide: Math.min(Dims.w(100), Dims.h(100))

    // The text-size setting scales the fonts, but only up to 1.25x: the
    // fonts are already large, and the extra-large setting would not fit.
    readonly property real textScale: Math.min(UiScale.textPx(100) / 100, 1.25)
    readonly property real fontTitle: Dims.l(8) * textScale
    readonly property real fontButton: Dims.l(7.2) * textScale
    readonly property real fontSmall: Dims.l(5.6) * textScale

    readonly property real inset: round ? Dims.w(13) : Dims.w(4)
    readonly property real barMargin: Dims.h(round ? 8 : 1.5)

    // The shell's BorderGestureArea takes any touch that starts within this
    // distance of the top or left edge (swipe down closes, swipe right
    // minimises), so a control there never sees a tap.
    readonly property real edgeBand: Math.max(Dims.w(100), Dims.h(100)) * DeviceSpecs.borderGestureWidth
    readonly property real controlTop: Math.max(barMargin, edgeBand + 2)
    readonly property real controlInset: Math.max(inset, edgeBand + 2)

    // A thumb on a wrist is imprecise: every control has a hit area of at
    // least hitMin x hitBar, and they grow with the control-size setting.
    readonly property real hitMin: Math.max(Math.round(shortSide * 0.24),
                                            UiScale.controlPx(Math.round(shortSide * 0.24)))
    readonly property real hitBar: Math.max(Math.round(shortSide * 0.20),
                                            UiScale.controlPx(Math.round(shortSide * 0.20)))
    readonly property real hitGap: Dims.h(1.5)
    readonly property real pillHeight: Math.max(hitBar - 2 * hitGap, fontButton * 1.5)
    readonly property real pillPadding: Dims.l(1.5)
    readonly property real barHeight: pillHeight + 2 * hitGap
    readonly property real topBarHeight: controlTop + barHeight
    readonly property real rowHeight: Math.max(hitBar, fontTitle * 2.2)
    readonly property real rowGap: Dims.h(1.5)
    readonly property real rowRadius: Dims.l(4)
    readonly property real iconSize: Dims.l(8)
    readonly property real tapSlop: Math.round(shortSide * 0.07)
    readonly property real bottomMargin: round ? Dims.h(7) : barMargin
}
