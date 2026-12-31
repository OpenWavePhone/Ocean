pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects

FocusScope {
    id: root

    property var controller: null
    property bool locked: false
    property bool screenOff: false
    property Item backdrop: null
    property real safeTop: 70
    property color accent: "#00b2ff"
    property bool reduceMotion: false
    property string fontFamily: "Source Sans Pro"

    property string phase: ""
    property string number: ""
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
    readonly property real unit: Math.min(width / 390, height / 694)
    readonly property string who: number.length > 0 ? number : qsTr("Unknown caller")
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
                minimised = false
                leaving = false
                pad = false
                declined = false
                typed = ""
                seconds = 0
                logText = ""
            }
            number = controller.number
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
        if (controller)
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

    NumberAnimation {
        id: slideIn
        target: root
        property: "slide"
        to: 0
        duration: 460
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.22, 0.8, 0.3, 1, 1, 1]
    }

    NumberAnimation {
        id: slideOut
        target: root
        property: "slide"
        to: 1.25
        duration: 300
        easing.type: Easing.InCubic
        onFinished: root.finish()
    }

    component Caption: Text {
        color: "white"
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
        width: 127
        height: 127
        radius: 15
        color: "#8c706462"
        border.width: 1.5
        border.color: root.accent

        CallGlyph {
            width: 127
            height: 127
            viewWidth: 127
            viewHeight: 127
            line: -1
            stroke: "transparent"
            fill: "#d2d2d2"
            path: root.personPath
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

        Behavior on opacity { NumberAnimation { duration: root.reduceMotion ? 0 : 420 } }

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
        width: 390
        height: 694
        x: (root.width - width * root.unit) / 2
        y: root.height - height * root.unit
        scale: root.unit
        transformOrigin: Item.TopLeft

        Item {
            id: card
            objectName: "callCard"
            visible: root.present && !root.minimised
            x: 14
            y: 683 - height
            width: 362
            height: root.phase === "active" ? (root.pad ? 504 : 334) : 284
            transform: Translate { y: root.slide * card.height }

            Behavior on height { NumberAnimation { duration: root.reduceMotion ? 0 : 260; easing.type: Easing.InOutQuad } }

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
                width: 356

                Repeater {
                    model: [0, 550]

                    Rectangle {
                        id: ripple
                        required property int modelData
                        x: 114.5
                        y: 17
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

                Avatar { x: 114.5; y: 17 }

                Caption {
                    objectName: "callName"
                    visible: !root.pad
                    y: root.dialling ? 150 : 149
                    width: 356
                    height: 31
                    text: root.who
                    font.pixelSize: 26
                }

                MinimiseButton {
                    objectName: "callMinimise"
                    visible: root.phase === "calling" || root.phase === "active" && !root.pad
                    x: 308
                    y: 4
                }

                Item {
                    visible: root.phase === "calling"

                    Caption {
                        objectName: "callStatus"
                        y: 185
                        width: 356
                        height: 22
                        text: qsTr("Calling…")
                        font.pixelSize: 17
                        font.weight: Font.Light
                    }

                    EndPill {
                        objectName: "callCancel"
                        x: 93
                        y: 220
                        onClicked: root.hang()
                    }
                }

                Item {
                    visible: root.phase === "incoming"

                    Press {
                        objectName: "callAnswer"
                        x: 101
                        y: 183
                        width: 76
                        height: 49
                        onClicked: root.answer()

                        CallGlyph {
                            x: 24.5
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
                            width: parent.width
                            text: qsTr("answer")
                            font.pixelSize: 18
                            font.weight: Font.ExtraLight
                        }
                    }

                    Press {
                        objectName: "callDecline"
                        x: 180
                        y: 183
                        width: 76
                        height: 49
                        onClicked: root.hang()

                        CallGlyph {
                            x: 21
                            y: 7
                            width: 34
                            height: 14
                            viewWidth: 34
                            viewHeight: 14
                            line: 1.2
                            path: root.hangUpPath
                        }

                        Caption {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            text: qsTr("decline")
                            font.pixelSize: 17
                            font.weight: Font.ExtraLight
                        }
                    }

                    MinimiseButton {
                        objectName: "callIncomingMinimise"
                        x: 118
                        y: 233
                        width: 120
                    }
                }

                Item {
                    visible: root.phase === "active" && !root.pad

                    Caption {
                        objectName: "callTimer"
                        y: 181
                        width: 356
                        height: 22
                        text: root.clock
                        font.pixelSize: 18
                        font.weight: Font.Light
                    }

                    Press {
                        id: muteButton
                        objectName: "callMute"
                        readonly property bool ready: !!root.controller && root.controller.audioReady === true
                        readonly property bool muted: ready && root.controller.muted === true
                        x: 37
                        y: 208
                        width: 86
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
                        x: 135
                        y: 208
                        width: 86
                        height: 56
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
                        x: 233
                        y: 208
                        width: 86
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
                        x: 93
                        y: 272
                        onClicked: root.hang()
                    }
                }

                Item {
                    visible: root.phase === "active" && root.pad

                    Caption {
                        objectName: "callTyped"
                        y: 148
                        width: 356
                        height: 32
                        text: root.typed.length > 0 ? root.typed : root.who
                        elide: Text.ElideLeft
                        font.pixelSize: 28
                        font.weight: Font.Light
                    }

                    Caption {
                        y: 181
                        width: 356
                        height: 20
                        text: root.clock
                        font.pixelSize: 16
                        font.weight: Font.Light
                    }

                    Grid {
                        x: 22
                        y: 207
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
                        x: 22
                        y: 441
                        width: 150
                        height: 48
                        onClicked: root.pad = false

                        Caption {
                            anchors.fill: parent
                            text: qsTr("hide keypad")
                            font.pixelSize: 18
                            font.weight: Font.Light
                        }
                    }

                    Press {
                        objectName: "callPadEnd"
                        x: 184
                        y: 441
                        width: 150
                        height: 48
                        onClicked: root.hang()

                        Rectangle {
                            anchors.fill: parent
                            radius: height / 2
                            color: "transparent"
                            border.width: 1
                            border.color: "white"
                        }

                        Caption {
                            anchors.fill: parent
                            text: qsTr("end")
                            font.pixelSize: 18
                            font.weight: Font.Light
                        }
                    }
                }

                Column {
                    visible: root.phase === "ended"
                    y: 182
                    width: 356
                    spacing: 4

                    Caption {
                        objectName: "callEnded"
                        width: parent.width
                        text: qsTr("Call ended")
                        font.pixelSize: 20
                        font.weight: Font.Light
                    }

                    Caption {
                        width: parent.width
                        text: root.clock
                        font.pixelSize: 18
                        font.weight: Font.Light
                    }
                }
            }
        }

        Item {
            id: mini
            objectName: "callMini"
            visible: root.present && root.minimised
            x: 14
            y: 536
            width: 362
            height: 147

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
                width: 127
                height: 127
                onClicked: root.expand()

                Avatar {}
            }

            MouseArea {
                x: 147
                y: 10
                width: 205
                height: 60
                onClicked: root.expand()
            }

            Caption {
                x: 147
                y: 22
                width: 205
                text: root.who
                font.pixelSize: 19
            }

            Caption {
                objectName: "callMiniStatus"
                x: 147
                y: 49
                width: 205
                text: root.phase === "incoming" ? qsTr("Incoming call")
                    : root.phase === "calling" ? qsTr("Calling…") : root.clock
                font.pixelSize: 15
                font.weight: Font.Light
            }

            Row {
                x: 147 + (205 - width) / 2
                y: 81
                spacing: 18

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
