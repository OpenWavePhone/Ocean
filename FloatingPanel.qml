import QtQuick
import "Motion.js" as Motion

Item {
    id: root

    property var panel: null
    property bool available: true
    property bool reduceMotion: false
    property string fontFamily: ""
    property bool confirming: false
    readonly property bool shown: available && panel !== null && panel.mapped
    readonly property real closeSize: Math.max(56, Math.min(96, Math.min(width, height) - 12))
    readonly property Item surfaceItem: holder.children.length > 0 ? holder.children[0] : holder
    default property alias content: holder.data

    signal closing(string owner)

    objectName: "floatingPanel"
    x: panel ? panel.geometry.x : 0
    y: panel ? panel.geometry.y : 0
    width: panel ? panel.geometry.width : 0
    height: panel ? panel.geometry.height : 0
    visible: shown
    opacity: shown ? 1 : 0
    onShownChanged: if (!shown) confirming = false
    Behavior on opacity { NumberAnimation { duration: root.reduceMotion ? 0 : Motion.fast; easing.type: Easing.OutCubic } }

    Item {
        id: holder
        anchors.fill: parent
        clip: true
        enabled: !root.confirming
    }

    DragHandler {
        id: drag
        property point origin
        function follow() {
            if (!root.panel || !root.parent)
                return
            const now = root.parent.mapFromItem(null, centroid.scenePosition.x, centroid.scenePosition.y)
            const pressed = root.parent.mapFromItem(null, centroid.scenePressPosition.x, centroid.scenePressPosition.y)
            root.panel.moveTo(origin.x + now.x - pressed.x, origin.y + now.y - pressed.y)
        }
        parent: root.surfaceItem
        target: null
        grabPermissions: PointerHandler.CanTakeOverFromAnything
        onActiveChanged: if (active) {
            origin = Qt.point(root.x, root.y)
            follow()
        }
        onCentroidChanged: if (active) follow()
    }
    TapHandler {
        parent: root.surfaceItem
        longPressThreshold: 0.6
        onLongPressed: root.confirming = true
    }

    Rectangle {
        id: scrim
        anchors.fill: parent
        radius: Math.min(20, height / 2)
        color: "#d90e1624"
        visible: opacity > 0
        opacity: root.confirming ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: root.reduceMotion ? 0 : Motion.fast } }

        TapHandler {
            enabled: root.confirming
            onTapped: root.confirming = false
        }

        Item {
            objectName: "floatingPanelClose"
            anchors.centerIn: parent
            width: root.closeSize
            height: root.closeSize

            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: closeTap.pressed ? "#33ffffff" : "#e6394148"
                border.width: 1
                border.color: "#99ffffff"
            }
            Repeater {
                model: [45, -45]
                delegate: Rectangle {
                    required property int modelData
                    anchors.centerIn: parent
                    width: parent.width * 0.42
                    height: 2
                    radius: 1
                    color: "white"
                    antialiasing: true
                    rotation: modelData
                }
            }
            TapHandler {
                id: closeTap
                enabled: root.confirming
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: {
                    const target = root.panel
                    if (!target)
                        return
                    root.closing(target.owner)
                    target.dismiss()
                }
            }
        }
    }

    Timer {
        running: root.confirming
        interval: 4000
        onTriggered: root.confirming = false
    }
}
