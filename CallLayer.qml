pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import OpenWave.Controls 1.0

FocusScope {
    id: root

    property var controller: null
    // The phone's contacts, which know whose number it is
    property var contacts: null
    property bool locked: false
    property bool screenOff: false
    property Item backdrop: null
    property real safeTop: 70
    property color accent: "#00b2ff"
    property bool reduceMotion: false
    property string fontFamily: "Source Sans Pro"

    property string phase: ""
    property string number: ""
    // Empty as long as nobody is known to have the number
    property string name: ""
    property url photo
    property int question: 0
    property bool minimised: false
    property bool leaving: false
    property bool pad: false
    property bool declined: false
    property string typed: ""
    property int seconds: 0
    property string logText: ""
    property string logNumber: ""
    property real slide: 0

    readonly property bool present: phase !== ""
    readonly property Item miniItem: mini
    readonly property bool covering: present && !minimised && !leaving
    readonly property bool dialling: phase === "incoming" || phase === "calling"
    readonly property bool sideways: width > height
    readonly property real unit: Math.min(Math.min(width, height) / 390, Math.max(width, height) / 694)
    readonly property string who: name || number || qsTr("Unknown caller")
    readonly property string clock: pad2(Math.floor(seconds / 60)) + ":" + pad2(seconds % 60)

    signal arrived()

    readonly property string handsetPath: "M22 16.92v3a2 2 0 0 1-2.18 2 19.79 19.79 0 0 1-8.63-3.07 19.5 19.5 0 0 1-6-6 19.79 19.79 0 0 1-3.07-8.67A2 2 0 0 1 4.11 2h3a2 2 0 0 1 2 1.72 12.84 12.84 0 0 0 .7 2.81 2 2 0 0 1-.45 2.11L8.09 9.91a16 16 0 0 0 6 6l1.27-1.27a2 2 0 0 1 2.11-.45 12.84 12.84 0 0 0 2.81.7A2 2 0 0 1 22 16.92z"
    readonly property string hangUpPath: "M2 7.5C10-.8 24-.8 32 7.5V9.5L28.5 13L23.5 9.8V6.4C19.3 5 14.7 5 10.5 6.4V9.8L5.5 13L2 9.5Z"
    readonly property string downPath: "M1 1.5L9 8.5L17 1.5"
    readonly property string personPath: "M15 127C18 112 21 93 24 86L51 72L53 68L50 61L47 59L44.5 49L45 47L44 38V31L47 26L54.5 19L65 17L72 19L78 23L84 33L82.5 43L84 44.5L81.5 55L79 59L77 61L76 66L77 70L102 81L108 89L111.5 127Z"

    visible: !screenOff && (present || (locked && logText.length > 0))
    enabled: visible

    function pad2(value) {
        return String(value).padStart(2, "0")
    }

    function sync() {
        if (!controller)
            return
        const next = controller.state
        if (next !== "") {
            const fresh = !present || phase === "ended" || leaving
            if (fresh) {
                endTimer.stop()
                slideOut.stop()
                settle.stop()
                minimised = false
                leaving = false
                pad = false
                declined = false
                typed = ""
                seconds = 0
                logText = ""
            }
            if (fresh || number !== controller.number) {
                number = controller.number
                recognise()
            }
            phase = next
            if (next === "active")
                seconds = controller.seconds
            else
                pad = false
            if (fresh) {
                enter()
                if (next === "incoming")
                    arrived()
            }
        } else if (present && phase !== "ended" && !leaving) {
            drop()
        }
    }

    // The call doesn't wait for the answer.
    function recognise() {
        const asked = ++question
        name = ""
        photo = ""
        if (!contacts || !number)
            return
        contacts.match([number], (found, error) => {
            if (asked !== question || error || !found[0] || !found[0].name)
                return
            name = found[0].name
            photo = found[0].photo
        })
    }

    function drop() {
        const text = phase === "incoming" ? (declined ? qsTr("Declined call") : qsTr("Missed call"))
            : phase === "calling" ? qsTr("Cancelled call")
            : qsTr("Call ended") + " · " + clock
        logNumber = number
        logText = locked ? text + " · " + who : ""
        if (minimised) {
            finish()
        } else if (phase === "active") {
            phase = "ended"
            pad = false
            endTimer.restart()
        } else {
            leave()
        }
    }

    function enter() {
        slideOut.stop()
        if (reduceMotion) {
            slide = 0
            return
        }
        slide = 1.15
        slideIn.restart()
    }

    function leave() {
        leaving = true
        slideIn.stop()
        if (reduceMotion)
            finish()
        else
            slideOut.restart()
    }

    function finish() {
        phase = ""
        leaving = false
        minimised = false
    }

    function minimise() {
        if (!covering || phase === "ended")
            return
        pad = false
        minimised = true
    }

    function expand() {
        if (!present || !minimised)
            return
        minimised = false
        enter()
    }

    function answer() {
        if (!controller)
            return
        if (sideways)
            settle.restart()
        controller.answer()
    }

    function hang() {
        if (leaving || !controller)
            return
        declined = phase === "incoming"
        controller.hangUp()
    }

    function press(key) {
        typed = (typed + key).slice(-18)
        if (controller)
            controller.sendTone(key)
    }

    function callBack() {
        const target = logNumber
        logText = ""
        if (controller && target.length > 0)
            controller.redial(target)
    }

    onControllerChanged: sync()
    onLockedChanged: if (!locked) logText = ""
    Component.onCompleted: sync()

    Connections {
        target: root.controller
        function onCallChanged() { root.sync() }
        function onSecondsChanged() {
            if (root.phase === "active")
                root.seconds = root.controller.seconds
        }
    }

    Timer {
        id: endTimer
        interval: 1300
        onTriggered: root.leave()
    }

    // Sideways, other buttons take the place of "answer". A double tap must not press them.
    Timer {
        id: settle
        interval: 500
    }

    NumberAnimation {
        id: slideIn
        target: root
        property: "slide"
        to: 0
        duration: 460
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.22, 0.8, 0.3, 1, 1, 1]
    }

    WRMove { id: slideOut; target: root; property: "slide"; to: 1.25; onFinished: root.finish(); slow: true; leaving: true }

    component Caption: Text {
        color: "white"
        // Names are only text, whatever is in them.
        textFormat: Text.PlainText
        font.family: root.fontFamily
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    component Press: MouseArea {
        opacity: pressed ? 0.6 : 1
        cursorShape: Qt.PointingHandCursor
    }

    component EndPill: Press {
        id: pill
        width: 170
        height: 46

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: "transparent"
            border.width: 1
            border.color: "white"
        }

        Row {
            anchors.centerIn: parent
            spacing: 10

            CallGlyph {
                anchors.verticalCenter: parent.verticalCenter
                width: 30
                height: 13
                viewWidth: 34
                viewHeight: 14
                line: 1.5
                path: root.hangUpPath
            }

            Caption {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("end")
                font.pixelSize: 18
                font.weight: Font.Light
            }
        }
    }

    component MinimiseButton: Press {
        width: 44
        height: 44
        onClicked: root.minimise()

        CallGlyph {
            anchors.centerIn: parent
            width: 20
            height: 11
            viewWidth: 18
            viewHeight: 10
            line: 1.6
            path: root.downPath
        }
    }

    component Avatar: Rectangle {
        id: portrait
        property real size: 127
        width: size
        height: size
        radius: 15 * size / 127
        color: "#8c706462"
        border.width: 1.5
        border.color: root.accent

        CallGlyph {
            width: portrait.size
            height: portrait.size
            viewWidth: 127
            viewHeight: 127
            line: -1
            stroke: "transparent"
            fill: "#d2d2d2"
            path: root.personPath
            visible: !face.visible
        }

        Rectangle {
            id: outline
            anchors.fill: parent
            radius: portrait.radius
            visible: false
            layer.enabled: true
        }

        Image {
            id: face
            objectName: "callPhoto"
            anchors.fill: parent
            source: root.photo
            // One size for both places, so that the photo is only loaded once
            sourceSize: Qt.size(Math.ceil(127 * root.unit), Math.ceil(127 * root.unit))
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: status === Image.Ready
            layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software && visible
            layer.smooth: true
            layer.textureSize: sourceSize
            layer.effect: MultiEffect { maskEnabled: true; maskSource: outline }
        }

        Rectangle {
            anchors.fill: parent
            radius: portrait.radius
            color: "transparent"
            border.width: portrait.border.width
            border.color: portrait.border.color
            visible: face.visible
        }
    }

    component Glow: Item {
        Repeater {
            model: 8

            Rectangle {
                required property int index
                x: -2 * (index + 1)
                y: x
                width: parent.width - 2 * x
                height: parent.height - 2 * y
                radius: 12 - x
                color: "transparent"
                border.width: 2
                border.color: Qt.rgba(root.accent.r, root.accent.g, root.accent.b,
                                      0.36 * Math.pow(1 - index / 8, 2))
            }
        }
    }

    Item {
        id: shade
        anchors.fill: parent
        anchors.topMargin: root.safeTop
        visible: !root.locked && root.backdrop !== null && opacity > 0
        opacity: root.covering ? 1 : 0

        Behavior on opacity { WRFade { slow: true; reduceMotion: root.reduceMotion } }

        ShaderEffectSource {
            id: shadeSource
            anchors.fill: parent
            sourceItem: shade.visible ? root.backdrop : null
            sourceRect: {
                const origin = root.backdrop ? root.mapToItem(root.backdrop, 0, root.safeTop) : Qt.point(0, 0)
                return Qt.rect(origin.x, origin.y, width, height)
            }
            visible: false
        }

        MultiEffect {
            anchors.fill: parent
            source: shadeSource
            blurEnabled: true
            blur: 1
            blurMax: Math.max(8, Math.round(16 * root.unit))
            autoPaddingEnabled: false
        }

        Rectangle {
            anchors.fill: parent
            color: "#850e1624"
        }
    }

    MouseArea {
        objectName: "callShield"
        anchors.fill: parent
        enabled: root.covering
        preventStealing: true
        acceptedButtons: Qt.AllButtons
        property real startY: 0
        onPressed: mouse => startY = mouse.y
        onReleased: mouse => {
            if (mouse.y - startY > 50 * root.unit && !root.pad)
                root.minimise()
        }
        onWheel: wheel => wheel.accepted = true
    }

    Item {
        id: stage
        width: root.sideways ? 694 : 390
        height: root.sideways ? 390 : 694
        x: (root.width - width * root.unit) / 2
        y: root.height - height * root.unit
        scale: root.unit
        transformOrigin: Item.TopLeft

        Item {
            id: card
            objectName: "callCard"
            visible: root.present && !root.minimised
            x: 14
            y: stage.height - 11 - height
            width: stage.width - 28
            height: root.sideways ? (root.pad ? 270 : 171)
                : root.phase === "active" ? (root.pad ? 504 : 334) : 284
            transform: Translate { y: root.slide * card.height }

            Behavior on height { WRMove { reduceMotion: root.reduceMotion } }

            MouseArea {
                anchors.fill: parent
                property real startY: 0
                onPressed: mouse => startY = mouse.y
                onReleased: mouse => {
                    if (mouse.y - startY > 50 && !root.pad)
                        root.minimise()
                }
            }

            Glow { anchors.fill: parent }

            Glow {
                anchors.fill: parent
                visible: root.dialling && !root.reduceMotion

                SequentialAnimation on opacity {
                    running: card.visible && root.dialling && !root.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 0.05; to: 1; duration: 1000; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1; to: 0.05; duration: 1000; easing.type: Easing.InOutSine }
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: 12
                color: root.locked ? "#2496a5aa" : "#c71e2c3e"
                border.width: 3
                border.color: root.accent

                Repeater {
                    model: 8

                    Rectangle {
                        required property int index
                        anchors.fill: parent
                        anchors.margins: 3 + 3 * index
                        radius: Math.max(2, 10 - index)
                        color: "transparent"
                        border.width: 3
                        border.color: Qt.rgba(root.accent.r, root.accent.g, root.accent.b,
                                              0.34 * Math.pow(1 - index / 8, 2))
                    }
                }
            }

            Item {
                x: 3
                y: 3
                width: card.width - 6

                Repeater {
                    model: [0, 550]

                    Rectangle {
                        id: ripple
                        required property int modelData
                        x: avatar.x
                        y: avatar.y
                        width: 127
                        height: 127
                        radius: 15
                        color: "transparent"
                        border.width: 1.5
                        border.color: root.accent
                        visible: root.dialling && !root.reduceMotion
                        opacity: 0

                        SequentialAnimation {
                            running: card.visible && ripple.visible
                            PauseAnimation { duration: ripple.modelData }
                            SequentialAnimation {
                                loops: Animation.Infinite
                                ParallelAnimation {
                                    NumberAnimation { target: ripple; property: "scale"; from: 1; to: 1.3; duration: 1400; easing.type: Easing.OutCubic }
                                    NumberAnimation { target: ripple; property: "opacity"; from: 0.85; to: 0; duration: 1400; easing.type: Easing.OutCubic }
                                }
                                PauseAnimation { duration: 600 }
                            }
                        }
                    }
                }

                Avatar {
                    id: avatar
                    x: root.sideways ? 19 : 114.5
                    y: root.sideways ? 19 : 17
                    size: root.sideways && root.pad ? 72 : 127
                }

                Caption {
                    objectName: "callName"
                    visible: !root.pad || root.sideways
                    x: root.sideways ? (root.pad ? 105 : 162) : 0
                    y: root.sideways ? (root.pad ? 29 : 54) : root.dialling ? 150 : 149
                    width: root.sideways ? (root.pad ? 208 : 202) : 356
                    height: root.sideways && root.pad ? 27 : 31
                    horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                    text: root.who
                    font.pixelSize: root.sideways && root.pad ? 22 : 26
                    // A long number or name gets a little smaller rather than losing its end.
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 16
                }

                MinimiseButton {
                    objectName: "callMinimise"
                    visible: root.phase === "calling" || root.phase === "active" && !root.pad
                    x: root.sideways ? 611 : 308
                    y: root.sideways ? 5 : 4
                }

                Item {
                    visible: root.phase === "calling"

                    Caption {
                        objectName: "callStatus"
                        x: root.sideways ? 162 : 0
                        y: root.sideways ? 88 : 185
                        width: root.sideways ? 202 : 356
                        height: 22
                        horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                        text: qsTr("Calling…")
                        font.pixelSize: root.sideways ? 18 : 17
                        font.weight: Font.Light
                    }

                    EndPill {
                        objectName: "callCancel"
                        visible: !root.sideways
                        x: 93
                        y: 220
                        onClicked: root.hang()
                    }
                }

                Item {
                    visible: root.phase === "incoming"

                    Caption {
                        objectName: "callIncomingStatus"
                        visible: root.sideways
                        x: 162
                        y: 88
                        width: 202
                        height: 22
                        horizontalAlignment: Text.AlignLeft
                        text: qsTr("Incoming call")
                        font.pixelSize: 18
                        font.weight: Font.Light
                    }

                    Press {
                        objectName: "callAnswer"
                        x: root.sideways ? 384 : 101
                        y: root.sideways ? 40 : 183
                        width: root.sideways ? 104 : 76
                        height: root.sideways ? 84 : 49
                        onClicked: root.answer()

                        CallGlyph {
                            x: (parent.width - width) / 2
                            y: root.sideways ? 13 : 0
                            width: 27
                            height: 27
                            line: 1.1
                            path: root.handsetPath

                            SequentialAnimation on rotation {
                                running: card.visible && root.phase === "incoming" && !root.reduceMotion
                                loops: Animation.Infinite
                                NumberAnimation { to: -17; duration: 120 }
                                NumberAnimation { to: 17; duration: 120 }
                                NumberAnimation { to: -13; duration: 120 }
                                NumberAnimation { to: 13; duration: 120 }
                                NumberAnimation { to: -6; duration: 120 }
                                NumberAnimation { to: 0; duration: 120 }
                                PauseAnimation { duration: 1280 }
                            }
                        }

                        Caption {
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: root.sideways ? 13 : 0
                            width: parent.width
                            text: qsTr("answer")
                            font.pixelSize: 18
                            font.weight: Font.ExtraLight
                        }
                    }

                    Press {
                        objectName: "callDecline"
                        x: root.sideways ? 500 : 180
                        y: root.sideways ? 40 : 183
                        width: root.sideways ? 104 : 76
                        height: root.sideways ? 84 : 49
                        onClicked: root.hang()

                        CallGlyph {
                            x: (parent.width - width) / 2
                            y: root.sideways ? 20 : 7
                            width: 34
                            height: 14
                            viewWidth: 34
                            viewHeight: 14
                            line: 1.2
                            path: root.hangUpPath
                        }

                        Caption {
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: root.sideways ? 13 : 0
                            width: parent.width
                            text: qsTr("decline")
                            font.pixelSize: root.sideways ? 18 : 17
                            font.weight: Font.ExtraLight
                        }
                    }

                    MinimiseButton {
                        objectName: "callIncomingMinimise"
                        x: root.sideways ? 611 : 118
                        y: root.sideways ? 5 : 233
                        width: root.sideways ? 44 : 120
                    }
                }

                Item {
                    // Sideways, the buttons are there while the phone still rings, so that "end" doesn't move.
                    visible: root.phase === "active" && !root.pad || root.sideways && root.phase === "calling"

                    Caption {
                        objectName: "callTimer"
                        visible: root.phase === "active"
                        x: root.sideways ? 162 : 0
                        y: root.sideways ? 88 : 181
                        width: root.sideways ? 202 : 356
                        height: 22
                        horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                        text: root.clock
                        font.pixelSize: 18
                        font.weight: Font.Light
                    }

                    Press {
                        id: muteButton
                        objectName: "callMute"
                        readonly property bool ready: !!root.controller && root.controller.audioReady === true
                        readonly property bool muted: ready && root.controller.muted === true
                        x: root.sideways ? 380 : 37
                        y: root.sideways ? 27 : 208
                        width: root.sideways ? 76 : 86
                        height: 56
                        enabled: ready && root.phase === "active"
                        opacity: !ready ? 0.35 : pressed ? 0.6 : (root.phase === "active" ? 1 : 0.5)
                        onClicked: root.controller.toggleMute()

                        Column {
                            y: 8
                            width: parent.width
                            spacing: 3

                            CallGlyph {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 23
                                height: 23
                                stroke: muteButton.muted ? root.accent : "white"
                                path: "M12 3a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3zM5 11a7 7 0 0 0 14 0M12 18v3"
                            }

                            Caption {
                                width: parent.width
                                text: muteButton.muted ? qsTr("muted") : qsTr("mute")
                                color: muteButton.muted ? root.accent : "white"
                                font.pixelSize: 14
                                font.weight: Font.Light
                            }
                        }
                    }

                    Press {
                        objectName: "callKeypad"
                        x: root.sideways ? 456 : 135
                        y: root.sideways ? 27 : 208
                        width: root.sideways ? 76 : 86
                        height: 56
                        enabled: root.phase === "active"
                        opacity: pressed ? 0.6 : (root.phase === "active" ? 1 : 0.5)
                        onClicked: {
                            root.typed = ""
                            root.pad = true
                        }

                        Column {
                            y: 8
                            width: parent.width
                            spacing: 3

                            Grid {
                                anchors.horizontalCenter: parent.horizontalCenter
                                columns: 3
                                spacing: 2.3
                                topPadding: 1.6
                                bottomPadding: 2.5

                                Repeater {
                                    model: 9

                                    Rectangle {
                                        width: 3.6
                                        height: 3.6
                                        radius: 1.8
                                        color: "white"
                                    }
                                }
                            }

                            Caption {
                                width: parent.width
                                text: qsTr("keypad")
                                font.pixelSize: 14
                                font.weight: Font.Light
                            }
                        }
                    }

                    Press {
                        id: speakerButton
                        objectName: "callSpeaker"
                        readonly property bool ready: !!root.controller && root.controller.speakerReady === true
                        readonly property bool on: ready && root.controller.speaker === true
                        x: root.sideways ? 532 : 233
                        y: root.sideways ? 27 : 208
                        width: root.sideways ? 76 : 86
                        height: 56
                        enabled: ready && root.phase === "active"
                        opacity: !ready ? 0.35 : pressed ? 0.6 : (root.phase === "active" ? 1 : 0.5)
                        onClicked: root.controller.toggleSpeaker()

                        Column {
                            y: 8
                            width: parent.width
                            spacing: 3

                            CallGlyph {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 23
                                height: 23
                                stroke: speakerButton.on ? root.accent : "white"
                                path: "M11 5L6 9H3v6h3l5 4zM15.5 8.5a5 5 0 0 1 0 7M18.5 5.5a9 9 0 0 1 0 13"
                            }

                            Caption {
                                width: parent.width
                                text: qsTr("speaker")
                                color: speakerButton.on ? root.accent : "white"
                                font.pixelSize: 14
                                font.weight: Font.Light
                            }
                        }
                    }

                    EndPill {
                        objectName: "callEnd"
                        x: root.sideways ? 409 : 93
                        y: root.sideways ? 91 : 272
                        onClicked: root.hang()
                    }
                }

                Item {
                    visible: root.phase === "active" && root.pad

                    Caption {
                        objectName: "callTyped"
                        x: root.sideways ? 19 : 0
                        y: root.sideways ? 125 : 148
                        width: root.sideways ? 294 : 356
                        height: root.sideways ? 38 : 32
                        horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                        text: root.typed.length > 0 || root.sideways ? root.typed : root.who
                        elide: Text.ElideLeft
                        font.pixelSize: root.sideways ? 30 : 28
                        font.weight: Font.Light

                        Rectangle {
                            visible: root.sideways
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: 1
                            color: "#66ffffff"
                        }
                    }

                    Caption {
                        x: root.sideways ? 105 : 0
                        y: root.sideways ? 59 : 181
                        width: root.sideways ? 208 : 356
                        height: 20
                        horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                        text: root.clock
                        font.pixelSize: root.sideways ? 17 : 16
                        font.weight: Font.Light
                    }

                    Grid {
                        x: root.sideways ? 329 : 22
                        y: root.sideways ? 19 : 207
                        columns: 3
                        spacing: 6

                        Repeater {
                            model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#"]

                            Press {
                                id: key
                                required property string modelData
                                objectName: "callKey_" + modelData
                                width: 100
                                height: 52
                                onClicked: root.press(modelData)

                                Rectangle {
                                    anchors.fill: parent
                                    radius: 8
                                    color: "#3d8faac0"
                                }

                                Caption {
                                    anchors.fill: parent
                                    text: key.modelData
                                    font.pixelSize: 28
                                    font.weight: Font.Light
                                }
                            }
                        }
                    }

                    Press {
                        objectName: "callHidePad"
                        x: root.sideways ? 19 : 22
                        y: root.sideways ? 199 : 441
                        width: root.sideways ? 120 : 150
                        height: root.sideways ? 46 : 48
                        onClicked: root.pad = false

                        Caption {
                            anchors.fill: parent
                            horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                            text: qsTr("hide keypad")
                            font.pixelSize: 18
                            font.weight: Font.Light
                        }
                    }

                    Press {
                        objectName: "callPadEnd"
                        x: root.sideways ? 183 : 184
                        y: root.sideways ? 199 : 441
                        width: root.sideways ? 130 : 150
                        height: root.sideways ? 46 : 48
                        onClicked: root.hang()

                        Rectangle {
                            anchors.fill: parent
                            radius: height / 2
                            color: "transparent"
                            border.width: 1
                            border.color: "white"
                        }

                        Row {
                            anchors.centerIn: parent
                            spacing: 10

                            CallGlyph {
                                visible: root.sideways
                                anchors.verticalCenter: parent.verticalCenter
                                width: 30
                                height: 13
                                viewWidth: 34
                                viewHeight: 14
                                line: 1.5
                                path: root.hangUpPath
                            }

                            Caption {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("end")
                                font.pixelSize: 18
                                font.weight: Font.Light
                            }
                        }
                    }
                }

                Column {
                    visible: root.phase === "ended"
                    x: root.sideways ? 162 : 0
                    y: root.sideways ? 88 : 182
                    width: root.sideways ? 202 : 356
                    spacing: 4

                    Caption {
                        objectName: "callEnded"
                        width: parent.width
                        horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                        text: root.sideways ? qsTr("Call ended") + " · " + root.clock : qsTr("Call ended")
                        font.pixelSize: root.sideways ? 18 : 20
                        font.weight: Font.Light
                    }

                    Caption {
                        visible: !root.sideways
                        width: parent.width
                        text: root.clock
                        font.pixelSize: 18
                        font.weight: Font.Light
                    }
                }
            }

            MouseArea {
                objectName: "callSettle"
                anchors.fill: parent
                enabled: settle.running
            }
        }

        Item {
            id: mini
            objectName: "callMini"
            readonly property real textWidth: root.sideways ? (root.phase === "incoming" ? 141 : 201) : 205
            visible: root.present && root.minimised
            x: root.sideways ? 166 : 14
            y: stage.height - 11 - height
            width: 362
            height: root.sideways ? 84 : 147

            MouseArea {
                anchors.fill: parent
                enabled: !root.locked
            }

            Glow { anchors.fill: parent }

            Rectangle {
                anchors.fill: parent
                radius: 12
                color: "#e60e1e30"
                border.width: 3
                border.color: root.accent
            }

            Press {
                objectName: "callExpand"
                x: 10
                y: 10
                width: root.sideways ? 64 : 127
                height: width
                onClicked: root.expand()

                Avatar { size: parent.width }
            }

            MouseArea {
                x: root.sideways ? 74 : 147
                y: root.sideways ? 0 : 10
                width: root.sideways ? mini.textWidth + 18 : 205
                height: root.sideways ? parent.height : 60
                onClicked: root.expand()
            }

            Caption {
                objectName: "callMiniName"
                x: root.sideways ? 86 : 147
                y: root.sideways ? 18 : 22
                width: mini.textWidth
                horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                text: root.who
                font.pixelSize: 19
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 12
            }

            Caption {
                objectName: "callMiniStatus"
                x: root.sideways ? 86 : 147
                y: root.sideways ? 45 : 49
                width: mini.textWidth
                horizontalAlignment: root.sideways ? Text.AlignLeft : Text.AlignHCenter
                text: root.phase === "incoming" ? qsTr("Incoming call")
                    : root.phase === "calling" ? qsTr("Calling…") : root.clock
                font.pixelSize: 15
                font.weight: Font.Light
            }

            Row {
                x: root.sideways ? 347 - width : 147 + (205 - width) / 2
                y: root.sideways ? 18 : 81
                spacing: root.sideways ? 12 : 18

                Press {
                    objectName: "callMiniAnswer"
                    visible: root.phase === "incoming"
                    width: 48
                    height: 48
                    onClicked: root.answer()

                    Rectangle {
                        anchors.fill: parent
                        radius: 24
                        color: "transparent"
                        border.width: 1
                        border.color: "white"
                    }

                    CallGlyph {
                        anchors.centerIn: parent
                        width: 24
                        height: 24
                        line: 1.3
                        path: root.handsetPath
                    }
                }

                Press {
                    objectName: "callMiniHang"
                    width: 48
                    height: 48
                    onClicked: root.hang()

                    Rectangle {
                        anchors.fill: parent
                        radius: 24
                        color: "transparent"
                        border.width: 1
                        border.color: "white"
                    }

                    CallGlyph {
                        anchors.centerIn: parent
                        width: 30
                        height: 13
                        viewWidth: 34
                        viewHeight: 14
                        line: 1.5
                        path: root.hangUpPath
                    }
                }
            }
        }
    }

    Press {
        objectName: "callLog"
        visible: root.locked && !root.present && root.logText.length > 0
        y: 306 * root.unit
        width: root.width / root.unit
        height: 92
        scale: root.unit
        transformOrigin: Item.TopLeft
        onClicked: root.callBack()

        Rectangle {
            anchors.fill: parent
            color: "#b8060e18"
        }

        Column {
            x: 30
            y: 8
            width: parent.width - 60

            Item {
                width: parent.width
                height: 29

                Caption {
                    anchors.left: parent.left
                    text: qsTr("Phone")
                    font.pixelSize: 23
                    font.weight: Font.Light
                }

                Caption {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    text: qsTr("now")
                    font.pixelSize: 15
                    font.weight: Font.Light
                }
            }

            Caption {
                objectName: "callLogText"
                width: parent.width
                horizontalAlignment: Text.AlignLeft
                text: root.logText
                color: "#d5e0e9"
                font.pixelSize: 16
                font.weight: Font.Light
            }

            Caption {
                visible: root.logNumber.length > 0
                text: qsTr("Tap to call back")
                color: "#9fd4ff"
                font.pixelSize: 15
                font.weight: Font.Light
            }
        }

        Rectangle {
            x: 20
            anchors.bottom: parent.bottom
            width: parent.width - 40
            height: 1
            color: "#8cffffff"
        }
    }
}
