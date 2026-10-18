import QtQuick

// A titled card of the Settings screen; put SettingsRow items inside.
Rectangle {
    id: root

    property string title: ""
    property string subtitle: ""
    default property alias content: body.data

    width: parent ? parent.width : 400
    height: body.y + body.height + 14
    radius: 12
    color: Theme.sidePanelBg
    border.width: 1
    border.color: Theme.panelBorder

    Text {
        x: 18
        y: 16
        text: root.title
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: 15
        font.weight: Font.Medium
    }
    Text {
        x: 18
        y: 38
        width: parent.width - 36
        visible: root.subtitle.length > 0
        text: root.subtitle
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: 12
    }
    Column {
        id: body
        x: 18
        y: root.subtitle.length > 0 ? 38 + 20 + Math.max(0, Math.ceil(root.subtitle.length / 90) - 1) * 16 : 46
        width: parent.width - 36
        spacing: 4
    }
}
