import QtQuick

// The window background: the palette's paper, flat, with the window's rounded corners and
// a 1px stroke. One Rectangle works in both the GPU and the software scene graph.
Rectangle {
    property color strokeColor: Theme.stroke
    radius: Theme.rWindow
    color: Theme.bgOuter
    border.width: 1
    border.color: strokeColor
    clip: true
    // The user's own picture, under a veil of the theme's colour that keeps the text readable.
    Image {
        id: own
        objectName: "own-background"
        anchors.fill: parent
        anchors.margins: 1
        visible: status === Image.Ready
        source: studio.backgroundImage ?? ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
    }
    Rectangle {
        anchors.fill: own
        visible: own.visible
        color: Theme.bgOuter
        opacity: Number(studio.preferences.backgroundVeil ?? 60) / 100
    }
    Row {
        objectName: "rainbow-stripe"
        visible: Theme.rainbow
        x: Theme.rWindow; width: parent.width - 2 * Theme.rWindow
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
        Repeater { model: Theme.flag; Rectangle { required property var modelData; width: parent.width / 6; height: 5; color: modelData } }
    }
}
