import QtQuick
import QtQuick.Effects
import OpenWave.Controls 1.0
import OpenWave.Theme 1.0

FocusScope {
    id: root

    property var controller: null
    property Item wallpaper
    property string timeText: ""
    property string weekdayText: ""
    property string dateText: ""
    property string fontFamily: "Source Sans Pro"
    property bool batteryAvailable: false
    property int batteryPercent: 0
    property bool batteryCharging: false
    property bool screenOff: false
    property color accent: "#00b2ff"
    property url batteryIcon: ""
    property url signalAssetBase: "qrc:/OceanTopbard/assets/TopBar/"
    property bool cellularConnected: false
    property int cellularStrength: 0
    property bool wifiConnected: false
    property int wifiStrength: 0
    property bool ethernetShown: false
    property bool ethernetConnected: false
    property bool mobileDataShown: false
    property bool reduceMotion: false
    property real safeTop: 70
    property real safeBottom: 0
    property real safeLeft: 0
    property real safeRight: 0
    property real revealProgress: 0
    property real unlockReleaseVelocityY: 0
    property bool unlockPending: false
    property bool unlocking: false
    property bool gestureEnabled: false
    property bool covered: false
    property bool hintHidden: false
    property real coverAmount: covered ? 1 : 0
    readonly property real unit: Math.min(width / 390, height / 694)
    readonly property var timeParts: timeText.split(" ")
    readonly property bool charging: batteryAvailable && batteryCharging
    readonly property color ink: screenOff ? "#8f9ca8" : "white"
    readonly property bool revealActive: visible && revealProgress > 0

    signal unlockFlowRequested()

    visible: controller ? controller.locked : true
    enabled: visible
    clip: true

    onCoveredChanged: if (covered) cancelReveal()

    Behavior on coverAmount {
        WRFade { slow: true; reduceMotion: root.reduceMotion }
    }

    component CoverBlur: MultiEffect {
        blurEnabled: true
        blur: root.coverAmount
        blurMax: Math.max(8, Math.round(14 * root.unit))
        autoPaddingEnabled: false
    }

    Item {
        objectName: "lockSheet"
        width: parent.width
        height: parent.height
        y: root.reduceMotion ? 0 : -root.revealProgress * root.height
        opacity: root.reduceMotion ? 1 - root.revealProgress : 1

        Rectangle {
            objectName: "lockBase"
            anchors.fill: parent
            color: "black"
        }

        Image {
            objectName: "lockWallpaper"
            anchors.fill: parent
            source: root.wallpaper ? root.wallpaper.source : ""
            fillMode: root.wallpaper ? root.wallpaper.fillMode : Image.PreserveAspectCrop
            asynchronous: true
            cache: true
            scale: 1 + 0.05 * root.coverAmount
            layer.enabled: root.coverAmount > 0
            layer.effect: CoverBlur {}
        }

        Rectangle {
            objectName: "lockScreenOff"
            anchors.fill: parent
            visible: root.screenOff
            color: "black"
        }

        Item {
            id: lockShading
            objectName: "lockShading"
            anchors.fill: parent
            visible: !root.screenOff

            Rectangle {
                objectName: "lockTopGradient"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: root.height * 0.634
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#9e060e18" }
                    GradientStop { position: 0.59; color: "#75060e18" }
                    GradientStop { position: 1.0; color: "#00060e18" }
                }
            }

            Rectangle {
                objectName: "lockBottomGradient"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: root.height * 0.222
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#00060e18" }
                    GradientStop { position: 1.0; color: "#a8060e18" }
                }
            }
        }

        Item {
            id: lockContent
            anchors.fill: parent

            readonly property real clockShift: root.reduceMotion ? 0 : root.revealProgress * root.height * 0.5

            layer.enabled: root.coverAmount > 0
            layer.effect: CoverBlur {}

            Text {
                id: clockText
                objectName: "lockClock"
                transform: Translate { y: lockContent.clockShift }
                x: root.safeLeft + 30 * root.unit
                y: 187.5 * root.unit - baselineOffset
                text: root.timeParts[0] || ""
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 128 * root.unit
                font.weight: Font.ExtraLight
            }

            Text {
                objectName: "lockPeriod"
                anchors.left: clockText.right
                anchors.leftMargin: 10 * root.unit
                anchors.baseline: clockText.baseline
                transform: Translate { y: lockContent.clockShift }
                visible: !root.screenOff
                text: root.timeParts[1] || ""
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 28 * root.unit
                font.weight: Font.Light
            }

            Rectangle {
                id: rule
                objectName: "lockRule"
                x: root.safeLeft + 20 * root.unit
                y: 216 * root.unit
                width: root.width - root.safeLeft - root.safeRight - 40 * root.unit
                height: Math.max(1, Math.round(root.unit))
                color: root.screenOff ? "#4b5864" : "white"
            }

            Rectangle {
                objectName: "lockChargeBar"
                visible: root.charging && !root.screenOff
                x: rule.x
                y: 214 * root.unit
                width: rule.width * Math.max(0, Math.min(100, root.batteryPercent)) / 100
                height: 5 * root.unit
                color: root.accent
            }

            Text {
                objectName: "lockWeekday"
                x: root.safeLeft + 30 * root.unit
                y: 257.6 * root.unit - baselineOffset
                text: root.weekdayText
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 28 * root.unit
                font.weight: Font.Light
            }

            Text {
                objectName: "lockDate"
                x: root.safeLeft + 30 * root.unit
                y: 282.7 * root.unit - baselineOffset
                text: root.dateText
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 19 * root.unit
                font.weight: Font.Light
            }

            Text {
                objectName: "lockChargePercent"
                visible: root.charging && !root.screenOff
                anchors.right: parent.right
                anchors.rightMargin: root.safeRight + 30 * root.unit
                y: 257.6 * root.unit - baselineOffset
                text: root.batteryPercent + "%"
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 28 * root.unit
                font.weight: Font.Light
            }

            Text {
                objectName: "lockChargeLabel"
                visible: root.charging && !root.screenOff
                anchors.right: parent.right
                anchors.rightMargin: root.safeRight + 30 * root.unit
                y: 282.7 * root.unit - baselineOffset
                text: qsTr("Charging")
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 19 * root.unit
                font.weight: Font.Light
            }

            Column {
                visible: !root.screenOff && !root.hintHidden && opacity > 0
                opacity: 1 - root.coverAmount
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: root.safeBottom + 18 * root.unit
                spacing: 6 * root.unit

                Chevron {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: "white"
                    rotation: 180
                }

                Text {
                    objectName: "lockSwipeHint"
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Swipe up to unlock")
                    color: "white"
                    style: Text.Raised
                    styleColor: "#99000000"
                    font.family: root.fontFamily
                    font.pixelSize: 15 * root.unit
                    font.weight: Font.Light
                }
            }

            Text {
                objectName: "lockScreenOffBattery"
                visible: root.screenOff && root.batteryAvailable
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: root.safeBottom + 30 * root.unit
                text: root.batteryPercent + "%"
                color: root.ink
                font.family: root.fontFamily
                font.pixelSize: 16 * root.unit
                font.weight: Font.Light
            }
        }

        Rectangle {
            objectName: "lockCallScrim"
            anchors.fill: parent
            visible: root.coverAmount > 0 && !root.screenOff
            opacity: root.coverAmount
            color: "#850e1624"
        }

        Item {
            anchors.fill: parent

            Row {
                objectName: "lockStatusIndicators"
                visible: !root.screenOff
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.leftMargin: root.safeLeft + 22
                anchors.right: parent.right
                anchors.rightMargin: root.safeRight + 18
                height: root.safeTop
                spacing: 12

                Image {
                    source: root.batteryIcon
                    width: 54
                    height: 30
                    anchors.verticalCenter: parent.verticalCenter
                    fillMode: Image.PreserveAspectFit
                    layer.enabled: true
                    layer.effect: MultiEffect {
                        colorization: 1
                        colorizationColor: "white"
                    }
                }

                Text {
                    id: callTime
                    objectName: "lockStatusTime"
                    visible: root.coverAmount > 0
                    opacity: root.coverAmount
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.timeText
                    color: "white"
                    font.family: root.fontFamily
                    font.pixelSize: 32
                }

                Item {
                    width: Math.max(0, parent.width - 54 - 82 - 45 - 36
                                    - (callTime.visible ? callTime.width + 12 : 0))
                    height: 1
                }

                SignalIcon {
                    assetBase: root.signalAssetBase
                    kind: "cellular"
                    connected: root.cellularConnected
                    strength: root.cellularStrength
                    width: 82
                    height: 20
                    anchors.verticalCenter: parent.verticalCenter
                }

                SignalIcon {
                    objectName: "lockEthernet"
                    assetBase: root.signalAssetBase
                    kind: "ethernet"
                    visible: root.ethernetShown
                    connected: root.ethernetConnected
                    width: 45
                    height: 34
                    anchors.verticalCenter: parent.verticalCenter
                }

                SignalIcon {
                    objectName: "lockMobileData"
                    assetBase: root.signalAssetBase
                    kind: "mobiledata"
                    visible: root.mobileDataShown
                    width: 45
                    height: 34
                    anchors.verticalCenter: parent.verticalCenter
                }

                SignalIcon {
                    objectName: "lockWifi"
                    assetBase: root.signalAssetBase
                    visible: !root.ethernetShown && !root.mobileDataShown
                    kind: "wifi"
                    connected: root.wifiConnected
                    strength: root.wifiStrength
                    width: 45
                    height: 34
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Chevron {
                objectName: "lockTopChevron"
                visible: !root.screenOff
                anchors.horizontalCenter: parent.horizontalCenter
                y: (root.safeTop - height) / 2
                color: "white"
                rotation: 180
            }
        }
    }

    MouseArea {
        objectName: "lockScreenOffShield"
        z: 6
        anchors.fill: parent
        enabled: root.screenOff
        preventStealing: true
        acceptedButtons: Qt.AllButtons
        onPressed: mouse => mouse.accepted = true
        onWheel: wheel => wheel.accepted = true
    }

    MouseArea {
        z: 4
        anchors.fill: parent
        enabled: false
        acceptedButtons: Qt.AllButtons
        onPressed: mouse => mouse.accepted = true
        onClicked: mouse => mouse.accepted = true
    }

    DragHandler {
        id: swipeHandler
        target: null
        enabled: root.visible && !root.screenOff && !root.covered && !root.unlocking && !root.unlockPending
        xAxis.enabled: true
        yAxis.enabled: true

        onActiveChanged: {
            if (active) {
                root.gestureEnabled = centroid.pressPosition.y >= root.height * 0.68
                if (root.gestureEnabled) {
                    root.unlockReleaseVelocityY = 0
                    returnAnimation.stop()
                    root.follow(centroid.position.y - centroid.pressPosition.y)
                }
            } else if (root.gestureEnabled && !root.unlocking) {
                const distance = root.revealProgress * root.height
                const fastEnough = centroid.velocity.y < -1200 && distance > root.height * 0.08
                const farEnough = distance > root.height * 0.18
                root.unlockReleaseVelocityY = centroid.velocity.y
                if (farEnough || fastEnough)
                    root.requestUnlock()
                else
                    root.restorePosition()
                root.gestureEnabled = false
            }
        }

        onTranslationChanged: {
            if (active && root.gestureEnabled)
                root.follow(translation.y)
        }
    }

    onScreenOffChanged: {
        if (!screenOff)
            return
        if (unlockPending && controller)
            controller.cancelUnlockRequest()
        cancelReveal()
    }

    onVisibleChanged: {
        if (visible)
            revealProgress = 0
    }

    function follow(offset) {
        revealProgress = Math.max(0, Math.min(1, -offset / Math.max(1, height)))
    }

    function requestUnlock() {
        if (!controller || unlocking || unlockPending)
            return
        unlockPending = true
        if (!controller.requestDevelopmentSwipeUnlock()) {
            unlockPending = false
            restorePosition()
            return
        }
        unlockFlowRequested()
        if (controller.unlockAuthorized)
            beginReveal()
    }

    function beginReveal() {
        if (!unlockPending || unlocking || !controller || !controller.unlockAuthorized)
            return
        unlockPending = false
        unlocking = true
        returnAnimation.stop()
        revealAnimation.from = revealProgress
        const remaining = 1 - revealAnimation.from
        revealAnimation.duration = WRMotion.settleDuration(remaining, -root.unlockReleaseVelocityY / Math.max(1, root.height))
        revealAnimation.start()
    }

    function cancelReveal() {
        if (unlockPending) {
            unlockPending = false
            restorePosition()
        }
        if (!unlocking) {
            if (revealProgress > 0)
                restorePosition()
            return
        }
        revealAnimation.stop()
        revealCancelAnimation.from = revealProgress
        revealCancelAnimation.start()
    }

    function restorePosition() {
        returnAnimation.stop()
        revealAnimation.stop()
        returnAnimation.from = revealProgress
        returnAnimation.start()
    }

    function finishUnlock() {
        if (!controller || !controller.finishDevelopmentSwipeUnlock()) {
            if (controller)
                controller.cancelUnlockRequest()
            cancelReveal()
            return
        }
        unlockPending = false
        unlocking = false
    }

    NumberAnimation {
        id: returnAnimation
        target: root
        property: "revealProgress"
        to: 0
        duration: WRMotion.duration(WRMotion.base, root.reduceMotion)
        easing.type: Easing.OutCubic
    }

    NumberAnimation {
        id: revealAnimation
        target: root
        property: "revealProgress"
        to: 1
        duration: WRMotion.duration(WRMotion.base, root.reduceMotion)
        easing.type: Easing.OutCubic
        onFinished: root.finishUnlock()
    }

    NumberAnimation {
        id: revealCancelAnimation
        target: root
        property: "revealProgress"
        to: 0
        duration: WRMotion.duration(WRMotion.base, root.reduceMotion)
        easing.type: Easing.OutCubic
        onFinished: {
            root.unlocking = false
            root.restorePosition()
        }
    }

    Connections {
        target: root.controller
        function onStateChanged() {
            if (!root.controller)
                return
            if (root.controller.unlockAuthorized && root.unlockPending)
                root.beginReveal()
            else if (root.controller.locked && !root.controller.unlockRequestActive)
                root.cancelReveal()
        }
    }
}
