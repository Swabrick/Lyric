import QtQuick
import Lyric.UI

// Sound > Output: which device plays, what it negotiated, and what happens when it disappears.
Column {
    id: sec
    property var sound
    width: parent ? parent.width : 600
    spacing: 14

    function hz(v) { return v % 1000 === 0 ? (v / 1000) + " kHz" : (v / 1000).toFixed(1) + " kHz" }

    SettingsSection {
        title: qsTr("Output device")
        subtitle: qsTr("Choose where Lyric plays. Switching is checked first: if the new device cannot be used, the current one keeps playing.")

        // What is playing now.
        Rectangle {
            width: parent.width
            height: routeText.implicitHeight + 24
            radius: 10
            color: Theme.pill
            Column {
                id: routeText
                x: 14; y: 12
                width: parent.width - 28
                spacing: 3
                Text {
                    text: sec.sound ? sec.sound.routeSummary : ""
                    width: parent.width
                    wrapMode: Text.WordWrap
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                }
                Text {
                    visible: sec.sound && sec.sound.route.converting === true
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: sec.sound ? qsTr("Lyric produces %1 and this device runs at %2, so the audio layer converts it.")
                          .arg(sec.hz(sec.sound.route.requestedSampleRate)).arg(sec.hz(sec.sound.route.sampleRate)) : ""
                    color: Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
            }
        }

        Rectangle {
            visible: sec.sound && sec.sound.notice.length > 0
            width: parent.width
            height: noticeText.implicitHeight + 20
            radius: 10
            color: "#2A2118"
            border.width: 1
            border.color: "#5A4630"
            Text {
                id: noticeText
                x: 14; y: 10
                width: parent.width - 28
                text: sec.sound ? sec.sound.notice : ""
                wrapMode: Text.WordWrap
                color: Theme.accentBright
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }

        Rectangle {
            visible: sec.sound && sec.sound.preferredAvailableAgain
            width: parent.width
            height: 48
            radius: 10
            color: Theme.pill
            Text {
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Your chosen device is available again.")
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
            PillButton {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Switch back")
                primary: true
                onClicked: sec.sound.switchBackToPreferred()
            }
        }

        // The devices. "System default" first: it follows whatever the operating system picks.
        Repeater {
            model: sec.sound ? [{ id: "", name: qsTr("System default"), subtitle: qsTr("Follows the output your system chooses"), isDefault: false, active: false, selected: sec.sound.selectedDeviceId === "" }].concat(sec.sound.devices.map(d => ({ id: d.id, name: d.name, subtitle: [d.rates, d.formats].filter(s => s && s.length > 0).join("  \u00B7  "), isDefault: d.isDefault, active: d.active, selected: d.selected }))) : []
            delegate: Rectangle {
                id: deviceRow
                required property var modelData
                width: parent ? parent.width : sec.width
                height: 56
                radius: 10
                color: modelData.selected ? Theme.navActive : (hover.hovered ? Theme.navHover : "transparent")
                border.width: 1
                border.color: modelData.selected ? Theme.accent : Theme.panelBorder
                Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

                Rectangle {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16; radius: 8
                    color: "transparent"
                    border.width: 2
                    border.color: deviceRow.modelData.selected ? Theme.accentBright : Theme.textTertiary
                    Rectangle {
                        anchors.centerIn: parent
                        width: 8; height: 8; radius: 4
                        visible: deviceRow.modelData.selected
                        color: Theme.accentBright
                    }
                }
                Column {
                    x: 48
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 48 - 130
                    spacing: 2
                    Text {
                        width: parent.width
                        text: deviceRow.modelData.name
                        elide: Text.ElideRight
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                    }
                    Text {
                        width: parent.width
                        visible: text.length > 0
                        text: deviceRow.modelData.subtitle
                        elide: Text.ElideRight
                        color: Theme.textTertiary
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Rectangle {
                        visible: deviceRow.modelData.isDefault
                        width: defaultLabel.width + 14; height: 20; radius: 10
                        color: Theme.pill
                        Text { id: defaultLabel; anchors.centerIn: parent; text: qsTr("Default"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    }
                    Rectangle {
                        visible: deviceRow.modelData.active
                        width: activeLabel.width + 14; height: 20; radius: 10
                        color: Theme.accent
                        Text { id: activeLabel; anchors.centerIn: parent; text: qsTr("In use"); color: Theme.accentText; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    }
                }
                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: sec.sound.selectDevice(deviceRow.modelData.id) }
            }
        }

        Row {
            spacing: 10
            PillButton { text: sec.sound && sec.sound.busy ? qsTr("Working\u2026") : qsTr("Refresh devices"); onClicked: sec.sound.refreshDevices() }
        }
    }

    SettingsSection {
        title: qsTr("If the device disappears")
        SettingsRow {
            label: qsTr("Fall back to the system default")
            hint: qsTr("Headphones unplugged or a Bluetooth speaker turned off: playback moves to the default output instead of going silent.")
            ToggleSwitch { checked: sec.sound ? sec.sound.autoFallback : true; onToggled: (on) => sec.sound.autoFallback = on }
        }
    }
}
