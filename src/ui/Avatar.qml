import QtQuick

// The round profile picture. Shows the picture if there is one, otherwise the
// first letter of the name, otherwise a generic person glyph.
Rectangle {
    id: root

    property url source: ""
    property string name: ""
    property real size: 32

    width: size
    height: size
    radius: size / 2
    clip: true
    gradient: Gradient {
        GradientStop { position: 0; color: "#7A5A48" }
        GradientStop { position: 1; color: "#3A2C26" }
    }

    Image {
        id: picture
        anchors.fill: parent
        source: root.source
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        visible: status === Image.Ready
    }

    Text {
        visible: !picture.visible && root.name.length > 0
        anchors.centerIn: parent
        text: root.name.charAt(0).toUpperCase()
        color: Theme.accentBright
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(root.size * 0.45)
        font.weight: Font.Medium
    }

    Icon {
        visible: !picture.visible && root.name.length === 0
        anchors.centerIn: parent
        name: "person"
        size: root.size * 0.62
        color: Theme.accentBright
    }
}
