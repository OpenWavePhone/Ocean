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

    // Keeps the questions until the test answers them
    QtObject {
        id: people
        property var asked: []
        property var waiting: []

        function match(numbers, done) {
            asked.push(numbers[0])
            waiting.push(done)
        }
        function answer(index, name, photo) {
            waiting[index]([name ? {id: "sql-5", name: name, photo: photo || ""} : {}], "")
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#24405a"
    }

    CallLayer {
        id: layer
        anchors.fill: parent
        controller: controller
        contacts: people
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
            people.asked = []
            people.waiting = []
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

        function test_contact_has_a_name_and_a_photo() {
            incoming()
            compare(people.asked, ["+1 555 765 4321"])
            const name = findChild(layer, "callName"), photo = findChild(layer, "callPhoto")
            compare(name.text, "+1 555 765 4321")
            verify(!photo.visible)
            people.answer(0, "Ada Lovelace", Qt.resolvedUrl("../assets/icons/Settings.png"))
            compare(name.text, "Ada Lovelace")
            tryCompare(photo, "visible", true)
            // The gear in the middle is light, and what is behind it is dark.
            const place = photo.mapToItem(layer, photo.width / 2, photo.height * 0.38)
            tryVerify(() => grabImage(layer).red(place.x, place.y) > 120)
            tap("callAnswer")
            compare(name.text, "Ada Lovelace")
            tap("callMinimise")
            compare(findChild(layer, "callMiniName").text, "Ada Lovelace")
            compare(people.asked.length, 1)
        }

        function test_nobody_has_the_number() {
            incoming()
            people.answer(0, "")
            compare(findChild(layer, "callName").text, "+1 555 765 4321")
            verify(!findChild(layer, "callPhoto").visible)
        }

        function test_late_answer_belongs_to_the_call_before() {
            incoming()
            tap("callDecline")
            controller.ring("incoming", "222")
            compare(people.asked, ["+1 555 765 4321", "222"])
            people.answer(1, "Grace Hopper")
            people.answer(0, "Ada Lovelace", Qt.resolvedUrl("../assets/icons/Settings.png"))
            compare(findChild(layer, "callName").text, "Grace Hopper")
            compare(layer.photo.toString(), "")
            tap("callDecline")
            controller.ring("incoming", "")
            compare(findChild(layer, "callName").text, "Unknown caller")
            compare(people.asked.length, 2)
        }

        function test_contacts_are_unavailable() {
            incoming()
            people.waiting[0]([], "The contacts service is unavailable")
            compare(findChild(layer, "callName").text, "+1 555 765 4321")
            layer.contacts = null
            controller.ring("")
            controller.ring("incoming", "222")
            compare(findChild(layer, "callName").text, "222")
            layer.contacts = people
        }

        function test_name_is_only_text() {
            incoming()
            people.answer(0, "<b>Ada</b> <img src='x'>")
            const name = findChild(layer, "callName")
            compare(name.textFormat, Text.PlainText)
            compare(name.text, "<b>Ada</b> <img src='x'>")
        }

        function test_log_has_the_name_and_calls_the_number() {
            layer.locked = true
            incoming()
            people.answer(0, "Ada Lovelace")
            controller.ring("")
            compare(layer.logText, "Missed call · Ada Lovelace")
            tap("callLog")
            compare(controller.log, ["redial +1 555 765 4321"])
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

        function turn() {
            scene.width = 1366
            scene.height = 768
        }

        function area(name) {
            const item = findChild(layer, name)
            verify(item !== null && item.visible, name)
            return item.mapToItem(layer, 0, 0, item.width, item.height)
        }

        function checkApart(names, inside) {
            const outer = area(inside)
            for (let i = 0; i < names.length; ++i) {
                const one = area(names[i])
                verify(one.x >= outer.x && one.y >= outer.y && one.right <= outer.right && one.bottom <= outer.bottom, names[i])
                for (let j = i + 1; j < names.length; ++j) {
                    const other = area(names[j])
                    verify(one.right <= other.x + 0.5 || other.right <= one.x + 0.5
                           || one.bottom <= other.y + 0.5 || other.bottom <= one.y + 0.5, names[i] + " and " + names[j])
                }
            }
        }

        function test_text_keeps_its_size_sideways() {
            const upright = layer.unit
            turn()
            fuzzyCompare(layer.unit, upright, 0.01)
        }

        function test_nothing_overlaps_sideways() {
            turn()
            incoming()
            checkApart(["callName", "callIncomingStatus", "callAnswer", "callDecline", "callIncomingMinimise"], "callCard")
            controller.ring("calling", "+1 555 765 4321")
            checkApart(["callName", "callStatus", "callMute", "callKeypad", "callSpeaker", "callEnd", "callMinimise"], "callCard")
            controller.ring("active")
            checkApart(["callName", "callTimer", "callMute", "callKeypad", "callSpeaker", "callEnd", "callMinimise"], "callCard")
            tap("callKeypad")
            tryCompare(findChild(layer, "callCard"), "height", 270)
            checkApart(["callName", "callTyped", "callHidePad", "callPadEnd", "callKey_1", "callKey_3", "callKey_5", "callKey_*", "callKey_#"], "callCard")
            controller.ring("")
            compare(layer.phase, "ended")
            compare(findChild(layer, "callEnded").text, "Call ended · 00:00")
        }

        function test_end_stays_in_place_when_the_call_is_answered_sideways() {
            turn()
            controller.ring("calling", "123")
            compare(findChild(layer, "callKeypad").enabled, false)
            verify(!findChild(layer, "callCancel").visible)
            const before = area("callEnd")
            const end = findChild(layer, "callEnd")
            mousePress(end)
            controller.ring("active")
            compare(area("callEnd"), before)
            mouseRelease(end)
            compare(controller.log, ["end"])
        }

        function test_double_tap_on_answer_does_not_hang_up_sideways() {
            controller.audioReady = true
            turn()
            incoming()
            waitForRendering(layer)
            const answer = area("callAnswer")
            for (const down of [0.2, 0.5, 0.8])
                mouseClick(layer, answer.x + answer.width * 0.7, answer.y + answer.height * down)
            compare(controller.log, ["answer"])
            compare(layer.pad, false)
            wait(600)
            tap("callEnd")
            compare(controller.log, ["answer", "end"])
            controller.audioReady = false
        }

        function test_small_card_sideways() {
            turn()
            incoming()
            tap("callIncomingMinimise")
            checkApart(["callExpand", "callMiniStatus", "callMiniAnswer", "callMiniHang"], "callMini")
            const small = area("callMini")
            verify(small.height < scene.height / 4 && small.bottom <= scene.height)
            tap("callMiniAnswer")
            verify(layer.minimised)
            tap("callExpand")
            verify(layer.covering)
            tryCompare(findChild(layer, "callSettle"), "enabled", false)
            tap("callMinimise")
            tap("callMiniHang")
            verify(!layer.present)
        }

        function test_turning_during_a_call() {
            controller.ring("active", "123")
            tap("callKeypad")
            tap("callKey_5")
            turn()
            tryCompare(findChild(layer, "callCard"), "height", 270)
            tap("callKey_6")
            compare(findChild(layer, "callTyped").text, "56")
            scene.width = 768
            scene.height = 1366
            tryCompare(findChild(layer, "callCard"), "height", 504)
            compare(findChild(layer, "callTyped").text, "56")
            tap("callPadEnd")
            compare(controller.log, ["tone 5", "tone 6", "end"])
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
                    tryCompare(card, "height", scene.width > scene.height ? 171 : phase === "active" ? 334 : 284)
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
