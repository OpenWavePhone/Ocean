import QtQuick
import QtQuick.Shapes

Item {
    id: root

    property string path: ""
    property real viewWidth: 24
    property real viewHeight: 24
    property color stroke: "white"
    property color fill: "transparent"
    property real line: 1.4

    implicitWidth: viewWidth
    implicitHeight: viewHeight

    Shape {
        width: root.viewWidth
        height: root.viewHeight
        preferredRendererType: Shape.CurveRenderer
        transform: Scale {
            xScale: root.width / root.viewWidth
            yScale: root.height / root.viewHeight
        }

        ShapePath {
            strokeColor: root.stroke
            strokeWidth: root.line
            fillColor: root.fill
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.path }
        }
    }
}
