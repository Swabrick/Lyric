import QtQuick

// Album / artist / playlist artwork with rounded corners (done by the image
// provider, as a percentage of the short side: 50 = a circle). While the picture is on its way it shows a
// shimmering placeholder (never an empty box); a tinted icon placeholder stays only when there is no picture,
// or it could not be loaded.
Item {
    id: root

    property url source: ""
    property int round: 8
    property string icon: "note"
    property color tint: "#3A2F2B"
    // Set when the picture is known to be coming although there is no address for it yet.
    property bool waiting: false

    readonly property bool loading: waiting
        || (root.source.toString().length > 0 && img.status !== Image.Ready && img.status !== Image.Error)

    Rectangle {
        anchors.fill: parent
        radius: root.round / 100 * Math.min(width, height)
        visible: img.status !== Image.Ready && !root.loading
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

    ShimmerBlock {
        anchors.fill: parent
        radius: root.round / 100 * Math.min(width, height)
        visible: root.loading && img.status !== Image.Ready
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
