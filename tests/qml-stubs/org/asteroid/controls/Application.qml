import QtQuick 2.12

// Host test stand-in for qml-asteroid's Application: a plain backdrop that
// carries the colours the app sets.
Item {
    property color centerColor: "#0E2A12"
    property color outerColor: "#000000"

    Rectangle {
        anchors.fill: parent
        color: parent.outerColor
    }
}
