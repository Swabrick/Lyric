import QtQuick
import QtQuick.Dialogs

// The native "choose a folder" dialog. Kept in its own file so the app still
// starts if the Qt Quick Dialogs module is missing: Main.qml loads this
// lazily and reports a friendly message if that fails.
Item {
    id: root

    signal chosen(url folder)

    function open() { dialog.open() }

    FolderDialog {
        id: dialog
        title: qsTr("Choose a music folder")
        onAccepted: root.chosen(selectedFolder)
    }
}
