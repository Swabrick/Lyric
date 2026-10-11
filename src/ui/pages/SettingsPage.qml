import QtQuick
import Lyric.UI

PageFrame {
    title: qsTr("Settings")
    hasSide: false

    EmptyState {
        anchors.centerIn: parent
        icon: "settings"
        title: qsTr("Settings")
        message: qsTr("Equalizer, crossfade and playback options will live here.")
    }
}
