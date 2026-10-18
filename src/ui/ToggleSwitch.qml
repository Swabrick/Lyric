import QtQuick

// An on/off switch. Emits toggled(newValue); the owner updates `checked`.
Item {
    id: root

    property bool checked: false
    signal toggled(bool checked)

    implicitWidth: 40
    implicitHeight: 22
    opacity: enabled ? 1 : 0.4

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.accent : "#33383A"
        Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
    }
    Rectangle {
        width: 16
        height: 16
        radius: 8
        y: 3
        x: root.checked ? root.width - width - 3 : 3
        color: root.checked ? Theme.accentText : Theme.textSecondary
        Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
    }

    HoverHandler { cursorShape: Qt.PointingHandCursor }
    TapHandler { enabled: root.enabled; onTapped: root.toggled(!root.checked) }
}
