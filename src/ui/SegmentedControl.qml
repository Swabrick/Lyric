import QtQuick

// A row of pills of which one is selected. `options` is a list of
// { value: "...", text: "..." }; picked(value) is emitted on a click.
Row {
    id: root

    property var options: []
    property string current: ""
    signal picked(string value)

    spacing: 6

    Repeater {
        model: root.options
        delegate: Chip {
            required property var modelData
            text: modelData.text
            selected: root.current === modelData.value
            onClicked: root.picked(modelData.value)
        }
    }
}
