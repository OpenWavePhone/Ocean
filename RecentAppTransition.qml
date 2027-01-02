import QtQuick
import QtQuick.Effects
import OpenWave.Theme 1.0

Item {
    id: root

    property string appId: ""
    property url previewUrl
    property rect originRect: Qt.rect(0, 0, 265, 445)
    property real expansion: 0
    property real liveOpacity: 0
    property bool active: false
    property bool handingOff: false
    property bool reduceMotion: false
    signal expanded()
    signal finished()

    visible: active

    function start(targetAppId, url, rect) {
        expandAnimation.stop()
        handoffAnimation.stop()
        appId = targetAppId
        previewUrl = url
        originRect = rect
        expansion = 0
        liveOpacity = 0
        handingOff = false
        active = true
        expandAnimation.start()
    }

    function beginHandoff() {
        if (!active || handingOff)
            return
        handingOff = true
        handoffAnimation.start()
    }

    function reset() {
        expandAnimation.stop()
        handoffAnimation.stop()
        active = false
        handingOff = false
        expansion = 0
        liveOpacity = 0
        previewUrl = ""
        appId = ""
    }

    NumberAnimation {
        id: expandAnimation
        target: root
        property: "expansion"
        from: 0
        to: 1
        duration: root.reduceMotion ? 0 : WRMotion.base + WRMotion.fast
        easing.type: Easing.OutCubic
        onFinished: root.expanded()
    }

    NumberAnimation {
        id: handoffAnimation
        target: root
        property: "liveOpacity"
        from: 0
        to: 1
        duration: WRMotion.duration(WRMotion.fast + 40, root.reduceMotion)
        easing.type: Easing.OutCubic
        onFinished: root.finished()
    }

    Item {
        id: preview
        x: root.originRect.x * (1 - root.expansion)
        y: root.originRect.y * (1 - root.expansion)
        width: root.originRect.width + (root.width - root.originRect.width) * root.expansion
        height: root.originRect.height + (root.height - root.originRect.height) * root.expansion
        opacity: 1 - root.liveOpacity
        layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: previewMask
        }

        Rectangle { anchors.fill: parent; color: "#454e53" }

        Image {
            id: snapshot
            anchors.fill: parent
            source: root.previewUrl
            sourceSize: Qt.size(768, 1366)
            // The keyboard was open when this picture was taken. It ends where the keyboard began.
            readonly property bool aboveKeyboard: implicitHeight * width < implicitWidth * height * 0.85
            fillMode: aboveKeyboard ? Image.PreserveAspectFit : Image.PreserveAspectCrop
            verticalAlignment: aboveKeyboard ? Image.AlignTop : Image.AlignVCenter
            smooth: true
            visible: status === Image.Ready
        }
    }

    Item {
        id: previewMask
        x: preview.x
        y: preview.y
        width: preview.width
        height: preview.height
        visible: false
        layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
        Rectangle {
            anchors.fill: parent
            radius: WRMotion.coverRadius * (1 - root.expansion)
        }
    }

    // Block input while the snapshot grows and while it crossfades to the app.
    MouseArea { anchors.fill: parent }
}
