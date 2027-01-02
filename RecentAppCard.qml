import QtQuick
import QtQuick.Effects
import OpenWave.Controls 1.0
import OpenWave.Theme 1.0

Item {
    id: card

    required property string appId
    required property string title
    required property url iconSource
    required property bool revealed
    property Item viewportItem: null
    property real renderScale: 1
    property string fontFamily: "Inter"
    property bool reduceMotion: false
    property bool interactionEnabled: true
    property bool armed: false
    property bool terminating: false
    property bool moved: false
    readonly property int holdDuration: 450
    property var cover: ({})
    property color coverAccent: "#4c565c"
    property real pressX: 0
    property real pressY: 0
    property real dragProgress: 0
    property real dismissalTargetX: 0
    signal activated(string appId, var cardItem)
    signal edgeProximity(real strength)
    signal terminationRequested(string appId, var cardItem)
    signal dismissed(string appId)

    objectName: "recentCard_" + appId
    width: 265
    height: 445
    opacity: revealed ? 1 : 0
    readonly property bool pressedDown: gesture.pressed && !armed && !moved && !terminating
    scale: (revealed || reduceMotion ? 1 : 0.94) * (pressedDown ? WRMotion.coverPress : 1)
    transformOrigin: Item.Center
    Behavior on opacity {
        WRFade { quick: true }
    }
    Behavior on scale {
        NumberAnimation {
            duration: card.reduceMotion ? 0 : (card.pressedDown ? WRMotion.pressIn
                : (card.revealed ? WRMotion.pressOut : WRMotion.base))
            easing.type: Easing.OutCubic
        }
    }
    Accessible.role: Accessible.Button
    Accessible.name: "Return to " + title
    Accessible.onPressAction: {
        if (card.interactionEnabled)
            card.activated(card.appId, card)
    }
    Component.onDestruction: card.edgeProximity(0)
    onReduceMotionChanged: {
        if (reduceMotion) {
            pulse.stop()
            visual.scale = 1
        }
    }

    function updateDrag(pointerX) {
        const startX = viewportItem ? mapToItem(viewportItem, 0, 0).x : x
        moved = true
        visual.x = Math.max(-startX, Math.min(0, pointerX - pressX))
        const leftEdge = startX + visual.x
        dragProgress = Math.max(0, Math.min(1, (220 - leftEdge) / 220))
        edgeProximity(dragProgress)
        if (leftEdge <= Math.max(18, startX - width * 0.42) && !terminating) {
            terminating = true
            dragProgress = 1
            edgeProximity(1)
            dismissalTargetX = -startX - width - 48
            // The app begins to end while its card still flies out.
            card.terminationRequested(card.appId, card)
            if (terminating)
                dismissAnimation.start()
        }
    }

    function cancelDismissal() {
        dismissAnimation.stop()
        holdTimer.stop()
        armed = false
        terminating = false
        pulse.stop()
        visual.scale = 1
        dragProgress = 0
        edgeProximity(0)
        returnAnimation.start()
    }

    Timer {
        id: holdTimer
        interval: card.holdDuration
        repeat: false
        onTriggered: {
            if (gesture.pressed && !card.moved && card.interactionEnabled) {
                card.armed = true
                if (!card.reduceMotion) pulse.start()
            }
        }
    }

    WRMove { id: returnAnimation; target: visual; property: "x"; to: 0; reduceMotion: card.reduceMotion }

    WRMove {
        id: dismissAnimation
        target: visual
        property: "x"
        to: card.dismissalTargetX
        leaving: true
        reduceMotion: card.reduceMotion
        onFinished: {
            if (card.terminating)
                card.dismissed(card.appId)
        }
    }

    SequentialAnimation {
        id: pulse
        loops: Animation.Infinite
        NumberAnimation {
            target: visual
            property: "scale"
            from: 1
            to: 1.045
            duration: 390
            easing.type: Easing.InOutSine
        }
        NumberAnimation {
            target: visual
            property: "scale"
            from: 1.045
            to: 1
            duration: 390
            easing.type: Easing.InOutSine
        }
    }

    Item {
        id: visual
        objectName: "recentCardVisual"
        width: card.width
        height: card.height
        transformOrigin: Item.Center

        Rectangle {
            anchors.fill: parent
            anchors.margins: -14
            radius: 12
            color: "#ff3048"
            opacity: card.dragProgress * (0.52 + (visual.scale - 1) * 5)
            visible: opacity > 0
            layer.enabled: visible && !card.reduceMotion
            layer.effect: MultiEffect {
                blurEnabled: true
                blur: 1
                blurMax: 32
            }
        }

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.topMargin: 8
            radius: WRMotion.coverRadius
            color: "#55000000"
        }

        Item {
            id: previewFrame
            anchors.fill: parent
            layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: coverMask
            }

            CoverArt {
                objectName: "coverArt"
                anchors.fill: parent
                title: card.title
                iconSource: card.iconSource
                content: card.cover
                fallbackAccent: card.coverAccent
                renderScale: card.renderScale
                fontFamily: card.fontFamily
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: WRMotion.coverRadius
            color: "transparent"
            border.width: 1
            border.color: "#33ffffff"
        }

        Item {
            id: coverMask
            anchors.fill: parent
            visible: false
            layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
            Rectangle { anchors.fill: parent; radius: WRMotion.coverRadius }
        }
    }

    MouseArea {
        id: gesture
        anchors.fill: parent
        enabled: card.revealed && card.interactionEnabled && !card.terminating
        preventStealing: card.armed
        onPressed: mouse => {
            returnAnimation.stop()
            card.pressX = mouse.x
            card.pressY = mouse.y
            card.moved = false
            holdTimer.restart()
        }
        onPositionChanged: mouse => {
            if (!card.armed) {
                if (Math.abs(mouse.x - card.pressX) > 12
                    || Math.abs(mouse.y - card.pressY) > 12) {
                    card.moved = true
                    holdTimer.stop()
                }
                return
            }
            card.updateDrag(mouse.x)
        }
        onReleased: mouse => {
            holdTimer.stop()
            if (card.armed && !card.terminating)
                card.cancelDismissal()
            else if (!card.moved && !card.terminating)
                card.activated(card.appId, card)
        }
        onCanceled: {
            if (!card.terminating)
                card.cancelDismissal()
        }
    }
}
