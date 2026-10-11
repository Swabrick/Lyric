import QtQuick

// The rounded dark card every screen is built from.
Rectangle {
    property color fill: Theme.panelBg

    color: fill
    radius: Theme.panelRadius
    border.width: 1
    border.color: Theme.panelBorder
}
