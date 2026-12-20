import QtQuick
import QtQuick.Controls
import "Motion.js" as Motion

Item {
    id: grid

    property Item viewportItem: null
    property var appController: null
    property var covers: ({})
    property var accentSource: null
    property real renderScale: 1
    property string fontFamily: "Inter"
    property bool reduceMotion: false
    property bool interactionEnabled: true
    property int columns: 2
    readonly property real motionMargin: 32
    property alias model: view.model
    property alias contentX: view.contentX
    property alias contentY: view.contentY
    readonly property real contentHeight: view.contentHeight
    readonly property real cellWidth: view.cellWidth
    readonly property real cellHeight: view.cellHeight
    readonly property real cardWidth: Math.max(1, Math.min(265, cellWidth - 34))
    readonly property real cardHeight: cardWidth * 445 / 265
    signal activated(string appId, var cardItem)
    signal edgeProximity(real strength)
    signal terminationRequested(string appId, var cardItem)

    function cardRect(index, target) {
        const cell = view.itemAtIndex(index)
        if (!cell || !cell.cardItem)
            return Qt.rect(0, 0, 0, 0)
        const point = cell.cardItem.mapToItem(target, 0, 0)
        return Qt.rect(point.x, point.y, cell.cardItem.width, cell.cardItem.height)
    }

    function forceLayout() { view.forceLayout() }
    function cancelFlick() { view.cancelFlick() }
    function positionViewAtIndex(index, mode) { view.positionViewAtIndex(index, mode) }

    Item {
        objectName: "recentAppViewport"
        anchors.fill: parent
        anchors.margins: -grid.motionMargin
        clip: true

        GridView {
            id: view
            anchors.fill: parent
            anchors.margins: grid.motionMargin
            cellWidth: width / grid.columns
            cellHeight: grid.cardHeight + 32
            flow: GridView.FlowLeftToRight
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: false
            ScrollBar.vertical: ScrollBar { }
            displaced: Transition {
                NumberAnimation {
                    properties: "x,y"
                    duration: grid.reduceMotion ? 0 : Motion.base
                    easing.type: Easing.OutCubic
                }
            }

            delegate: Item {
                id: cell
                required property string appId
                required property string title
                required property url iconSource
                required property bool revealed
                readonly property Item cardItem: card
                width: grid.cellWidth
                height: grid.cellHeight

                RecentAppCard {
                    id: card
                    anchors.horizontalCenter: parent.horizontalCenter
                    cover: grid.covers[cell.appId] || ({})
                    coverAccent: grid.accentSource ? grid.accentSource.accentFor(cell.iconSource) : "#4c565c"
                    width: grid.cardWidth
                    height: grid.cardHeight
                    appId: cell.appId
                    title: cell.title
                    iconSource: cell.iconSource
                    revealed: cell.revealed
                    viewportItem: grid.viewportItem
                    renderScale: grid.renderScale
                    fontFamily: grid.fontFamily
                    reduceMotion: grid.reduceMotion
                    interactionEnabled: grid.interactionEnabled
                    onActivated: (appId, cardItem) => grid.activated(appId, cardItem)
                    onEdgeProximity: strength => grid.edgeProximity(strength)
                    onTerminationRequested: (appId, cardItem) => grid.terminationRequested(appId, cardItem)
                    Connections {
                        target: grid.appController
                        function onTerminationFailed(appId, message) {
                            if (appId === card.appId) card.cancelDismissal()
                        }
                    }
                }
            }
        }
    }
}
