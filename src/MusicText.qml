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
    //% "Add songs over Wi-Fi from your computer."
    readonly property string emptyBody: tr(qsTrId("id-music-empty-body"), "id-music-empty-body",
                                           "Add songs over Wi-Fi from your computer.")
    //% "Add songs"
    readonly property string uploadTitle: tr(qsTrId("id-music-upload-title"), "id-music-upload-title", "Add songs")
    //% "Connecting to Wi-Fi..."
    readonly property string uploadStarting: tr(qsTrId("id-music-upload-starting"), "id-music-upload-starting",
                                                "Connecting to Wi-Fi...")
    //% "Wi-Fi lost. Reconnecting..."
    readonly property string uploadJoining: tr(qsTrId("id-music-upload-joining"), "id-music-upload-joining",
                                               "Wi-Fi lost. Reconnecting...")
    //% "On a computer on the same Wi-Fi, open"
    readonly property string uploadOpen: tr(qsTrId("id-music-upload-open"), "id-music-upload-open",
                                            "On a computer on the same Wi-Fi, open")
    //% "PIN"
    readonly property string uploadPin: tr(qsTrId("id-music-upload-pin"), "id-music-upload-pin", "PIN")
    //% "mp3, flac, ogg or wav"
    readonly property string uploadFormats: tr(qsTrId("id-music-upload-formats"), "id-music-upload-formats",
                                               "mp3, flac, ogg or wav")
    //% "Stop"
    readonly property string uploadStop: tr(qsTrId("id-music-upload-stop"), "id-music-upload-stop", "Stop")
    //% "Try again"
    readonly property string uploadRetry: tr(qsTrId("id-music-upload-retry"), "id-music-upload-retry", "Try again")
    //% "Delete song?"
    readonly property string deleteTitle: tr(qsTrId("id-music-delete-title"), "id-music-delete-title", "Delete song?")
    //% "It is removed from the watch for good."
    readonly property string deleteNote: tr(qsTrId("id-music-delete-note"), "id-music-delete-note",
                                            "It is removed from the watch for good.")
    //% "Keep"
    readonly property string deleteKeep: tr(qsTrId("id-music-delete-keep"), "id-music-delete-keep", "Keep")
    //% "Delete"
    readonly property string deleteConfirm: tr(qsTrId("id-music-delete-confirm"), "id-music-delete-confirm", "Delete")
    //% "Stopped at %1"
    readonly property string deletePlace: tr(qsTrId("id-music-delete-place"), "id-music-delete-place", "Stopped at %1")

    function uploadErrorText(code) {
        switch (code) {
        case "airplane":
            //% "Airplane mode is on. Turn it off to add songs."
            return tr(qsTrId("id-music-upload-err-airplane"), "id-music-upload-err-airplane",
                      "Airplane mode is on. Turn it off to add songs.")
        case "no-network":
            //% "No Wi-Fi network joined. Join one in Settings, then try again."
            return tr(qsTrId("id-music-upload-err-network"), "id-music-upload-err-network",
                      "No Wi-Fi network joined. Join one in Settings, then try again.")
        case "radio":
            //% "Could not turn Wi-Fi on."
            return tr(qsTrId("id-music-upload-err-radio"), "id-music-upload-err-radio",
                      "Could not turn Wi-Fi on.")
        case "idle":
            //% "Stopped after a few quiet minutes."
            return tr(qsTrId("id-music-upload-err-idle"), "id-music-upload-err-idle",
                      "Stopped after a few quiet minutes.")
        case "limit":
            //% "Stopped after 30 minutes."
            return tr(qsTrId("id-music-upload-err-limit"), "id-music-upload-err-limit",
                      "Stopped after 30 minutes.")
        case "power":
            //% "Could not keep the watch awake."
            return tr(qsTrId("id-music-upload-err-power"), "id-music-upload-err-power",
                      "Could not keep the watch awake.")
        default:
            //% "Could not start the upload page."
            return tr(qsTrId("id-music-upload-err-server"), "id-music-upload-err-server",
                      "Could not start the upload page.")
        }
    }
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
    //% "No speaker is connected. Connect one in Settings, Bluetooth."
    readonly property string noSpeakers: tr(qsTrId("id-music-no-speakers"), "id-music-no-speakers",
                                            "No speaker is connected. Connect one in Settings, Bluetooth.")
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
        case "fell-back":
            //% "Speaker disconnected. Playing on the watch."
            return tr(qsTrId("id-music-fell-back"), "id-music-fell-back",
                      "Speaker disconnected. Playing on the watch.")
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
