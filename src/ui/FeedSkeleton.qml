import QtQuick

// What the Discover screen looks like while its feed is on its way: the same layout as the real thing
// (quick picks, artists, shelves of cards - or the grid of videos), every picture and line of text a
// shimmering placeholder, so nothing jumps when the real content arrives.
Item {
    id: root

    property string mode: "music"      // music | video
    readonly property int columns: width >= 1000 ? 4 : (width >= 640 ? 3 : 2)
    readonly property int gap: 22

    height: mode === "music" ? musicColumn.height : videoFlow.height

    // ---------------------------------------------------------------- Music
    Column {
        id: musicColumn
        visible: root.mode === "music"
        width: parent.width
        spacing: 30
        topPadding: 4

        Repeater {
            model: 2
            delegate: Item {
                id: quick
                width: musicColumn.width
                height: 36 + 8 + 4 * 52
                ShimmerBlock { y: 6; width: 170; height: 22; radius: 8 }
                ShimmerBlock { x: parent.width - 28 * 2 - 8 * 2 - 78; y: 4; width: 78; height: 28; radius: 14 }
                ShimmerBlock { x: parent.width - 28 * 2 - 8; y: 4; width: 28; height: 28; radius: 14 }
                ShimmerBlock { x: parent.width - 28; y: 4; width: 28; height: 28; radius: 14 }
                Grid {
                    y: 44
                    width: parent.width
                    rows: 4
                    flow: Grid.TopToBottom
                    columnSpacing: 20
                    Repeater {
                        model: 12
                        delegate: Item {
                            required property int index
                            width: (quick.width - 40) / 3
                            height: 52
                            ShimmerBlock { anchors.verticalCenter: parent.verticalCenter; width: 40; height: 40; radius: 5 }
                            ShimmerBlock { x: 52; y: 12; width: (parent.width - 52) * (0.78 - (index % 4) * 0.1); height: 11; radius: 5.5 }
                            ShimmerBlock { x: 52; y: 30; width: (parent.width - 52) * (0.42 - (index % 3) * 0.06); height: 9; radius: 4.5 }
                        }
                    }
                }
            }
        }

        // artists: round pictures
        Item {
            width: musicColumn.width
            height: 36 + 6 + 170
            ShimmerBlock { y: 6; width: 150; height: 22; radius: 8 }
            Row {
                y: 42
                spacing: 22
                Repeater {
                    model: Math.max(3, Math.ceil(musicColumn.width / 134))
                    delegate: Item {
                        width: 112
                        height: 150
                        ShimmerBlock { width: 112; height: 112; radius: 56 }
                        ShimmerBlock { x: 14; y: 122; width: 84; height: 11; radius: 5.5 }
                        ShimmerBlock { x: 30; y: 140; width: 52; height: 9; radius: 4.5 }
                    }
                }
            }
        }

        // two shelves of cards
        Repeater {
            model: 2
            delegate: Item {
                width: musicColumn.width
                height: 36 + 8 + 160 + 56
                ShimmerBlock { y: 6; width: 190; height: 22; radius: 8 }
                Row {
                    y: 44
                    spacing: 16
                    Repeater {
                        model: Math.max(3, Math.ceil(musicColumn.width / 176))
                        delegate: Item {
                            required property int index
                            width: 160
                            height: 216
                            ShimmerBlock { width: 160; height: 160; radius: 16 }
                            ShimmerBlock { x: 0; y: 172; width: 130 - (index % 3) * 20; height: 12; radius: 6 }
                            ShimmerBlock { x: 0; y: 192; width: 84; height: 10; radius: 5 }
                        }
                    }
                }
            }
        }
    }

    // ---------------------------------------------------------------- For you
    Flow {
        id: videoFlow
        visible: root.mode === "video"
        width: parent.width
        spacing: root.gap
        topPadding: 4
        Repeater {
            model: root.columns * 3
            delegate: Item {
                required property int index
                readonly property real cardWidth: Math.floor((root.width - (root.columns - 1) * root.gap) / root.columns)
                width: cardWidth
                height: Math.round(cardWidth * 9 / 16) + 12 + 76
                ShimmerBlock { width: parent.width; height: Math.round(parent.width * 9 / 16); radius: 12 }
                ShimmerBlock { y: Math.round(parent.width * 9 / 16) + 12; width: 36; height: 36; radius: 18 }
                ShimmerBlock { x: 48; y: Math.round(parent.width * 9 / 16) + 14; width: (parent.width - 48) * (0.92 - (index % 3) * 0.1); height: 13; radius: 6.5 }
                ShimmerBlock { x: 48; y: Math.round(parent.width * 9 / 16) + 36; width: (parent.width - 48) * 0.5; height: 10; radius: 5 }
                ShimmerBlock { x: 48; y: Math.round(parent.width * 9 / 16) + 54; width: (parent.width - 48) * 0.38; height: 10; radius: 5 }
            }
        }
    }
}
