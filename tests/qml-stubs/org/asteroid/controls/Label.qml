import QtQuick 2.12
import org.asteroid.controls 1.0
import org.bolide.ui 1.0

// Host test stand-in for the BolideOS-patched qml-asteroid Label.
Text {
    color: "white"
    font.family: UiScale.fontFamily
    font.pixelSize: UiScale.textPx(Dims.defaultFontSize)
    elide: Text.ElideRight
    clip: true
}
