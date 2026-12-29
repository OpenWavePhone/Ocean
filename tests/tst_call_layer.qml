import QtQuick
import QtQuick.Window
import QtTest
import ".."

Item {
    id: scene
    width: 768
    height: 1366

    QtObject {
        id: controller
        property string state: ""
        property string number: ""
        property int seconds: 0
        property var log: []
        property bool audioReady: false
        property bool muted: false
        property bool speakerReady: false
        property bool speaker: false
        signal callChanged()

        function ring(next, line) {
            state = next
            if (line !== undefined)
                number = line
            callChanged()
        }
        function answer() { log.push("answer"); ring("active") }
        function hangUp() { log.push("end"); ring("") }
        function sendTone(key) { log.push("tone " + key) }
        function toggleMute() { log.push("mute"); muted = !muted }
        function toggleSpeaker() { log.push("speaker"); speaker = !speaker }
        function redial(target) { log.push("redial " + target); ring("calling", target) }
    }

    Rectangle {
        anchors.fill: parent
        color: "#24405a"
    }

    CallLayer {
        id: layer
        anchors.fill: parent
        controller: controller
        reduceMotion: true
    }

    SignalSpy {
        id: arrivals
        target: layer
        signalName: "arrived"
    }

    TestCase {
        name: "CallLayer"
        when: windowShown

        function init() {
            scene.width = 768
            scene.height = 1366
            layer.locked = false
            layer.screenOff = false
            controller.ring("", "")
            layer.finish()
            layer.logText = ""
            controller.log = []
            controller.seconds = 0
            arrivals.clear()
        }

        function tap(name) {
            const item = findChild(layer, name)
            verify(item !== null, name)
            verify(item.visible, name)
            waitForRendering(layer)
            mouseClick(item)
        }

        function incoming() {
            controller.ring("incoming", "+1 555 765 4321")
        }

        function test_hidden_without_a_call() {
            verify(!layer.visible)
            verify(!layer.covering)
        }

        function test_incoming_shows_the_card() {
            incoming()
            verify(layer.visible)
            verify(layer.covering)
            compare(arrivals.count, 1)
            compare(findChild(layer, "callName").text, "+1 555 765 4321")
            const card = findChild(layer, "callCard")
            compare(card.height, 284)
            compare(card.y + card.height, 683)
        }

        function test_answer_then_end_shows_call_ended() {
            incoming()
            tap("callAnswer")
            compare(controller.log, ["answer"])
            compare(layer.phase, "active")
            tryCompare(findChild(layer, "callCard"), "height", 334)
            controller.seconds = 84
            compare(findChild(layer, "callTimer").text, "01:24")
            tap("callEnd")
            compare(layer.phase, "ended")
            verify(layer.covering)
            tryCompare(layer, "present", false, 2000)
            compare(layer.logText, "")
        }

        function test_decline_removes_the_card() {
            incoming()
            tap("callDecline")
            compare(controller.log, ["end"])
            verify(!layer.present)
            verify(!layer.visible)
        }

        function test_locked_missed_and_declined_calls_leave_a_log_entry() {
            layer.locked = true
            incoming()
            controller.ring("")
            compare(layer.logText, "Missed call · +1 555 765 4321")
            incoming()
            compare(layer.logText, "")
            tap("callDecline")
            compare(layer.logText, "Declined call · +1 555 765 4321")
            tap("callLog")
            compare(controller.log, ["end", "redial +1 555 765 4321"])
            compare(layer.phase, "calling")
            tap("callCancel")
            compare(layer.logText, "Cancelled call · +1 555 765 4321")
            layer.locked = false
            compare(layer.logText, "")
        }

        function test_minimise_and_expand() {
            incoming()
            tap("callIncomingMinimise")
            verify(layer.minimised)
            verify(!layer.covering)
            verify(findChild(layer, "callMini").visible)
            compare(findChild(layer, "callMiniStatus").text, "Incoming call")
            tap("callExpand")
            verify(layer.covering)
            tap("callIncomingMinimise")
            tap("callMiniAnswer")
            compare(controller.log, ["answer"])
            compare(layer.phase, "active")
            verify(layer.minimised)
            tap("callMiniHang")
            verify(!layer.present)
        }

        function test_swipe_down_minimises() {
            incoming()
            waitForRendering(layer)
            mouseDrag(scene, 384, 300, 0, 300)
            verify(layer.minimised)
        }

        function test_keypad_sends_tones() {
            controller.ring("calling", "123")
            compare(findChild(layer, "callStatus").text, "Calling…")
            controller.ring("active")
            tap("callKeypad")
            tryCompare(findChild(layer, "callCard"), "height", 504)
            tap("callKey_5")
            tap("callKey_#")
            compare(controller.log, ["tone 5", "tone #"])
            compare(findChild(layer, "callTyped").text, "5#")
            tap("callHidePad")
            tryCompare(findChild(layer, "callCard"), "height", 334)
        }

        function test_mute_is_inert_without_an_audio_device() {
            controller.audioReady = false
            controller.ring("active", "123")
            const mute = findChild(layer, "callMute")
            compare(mute.enabled, false)
            compare(mute.opacity, 0.35)
            tap("callMute")
            compare(controller.log, [])
        }

        function test_mute_toggles_during_a_call() {
            controller.audioReady = true
            controller.muted = false
            controller.ring("calling", "123")
            compare(findChild(layer, "callMute").enabled, false)
            controller.ring("active")
            const mute = findChild(layer, "callMute")
            tryCompare(mute, "enabled", true)
            tap("callMute")
            compare(controller.log, ["mute"])
            tryCompare(mute, "muted", true)
            tap("callMute")
            compare(controller.log, ["mute", "mute"])
            tryCompare(mute, "muted", false)
            controller.audioReady = false
        }

        function test_speaker_toggles_only_where_there_is_an_earpiece() {
            controller.speakerReady = false
            controller.speaker = true
            controller.ring("active", "123")
            const button = findChild(layer, "callSpeaker")
            compare(button.enabled, false)
            compare(button.on, false)
            compare(button.opacity, 0.35)
            tap("callSpeaker")
            compare(controller.log, [])
            controller.speakerReady = true
            controller.speaker = false
            tryCompare(button, "enabled", true)
            tap("callSpeaker")
            tryCompare(button, "on", true)
            tap("callSpeaker")
            tryCompare(button, "on", false)
            compare(controller.log, ["speaker", "speaker"])
            controller.speakerReady = false
        }

        function test_new_call_replaces_the_ended_card() {
            controller.ring("active", "111")
            controller.ring("")
            compare(layer.phase, "ended")
            controller.ring("incoming", "222")
            compare(layer.phase, "incoming")
            wait(1500)
            compare(layer.phase, "incoming")
            verify(layer.covering)
        }

        function test_screen_off_hides_the_card() {
            incoming()
            layer.screenOff = true
            verify(!layer.visible)
        }

        function test_card_fits_every_screen_shape() {
            incoming()
            const shapes = [[768, 1366], [408, 952], [1366, 768], [600, 800]]
            for (let index = 0; index < shapes.length; ++index) {
                scene.width = shapes[index][0]
                scene.height = shapes[index][1]
                for (const phase of ["incoming", "active"]) {
                    controller.ring(phase)
                    const card = findChild(layer, "callCard")
                    tryCompare(card, "height", phase === "active" ? 334 : 284)
                    const from = card.mapToItem(layer, 0, 0)
                    const to = card.mapToItem(layer, card.width, card.height)
                    verify(from.x >= 0 && from.y >= 0, shapes[index] + " " + from)
                    verify(to.x <= layer.width + 0.5 && to.y <= layer.height + 0.5, shapes[index] + " " + to)
                }
                controller.ring("")
                layer.finish()
                controller.ring("incoming", "+1 555 765 4321")
            }
        }
    }
}
