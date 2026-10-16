import QtQuick

// Album / artist / playlist artwork with rounded corners (done by the image
// provider, as a percentage of the short side: 50 = a circle) and a tinted
// placeholder while there is no picture.
Item {
    id: root

    property url source: ""
    property int round: 8
    property string icon: "note"
    property color tint: "#3A2F2B"

    Rectangle {
        anchors.fill: parent
        radius: root.round / 100 * Math.min(width, height)
        visible: img.status !== Image.Ready
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.lighter(root.tint, 1.15) }
            GradientStop { position: 1; color: Qt.darker(root.tint, 1.7) }
        }
        Icon {
            anchors.centerIn: parent
            name: root.icon
            size: Math.max(14, Math.min(parent.width, parent.height) * 0.38)
            color: Theme.accent
            opacity: 0.5
        }
    }

    Image {
        id: img
        anchors.fill: parent
        source: root.source.toString().length > 0 ? root.source + "?round=" + root.round : ""
        sourceSize: Qt.size(Math.ceil(width * 2), Math.ceil(height * 2))
        fillMode: Image.Stretch
        asynchronous: true
        cache: false
        smooth: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 200 } }
    }
}
