import QtQuick
import Lyric.UI

// Downloads: what is being saved and what has been saved. (It used to be a panel on Discover.)
PageFrame {
    id: page

    property var youtube
    title: qsTr("Downloads")
    hasSide: false

    header: Item {
        width: page.width - 40
        height: 40
        Row {
            anchors.right: parent.right
            spacing: 10
            PillButton {
                text: qsTr("Clear finished")
                enabled: page.youtube && page.youtube.downloads.count > 0
                onClicked: page.youtube.clearFinishedDownloads()
            }
            PillButton { text: qsTr("Open folder"); icon: "folder"; onClicked: page.youtube.openDownloadsFolder() }
        }
    }

    ListView {
        id: downloadList
        anchors.fill: parent
        clip: true
        spacing: 4
        boundsBehavior: Flickable.StopAtBounds
        model: page.youtube ? page.youtube.downloads : null
        delegate: DownloadRow {
            required property var model
            width: downloadList.width
            thumb: model.thumb
            title: model.title
            label: model.label
            state: model.state
            progress: model.progress
            detail: model.detail
            onCancelRequested: page.youtube.cancelDownload(model.id)
            onRetryRequested: page.youtube.retryDownload(model.id)
            onRemoveRequested: page.youtube.removeDownload(model.id)
            onShowRequested: page.youtube.showInFolder(model.id)
        }
    }
    EmptyState {
        visible: downloadList.count === 0
        anchors.centerIn: parent
        icon: "download"
        title: qsTr("No downloads")
        message: qsTr("Use the ... menu on a song, then Download.")
    }
}
