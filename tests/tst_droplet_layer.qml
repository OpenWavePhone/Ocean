import QtQuick
import QtTest
import ".."

Item {
    id: scene
    width: 768; height: 1366

    DropletLayer {
        id: layer
        anchors.fill: parent
        input: QtObject {
            property bool open: true
            property bool numeric: false
            function setKeyboardRect(rect) {}
            function dismiss() { open = false }
        }
        reduceMotion: true
    }

    TestCase {
        name: "DropletLayer"
        when: windowShown

        function init() {
            scene.width = 768; scene.height = 1366
            layer.external = false
            layer.externalHeight = 0
        }
        function test_ownKeyboardTakesUpToHalfTheScreen() {
            compare(layer.keyboardHeight, 524)
            scene.width = 1366; scene.height = 768
            fuzzyCompare(layer.keyboardHeight, 384, 0.01)
        }
        function test_otherProgramsKeyboardKeepsItsHeight() {
            layer.external = true
            layer.externalHeight = 524
            compare(layer.keyboardHeight, 524)
            compare(layer.coverage, 524)
            // It rounds up, so it may be a little over half.
            scene.width = 1366; scene.height = 768
            layer.externalHeight = 387
            compare(layer.keyboardHeight, 387)
        }
        function test_otherProgramsKeyboardNeverTakesTheWholeScreen() {
            layer.external = true
            scene.width = 1366; scene.height = 768
            layer.externalHeight = 925 // what it asks for right after a turn
            verify(layer.keyboardHeight <= 0.55 * scene.height, layer.keyboardHeight)
            compare(layer.coverage, layer.keyboardHeight)
        }
    }
}
