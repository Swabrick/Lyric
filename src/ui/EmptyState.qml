import QtQuick

// What a screen shows when there is nothing to list yet.
Column {
    id: root

    property string icon: "note"
    property string title: ""
    property string message: ""

    spacing: 10

    Icon {
        anchors.horizontalCenter: parent.horizontalCenter
        name: root.icon
        size: 34
        color: Theme.accent
        opacity: 0.45
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        text: root.title
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(Theme.fontBody + 1)
        font.weight: Font.Medium
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(implicitWidth, 320)
        text: root.message
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(Theme.fontSmall)
    }
}
