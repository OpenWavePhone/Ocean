import QtQuick
import OpenWave.QuickMenu as Applets

Item {
    id: layer

    property var input: null
    property bool allowed: true
    property bool reduceMotion: false
    property string fontFamily: "Source Sans Pro"
    property real reveal: 0
    property real surfaceScale: 1
    property real surfaceTop: 0
    property bool external: false
    property real externalHeight: 0
    readonly property real keyboardFit: height > 0 ? Math.min(1, height * 0.5 / keyboard.height) : 1
    // The keyboard of its own program takes up to half of the screen as well. Right after a turn it still goes by the
    // old screen, and for a moment asks for more than there is.
    readonly property real externalLimit: height > 0 ? Math.ceil(height * 0.51) : externalHeight
    readonly property real keyboardHeight: external ? Math.min(externalHeight, externalLimit) : keyboard.height * keyboardFit
    readonly property real coverage: external ? keyboardHeight : keyboardHeight * reveal
    readonly property bool wanted: input !== null && input.open && allowed

    function dismiss() {
        if (input && input.open) {
            input.dismiss()
            return true
        }
        return false
    }

    function reportRect() {
        if (!input || width <= 0 || height <= 0) return
        input.setKeyboardRect(Qt.rect(0, (height - keyboardHeight - surfaceTop) / surfaceScale,
                                      width / surfaceScale, keyboardHeight / surfaceScale))
    }

    onWidthChanged: reportRect()
    onHeightChanged: reportRect()
    onSurfaceScaleChanged: reportRect()
    onSurfaceTopChanged: reportRect()
    onInputChanged: reportRect()
    onAllowedChanged: if (!allowed) dismiss()
    onWantedChanged: {
        slide.stop()
        slide.to = wanted ? 1 : 0
        slide.duration = reduceMotion ? 0 : wanted ? 275 : 340
        slide.easing.bezierCurve = wanted ? [0.2, 0, 0, 1, 1, 1] : [0.3, 0, 1, 1, 1, 1]
        if (wanted) {
            Applets.Appearance.refresh()
            keyboard.reset()
        } else {
            keyboard.cancelAll()
        }
        slide.start()
    }

    NumberAnimation {
        id: slide
        target: layer
        property: "reveal"
        easing.type: Easing.BezierSpline
    }

    DropletKeyboard {
        id: keyboard
        objectName: "dropletKeyboard"
        width: layer.width / layer.keyboardFit
        y: layer.height - layer.coverage
        scale: layer.keyboardFit
        transformOrigin: Item.TopLeft
        visible: layer.reveal > 0 && !layer.external
        enabled: layer.wanted && !layer.external
        hue: Applets.Appearance.accent.hslHue
        saturation: Applets.Appearance.accent.hslSaturation
        numeric: layer.input ? layer.input.numeric : false
        reduceMotion: layer.reduceMotion
        fontFamily: layer.fontFamily
        onTyped: text => layer.input.commit(text)
        onErase: layer.input.press(Qt.Key_Backspace)
        onEnter: layer.input.press(Qt.Key_Return)
        onSwipedDown: layer.dismiss()
    }
}
