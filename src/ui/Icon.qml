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
        // Drawn straight to the window at the icon's real size (no intermediate texture, which gets
        // stretched on scaled displays); edges are smoothed by the window's multisampling (main.cpp).
        antialiasing: true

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
