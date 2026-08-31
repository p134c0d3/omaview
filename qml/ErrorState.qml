import QtQuick

// Non-modal: navigation keeps working while this is on screen, because a
// directory can legitimately contain files that will not open. In a 294-image
// real corpus, 3 were AVIF wearing a .png extension with no AVIF decoder
// installed. docs/environment.md E3, E4.
Item {
    id: root

    required property string fileName
    required property string message

    Column {
        anchors.centerIn: parent
        spacing: 12
        width: Math.min(parent.width - 96, 520)

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "⚠"
            color: Theme.urgent
            font.pixelSize: 40
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: root.fileName
            color: Theme.foreground
            font.pixelSize: 16
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: root.message
            color: Theme.muted
            font.pixelSize: 13
        }
    }
}
