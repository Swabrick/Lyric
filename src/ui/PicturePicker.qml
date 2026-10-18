import QtQuick
import QtQuick.Dialogs

// The native "choose a picture" dialog (loaded lazily, like FolderPicker).
Item {
    id: root

    signal chosen(url file)

    function open() { dialog.open() }

    FileDialog {
        id: dialog
        title: qsTr("Choose a profile picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.bmp *.webp)")]
        onAccepted: root.chosen(selectedFile)
    }
}
