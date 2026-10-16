import QtQuick

// The standard page layout from the mockups: a large panel on the left with
// a title, and (optionally) a column of side panels on the right.
//
//   PageFrame { title: "Your Library"
//       header: Row { Chip {...} }      // chips etc. under the title
//       Item { ... }                    // page content goes in the main panel
//       sidePanels: [ SidePanel {...} ] // right-hand column
//   }
Item {
    id: root

    property string title: ""
    property bool hasSide: true
    property Item header: null
    property list<Item> sidePanels

    default property alias content: contentArea.data

    Row {
        anchors.fill: parent
        spacing: Theme.gutter

        Panel {
            id: main
            width: root.hasSide ? parent.width - Theme.sidePanelWidth - Theme.gutter : parent.width
            height: parent.height

            Text {
                id: titleText
                visible: root.title.length > 0
                x: 20
                y: 20
                text: root.title
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: Math.round(Theme.fontTitle)
                font.weight: Font.Normal
            }

            Item {
                id: headerSlot
                x: 20
                y: root.title.length > 0 ? titleText.y + titleText.height + 14 : 20
                width: parent.width - 40
                height: root.header ? root.header.height : 0
                children: root.header ? [root.header] : []
            }

            Item {
                id: contentArea
                x: 20
                y: headerSlot.y + headerSlot.height + (root.title.length > 0 || root.header ? 16 : 0)
                width: parent.width - 40
                height: parent.height - y - 16
            }
        }

        Column {
            id: sideColumn
            visible: root.hasSide
            width: Theme.sidePanelWidth
            height: parent.height
            spacing: 12
            children: root.sidePanels
        }
    }
}
