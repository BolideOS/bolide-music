pragma Singleton
import QtQuick 2.12
import org.asteroid.utils 1.0

// Host test stand-in for qml-asteroid's Dims: the same formulas on a settable
// panel size (the Beluga panel is 320x360).
QtObject {
    property real screenW: 320
    property real screenH: 360

    function w(number) { return (number / 100) * screenW }
    function h(number) { return (number / 100) * (screenH + DeviceSpecs.flatTireHeight) }
    function l(number) {
        return screenW > (screenH + DeviceSpecs.flatTireHeight) ? h(number) : w(number)
    }

    property real iconButtonMargin: l(3)
    property real defaultFontSize: l(7)
}
