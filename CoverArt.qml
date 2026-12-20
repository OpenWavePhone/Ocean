import QtQuick

Item {
    id: art

    property string title: ""
    property url iconSource
    property var content: ({})
    property color fallbackAccent: "#4c565c"
    property real renderScale: 1
    property string fontFamily: "Inter"

    readonly property real unit: width / 265
    readonly property string headline: content.headline || ""
    readonly property string detail: content.detail || ""
    readonly property string picture: content.picture || ""
    readonly property var lines: content.lines || []
    readonly property string style: content.style === "page" ? "page" : content.style === "list" ? "list"
        : content.style === "picture" && picture.length ? "picture" : "tinted"
    readonly property color accent: content.accent ? content.accent : fallbackAccent

    function size(points) {
        return Math.max(1, Math.round(points * unit))
    }

    clip: true

    Item {
        objectName: "tintedCover"
        anchors.fill: parent
        visible: art.style === "tinted" || art.style === "list"

        Rectangle { anchors.fill: parent; color: art.accent }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#14000000" }
                GradientStop { position: 1; color: "#6b000000" }
            }
        }
        Canvas {
            anchors.fill: parent
            opacity: 0.55
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = "rgba(0,0,0,0.34)"
                const step = 6
                for (let y = step / 2; y < height; y += step) {
                    for (let x = step / 2; x < width; x += step) {
                        ctx.beginPath()
                        ctx.arc(x, y, 1.4, 0, Math.PI * 2)
                        ctx.fill()
                    }
                }
            }
        }
        Image {
            source: art.iconSource
            width: art.width * 1.15
            height: width
            sourceSize: Qt.size(width, height)
            fillMode: Image.PreserveAspectFit
            smooth: true
            opacity: 0.2
            x: art.width - width * 0.62
            y: art.height - height * 0.62
        }
        Text {
            objectName: "coverTitle"
            visible: art.style === "tinted"
            text: art.title
            textFormat: Text.PlainText
            color: "#f2ffffff"
            font.family: art.fontFamily
            font.weight: Font.Light
            font.pixelSize: art.size(44)
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            x: art.size(22)
            y: art.size(24)
            width: art.width - 2 * art.size(22)
        }
        Column {
            visible: art.style === "tinted"
            x: art.size(22)
            width: art.width - 2 * art.size(22)
            anchors.bottom: parent.bottom
            anchors.bottomMargin: art.size(30)
            spacing: art.size(6)

            Text {
                objectName: "coverHeadline"
                width: parent.width
                visible: text.length > 0
                text: art.headline
                textFormat: Text.PlainText
                color: "white"
                font.family: art.fontFamily
                font.weight: Font.Light
                font.pixelSize: art.size(58)
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: art.size(34)
                elide: Text.ElideRight
                maximumLineCount: 1
            }
            Text {
                objectName: "coverDetail"
                width: parent.width
                visible: text.length > 0
                text: art.detail
                textFormat: Text.PlainText
                color: "#ccffffff"
                font.family: art.fontFamily
                font.pixelSize: art.size(26)
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 3
            }
        }
    }

    Item {
        objectName: "listCover"
        anchors.fill: parent
        visible: art.style === "list"

        Column {
            id: listHeading
            x: art.size(20)
            y: art.size(18)
            width: art.width - 2 * art.size(20)
            spacing: art.size(2)

            Text {
                width: parent.width
                text: art.title
                textFormat: Text.PlainText
                color: "#b3ffffff"
                font.family: art.fontFamily
                font.pixelSize: art.size(24)
                elide: Text.ElideRight
            }
            Text {
                objectName: "listHeadline"
                width: parent.width
                text: art.headline
                textFormat: Text.PlainText
                color: "white"
                font.family: art.fontFamily
                font.weight: Font.Light
                font.pixelSize: art.size(48)
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: art.size(30)
                elide: Text.ElideRight
            }
            Text {
                objectName: "listDetail"
                width: parent.width
                visible: text.length > 0
                text: art.detail
                textFormat: Text.PlainText
                color: "#ccffffff"
                font.family: art.fontFamily
                font.pixelSize: art.size(22)
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }
        }
        Column {
            x: art.size(20)
            y: listHeading.y + listHeading.height + art.size(14)
            width: art.width - 2 * art.size(20)

            Repeater {
                model: art.lines.slice(0, Math.max(0, Math.floor((art.height - listHeading.y
                    - listHeading.height - art.size(24)) / art.size(46))))
                delegate: Item {
                    id: line
                    required property var modelData
                    required property int index
                    objectName: "coverLine" + index
                    width: parent.width
                    height: art.size(46)

                    Rectangle { width: parent.width; height: 1; color: "#40ffffff" }
                    Item {
                        id: marker
                        width: line.modelData.marker ? art.size(30) : 0
                        height: parent.height
                        visible: width > 0

                        Rectangle {
                            visible: line.modelData.marker === "folder"
                            y: parent.height / 2 - art.size(10)
                            width: art.size(10)
                            height: art.size(6)
                            color: "#e6ffffff"
                        }
                        Rectangle {
                            visible: line.modelData.marker === "folder"
                            y: parent.height / 2 - art.size(6)
                            width: art.size(21)
                            height: art.size(15)
                            color: "#e6ffffff"
                        }
                        Rectangle {
                            visible: line.modelData.marker === "file"
                            x: art.size(2)
                            y: parent.height / 2 - art.size(10)
                            width: art.size(16)
                            height: art.size(20)
                            color: "transparent"
                            border.width: 1
                            border.color: "#b3ffffff"
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        x: marker.width
                        width: Math.max(0, line.width - x - (amount.text.length ? amount.width + art.size(8) : 0))
                        text: line.modelData.text || ""
                        textFormat: Text.PlainText
                        color: amount.text.length ? "#ccffffff" : "white"
                        font.family: art.fontFamily
                        font.pixelSize: art.size(23)
                        elide: Text.ElideMiddle
                    }
                    Text {
                        id: amount
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right
                        width: Math.min(implicitWidth, line.width * 0.55)
                        text: line.modelData.value || ""
                        textFormat: Text.PlainText
                        color: "white"
                        font.family: art.fontFamily
                        font.pixelSize: art.size(25)
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    Item {
        objectName: "pictureCover"
        anchors.fill: parent
        visible: art.style === "picture"

        Rectangle { anchors.fill: parent; color: art.accent }
        Image {
            anchors.fill: parent
            source: art.style === "picture" ? art.picture : ""
            fillMode: Image.PreserveAspectCrop
            smooth: true
            cache: false
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#99000000" }
                GradientStop { position: 0.3; color: "#00000000" }
                GradientStop { position: 0.6; color: "#00000000" }
                GradientStop { position: 1; color: "#b3000000" }
            }
        }
        Text {
            text: art.title
            textFormat: Text.PlainText
            color: "white"
            font.family: art.fontFamily
            font.weight: Font.Light
            font.pixelSize: art.size(40)
            elide: Text.ElideRight
            x: art.size(20)
            y: art.size(18)
            width: art.width - 2 * art.size(20)
        }
        Column {
            x: art.size(20)
            width: art.width - 2 * art.size(20)
            anchors.bottom: parent.bottom
            anchors.bottomMargin: art.size(22)

            Text {
                width: parent.width
                visible: text.length > 0
                text: art.headline
                textFormat: Text.PlainText
                color: "white"
                font.family: art.fontFamily
                font.weight: Font.Light
                font.pixelSize: art.size(38)
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: art.detail
                textFormat: Text.PlainText
                color: "#ccffffff"
                font.family: art.fontFamily
                font.pixelSize: art.size(24)
                elide: Text.ElideRight
            }
        }
    }

    Item {
        objectName: "pageCover"
        anchors.fill: parent
        visible: art.style === "page"

        Rectangle { anchors.fill: parent; color: "#f7f7f5" }
        Rectangle {
            x: art.size(14)
            y: art.size(16)
            width: art.width - 2 * art.size(14)
            height: art.size(40)
            radius: art.size(6)
            color: "white"
            border.width: 1
            border.color: "#d9d9d6"

            Text {
                anchors.fill: parent
                anchors.leftMargin: art.size(10)
                anchors.rightMargin: art.size(10)
                text: art.detail
                textFormat: Text.PlainText
                color: "#5f6368"
                font.family: art.fontFamily
                font.pixelSize: art.size(21)
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
        Image {
            objectName: "pageCapture"
            visible: art.picture.length > 0
            x: 0
            y: art.size(68)
            width: art.width
            height: art.height - y - art.size(70)
            source: art.style === "page" ? art.picture : ""
            fillMode: Image.PreserveAspectCrop
            verticalAlignment: Image.AlignTop
            clip: true
            smooth: true
            cache: false
        }
        Column {
            visible: !art.picture.length
            x: art.size(18)
            y: art.size(74)
            width: art.width - 2 * art.size(18)
            spacing: art.size(12)

            Text {
                width: parent.width
                text: art.headline.length ? art.headline : art.title
                textFormat: Text.PlainText
                color: "#1a1d21"
                font.family: art.fontFamily
                font.pixelSize: art.size(32)
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 3
            }
            Repeater {
                model: [0.9, 0.82, 0.7, 0.86, 0.6, 0.78]
                delegate: Rectangle {
                    required property real modelData
                    width: parent.width * modelData
                    height: art.size(6)
                    color: "#c4c6c9"
                }
            }
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: art.size(70)
            color: art.accent

            Text {
                anchors.fill: parent
                anchors.leftMargin: art.size(18)
                anchors.rightMargin: art.size(18)
                text: art.title
                textFormat: Text.PlainText
                color: "white"
                font.family: art.fontFamily
                font.weight: Font.Light
                font.pixelSize: art.size(36)
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }
}
