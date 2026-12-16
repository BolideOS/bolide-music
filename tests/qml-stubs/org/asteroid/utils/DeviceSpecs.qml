pragma Singleton
import QtQuick 2.12

// Host test stand-in for the qml-asteroid DeviceSpecs singleton.
QtObject {
    property bool hasRoundScreen: false
    property int flatTireHeight: 0
    // The shell's BorderGestureArea takes this fraction of the display from
    // every edge.
    property real borderGestureWidth: 0.1
}
