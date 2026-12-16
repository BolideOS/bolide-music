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

// Every user-visible string, so the views carry no text of their own.
QtObject {
    // qsTrId returns the id itself when no translation is installed; show the
    // English text then instead of a raw id.
    function tr(translated, id, fallback) {
        return translated === id ? fallback : translated
    }

    //% "Songs"
    readonly property string title: tr(qsTrId("id-music-title"), "id-music-title", "Songs")
    //% "No music yet"
    readonly property string emptyTitle: tr(qsTrId("id-music-empty-title"), "id-music-empty-title", "No music yet")
    //% "Copy songs from your computer with bolide-music-push."
    readonly property string emptyBody: tr(qsTrId("id-music-empty-body"), "id-music-empty-body",
                                           "Copy songs from your computer with bolide-music-push.")
    //% "Library is over its size limit"
    readonly property string overQuota: tr(qsTrId("id-music-over-quota"), "id-music-over-quota",
                                           "Library is over its size limit")
    //% "Play on"
    readonly property string outputTitle: tr(qsTrId("id-music-output-title"), "id-music-output-title", "Play on")
    //% "Watch speaker"
    readonly property string speaker: tr(qsTrId("id-music-output-speaker"), "id-music-output-speaker", "Watch speaker")
    //% "Bluetooth is off. Turn it on in the quick panel."
    readonly property string bluetoothOff: tr(qsTrId("id-music-bt-off"), "id-music-bt-off",
                                              "Bluetooth is off. Turn it on in the quick panel.")
    //% "No paired speakers found."
    readonly property string noSpeakers: tr(qsTrId("id-music-no-speakers"), "id-music-no-speakers",
                                            "No paired speakers found.")
    //% "Starting audio..."
    readonly property string starting: tr(qsTrId("id-music-starting"), "id-music-starting", "Starting audio...")

    function errorText(code) {
        switch (code) {
        case "bluetooth-off":
            return bluetoothOff
        case "not-paired":
            //% "This speaker is no longer paired."
            return tr(qsTrId("id-music-err-not-paired"), "id-music-err-not-paired",
                      "This speaker is no longer paired.")
        case "connect-failed":
            //% "Could not connect. Is the speaker on and in range?"
            return tr(qsTrId("id-music-err-connect"), "id-music-err-connect",
                      "Could not connect. Is the speaker on and in range?")
        case "output-lost":
            //% "The speaker disconnected."
            return tr(qsTrId("id-music-err-output-lost"), "id-music-err-output-lost",
                      "The speaker disconnected.")
        case "no-lease":
        case "lease-lost":
        case "no-audio":
            //% "The audio system did not start."
            return tr(qsTrId("id-music-err-audio"), "id-music-err-audio",
                      "The audio system did not start.")
        default:
            //% "Could not play this song."
            return tr(qsTrId("id-music-err-play"), "id-music-err-play", "Could not play this song.")
        }
    }
}
