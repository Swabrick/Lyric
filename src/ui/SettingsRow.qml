import QtQuick

// One line of settings: a label (and optional explanation) on the left, the
// control on the right.
Item {
    id: root

    property string label: ""
    property string hint: ""
    default property alias control: slot.data

    width: parent ? parent.width : 400
    height: Math.max(44, textColumn.height + 16)

    Column {
        id: textColumn
        anchors.left: parent.left
        anchors.right: slot.left
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text {
            width: parent.width
            text: root.label
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            visible: root.hint.length > 0
            text: root.hint
            wrapMode: Text.WordWrap
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
    }
    Item {
        id: slot
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: childrenRect.width
        height: childrenRect.height
    }
}
