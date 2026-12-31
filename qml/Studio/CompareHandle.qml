// The before / after tab on the picture (分屏对比): a round grip on the divider that slides
// left and right, with the name of each side at the top. The parent places this item over
// the video; every part is cut out of the native picture (videoCover).
import QtQuick

Item {
    id: root
    objectName: "compare-handle"
    property bool shown: false
    visible: shown
    // compareSplit is read so the binding follows every move, whoever makes it.
    readonly property real at: {
        studio.compareSplit; studio.viewZoom; studio.viewPanX; studio.aspectMode
        return shown ? studio.compareSplitHostX(width, height) * width : 0
    }
    readonly property bool dragging: grip.drag.active || grip.pressed

    Rectangle {
        objectName: "compare-line"
        readonly property bool videoCover: root.shown
        x: Math.round(Math.max(0, Math.min(root.width - width, root.at - 1)))
        width: 2
        height: root.height
        color: "#FFFFFF"
    }
    component Side: Rectangle {
        property string text: ""
        readonly property bool videoCover: root.shown && visible
        property real coverRadius: 6
        y: 12
        width: words.implicitWidth + 20
        height: 26
        radius: 6
        color: "#101614"
        Text { id: words; anchors.centerIn: parent; text: parent.text; color: "#FFFFFF"; font.family: Theme.fontUi; font.pixelSize: 12; font.weight: Font.DemiBold }
    }
    Side { objectName: "compare-before"; text: qsTr("之前"); x: root.at - width - 12; visible: x > 4 }
    Side { objectName: "compare-after"; text: qsTr("之后"); x: root.at + 12; visible: x + width < root.width - 4 }

    Rectangle {
        id: knob
        objectName: "compare-grip"
        readonly property bool videoCover: root.shown
        property real coverRadius: 22
        width: 44; height: 44; radius: 22
        x: Math.round(Math.max(0, Math.min(root.width - width, root.at - width / 2)))
        y: Math.round(root.height / 2 - height / 2)
        color: Theme.action
        activeFocusOnTab: root.shown
        border.width: activeFocus ? 3 : 0
        border.color: "#FFFFFF"
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("前后对比")
        Keys.onLeftPressed: root.move(root.at - root.width * 0.02)
        Keys.onRightPressed: root.move(root.at + root.width * 0.02)
        Row {
            anchors.centerIn: parent
            spacing: 2
            VIcon { name: "down"; rotation: 90; size: 14; color: Theme.actionInk }
            VIcon { name: "down"; rotation: -90; size: 14; color: Theme.actionInk }
        }
        MouseArea {
            id: grip
            anchors.fill: parent
            cursorShape: Qt.SplitHCursor
            preventStealing: true
            property real grabbed: 0
            onPressed: mouse => grabbed = mapToItem(root, mouse.x, mouse.y).x - root.at
            onPositionChanged: mouse => { if (pressed) root.move(mapToItem(root, mouse.x, mouse.y).x - grabbed) }
            onDoubleClicked: root.move(root.width / 2)
        }
    }
    function move(x) { if (width > 0) studio.setCompareSplitAt(Math.max(0, Math.min(1, x / width))) }
}
