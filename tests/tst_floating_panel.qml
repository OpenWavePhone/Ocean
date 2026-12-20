import QtQuick
import QtTest
import ".."

Item {
    id: scene
    width: 768
    height: 1366

    QtObject {
        id: surface
        property rect geometry: Qt.rect(200, 300, 300, 160)
        property bool mapped: true
        property string owner: "com.example.timer"
        property int dismissals: 0
        function moveTo(x, y) { geometry = Qt.rect(Math.round(x), Math.round(y), geometry.width, geometry.height) }
        function dismiss() { ++dismissals }
    }

    MouseArea {
        id: below
        anchors.fill: parent
        property int presses: 0
        onPressed: ++presses
    }

    FloatingPanel {
        id: floating
        panel: surface
        reduceMotion: true

        MouseArea {
            id: content
            anchors.fill: parent
            property int clicks: 0
            property int cancels: 0
            onClicked: ++clicks
            onCanceled: ++cancels
        }
    }

    SignalSpy { id: closing; target: floating; signalName: "closing" }

    TestCase {
        name: "FloatingPanel"
        when: windowShown

        function init() {
            surface.geometry = Qt.rect(200, 300, 300, 160)
            surface.mapped = true
            surface.dismissals = 0
            floating.available = true
            floating.confirming = false
            content.clicks = 0
            content.cancels = 0
            below.presses = 0
            closing.clear()
            wait(20)
        }

        function closeButton() { return findChild(floating, "floatingPanelClose") }

        function test_sits_where_the_shell_put_it() {
            compare(floating.x, 200)
            compare(floating.y, 300)
            compare(floating.width, 300)
            compare(floating.height, 160)
            verify(floating.visible)
        }

        function test_tap_reaches_the_application_and_nothing_behind() {
            mouseClick(floating, 40, 40)
            compare(content.clicks, 1)
            compare(below.presses, 0)
            compare(surface.geometry.x, 200)
        }

        function test_dragging_moves_it_without_clicking() {
            mousePress(scene, 260, 340)
            mouseMove(scene, 300, 380)
            mouseMove(scene, 360, 440)
            mouseRelease(scene, 360, 440)
            compare(surface.geometry.x, 300)
            compare(surface.geometry.y, 400)
            compare(content.clicks, 0)
            compare(content.cancels, 1)
            compare(below.presses, 0)
        }

        function test_touch_dragging_moves_it() {
            const touch = touchEvent(scene)
            touch.press(0, scene, 260, 340).commit()
            touch.move(0, scene, 300, 380).commit()
            touch.move(0, scene, 360, 440).commit()
            touch.release(0, scene, 360, 440).commit()
            compare(surface.geometry.x, 300)
            compare(surface.geometry.y, 400)
            compare(content.clicks, 0)
        }

        function test_long_press_offers_to_close() {
            mousePress(floating, 40, 40)
            tryVerify(() => floating.confirming, 2000)
            mouseRelease(floating, 40, 40)
            compare(content.clicks, 0)
            compare(surface.dismissals, 0)
            wait(20)
            const button = closeButton()
            mouseClick(button, button.width / 2, button.height / 2)
            compare(surface.dismissals, 1)
            compare(closing.count, 1)
            compare(closing.signalArguments[0][0], "com.example.timer")
        }

        function test_tapping_beside_the_button_keeps_it() {
            floating.confirming = true
            wait(20)
            mouseClick(floating, 10, 10)
            verify(!floating.confirming)
            compare(surface.dismissals, 0)
            compare(content.clicks, 0)
            mouseClick(floating, 10, 10)
            compare(content.clicks, 1)
        }

        function test_the_offer_goes_away_by_itself() {
            floating.confirming = true
            tryVerify(() => !floating.confirming, 6000)
            compare(surface.dismissals, 0)
        }

        function test_hidden_while_locked_or_unmapped() {
            floating.confirming = true
            floating.available = false
            verify(!floating.visible)
            verify(!floating.confirming)
            mouseClick(scene, 260, 340)
            compare(content.clicks, 0)
            compare(below.presses, 1)
            floating.available = true
            surface.mapped = false
            verify(!floating.visible)
        }

        function test_close_button_fits_a_small_panel() {
            surface.geometry = Qt.rect(100, 100, 64, 64)
            compare(floating.closeSize, 56)
            surface.geometry = Qt.rect(100, 100, 600, 400)
            compare(floating.closeSize, 96)
        }
    }
}
