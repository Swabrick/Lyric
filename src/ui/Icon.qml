import QtQuick
import QtQuick.Shapes

// A stroked vector icon from Icons.qml, tinted with `color`.
Item {
    id: root

    property string name: ""
    property color color: Theme.accent
    property real size: 22
    property real strokeWidth: 1.7
    // Solid shapes (play, pause, ...) are filled with `color` instead of just outlined.
    property bool filled: false

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        scale: root.size / 24
        transformOrigin: Item.TopLeft
        antialiasing: true
        layer.enabled: true
        layer.samples: 4

        ShapePath {
            strokeColor: root.color
            strokeWidth: root.strokeWidth
            fillColor: root.filled ? root.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg { path: Icons.paths[root.name] || "" }
        }
    }
}
