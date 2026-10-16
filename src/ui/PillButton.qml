import QtQuick

// A rounded action button. `primary` is the accent-filled one.
Rectangle {
    id: root

    property string text: ""
    property string icon: ""
    property bool primary: false
    signal clicked()

    implicitHeight: 34
    implicitWidth: row.implicitWidth + 32
    radius: height / 2
    opacity: enabled ? 1 : 0.4
    color: primary ? (hover.hovered ? Theme.accentBright : Theme.accent) : (hover.hovered ? Theme.pillHover : Theme.pill)
    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Icon {
            visible: root.icon.length > 0
            name: root.icon
            size: 16
            filled: root.icon === "play"
            color: root.primary ? Theme.accentText : Theme.textPrimary
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            text: root.text
            color: root.primary ? Theme.accentText : Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    HoverHandler { id: hover; enabled: root.enabled; cursorShape: Qt.PointingHandCursor }
    TapHandler { enabled: root.enabled; onTapped: root.clicked() }
}
