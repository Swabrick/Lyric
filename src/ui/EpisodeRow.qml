import QtQuick

// One episode of a season: number, file name, quality badges, any quality
// problems (resolution / frame rate / audio that differ from the rest of the
// season), watch progress and a play button.
Rectangle {
    id: row

    property string label: ""
    property string fileName: ""
    property var badges: []
    property var problems: []
    property var badgeFlags: []      // true where the badge at that position differs from the season
    property bool unreadable: false
    property real fraction: 0
    signal playClicked()

    readonly property color warning: "#E0A458"

    height: 58
    radius: Theme.rowRadius
    color: hover.hovered ? Qt.rgba(1, 1, 1, 0.05) : "transparent"
    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    Text {
        id: number
        x: 14
        width: 64
        anchors.verticalCenter: parent.verticalCenter
        text: row.label
        color: Theme.accent
        font.family: Theme.fontFamily
        font.pixelSize: 14
        font.weight: Font.Medium
        elide: Text.ElideRight
    }

    Column {
        anchors.left: number.right
        anchors.right: playIcon.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Text {
            width: parent.width
            text: row.fileName
            elide: Text.ElideMiddle
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
        }
        Row {
            spacing: 6
            Repeater {
                model: row.badges
                delegate: Rectangle {
                    required property string modelData
                    required property int index
                    // A badge that belongs to a flagged difference is drawn in the warning colour.
                    readonly property bool flagged: index < row.badgeFlags.length && row.badgeFlags[index] === true
                    height: 18
                    width: t.implicitWidth + 12
                    radius: 4
                    color: flagged ? Qt.rgba(0.88, 0.64, 0.35, 0.16) : Qt.rgba(1, 1, 1, 0.07)
                    border.width: flagged ? 1 : 0
                    border.color: row.warning
                    Text {
                        id: t
                        anchors.centerIn: parent
                        text: modelData
                        color: parent.flagged ? row.warning : Theme.textSecondary
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }
            }
            Text {
                visible: row.unreadable
                text: qsTr("Could not read this file")
                color: row.warning
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }
            Text {
                visible: row.problems.length > 0
                width: Math.max(0, row.width - 440)
                text: "⚠ " + row.problems.join("  ·  ")
                elide: Text.ElideRight
                color: row.warning
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }
        }
    }

    // Watch progress along the bottom edge.
    Rectangle {
        visible: row.fraction > 0.01
        x: 14
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 2
        width: (parent.width - 28) * Math.min(1, row.fraction)
        height: 2
        radius: 1
        color: Theme.accentBright
    }

    Icon {
        id: playIcon
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        name: "play"
        size: 20
        color: hover.hovered ? Theme.accentBright : Theme.textTertiary
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: row.playClicked() }
}
