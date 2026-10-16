import QtQuick

// A short message that fades in at the bottom of the window.
Rectangle {
    id: root

    property string text: ""
    function show(message) {
        text = message
        opacity = 1
        hideTimer.restart()
    }

    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 28
    width: label.implicitWidth + 36
    height: 38
    radius: 19
    color: "#26292B"
    border.width: 1
    border.color: Theme.panelBorder
    opacity: 0
    visible: opacity > 0
    z: 1200
    Behavior on opacity { NumberAnimation { duration: 180 } }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: 13
    }
    Timer { id: hideTimer; interval: 2600; onTriggered: root.opacity = 0 }
}
