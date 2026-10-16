import QtQuick

// A round artist picture with the name below it.
Item {
    id: root

    property url cover: ""
    property string name: ""
    property string subtitle: ""
    property real diameter: 78
    signal clicked()

    implicitWidth: Math.max(diameter, 96)
    implicitHeight: diameter + 44

    Cover {
        id: art
        x: (root.width - width) / 2
        width: root.diameter
        height: root.diameter
        round: 50
        icon: "person"
        tint: "#4A3A33"
        source: root.cover
        scale: hover.hovered ? 1.04 : 1
        Behavior on scale { NumberAnimation { duration: 140 } }
    }
    Column {
        y: root.diameter + 8
        width: parent.width
        spacing: 2
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.name
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: text.length > 0
            text: root.subtitle
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 10
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: root.clicked() }
}
