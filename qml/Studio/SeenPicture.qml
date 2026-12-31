// The last picture seen in a source, small, in a list. Takes no room until there is one.
import QtQuick

Rectangle {
    id: root
    property string picture: ""
    visible: image.status === Image.Ready
    radius: 4
    color: "black"
    RoundPicture { id: image; anchors.fill: parent; picture: root.picture; corner: root.radius; cache: false }
}
