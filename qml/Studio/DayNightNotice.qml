// Full screen: names the day / night preset for a few seconds each time it changes.
import QtQuick
import QtQuick.Window

Window {
    id: notice
    objectName: "daynight-notice"
    required property Window owner
    property string text: ""
    property bool ready: false
    function show_(line) { if (line) { text = line; hide_.restart() } }
    visible: ready && owner.visible && hide_.running
    transientParent: owner
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    width: label.implicitWidth + 32; height: 34
    x: owner.x + Math.round((owner.width - width) / 2)
    y: owner.y + 28
    Timer { id: hide_; interval: 4000 }
    Rectangle {
        anchors.fill: parent; radius: height / 2
        color: "#ef15181e"; border.color: "#42ffffff"
        Text {
            id: label
            anchors.centerIn: parent
            text: notice.text; color: "#ffffff"
            font.family: Theme.fontUi; font.pixelSize: 13; font.weight: Font.Medium
        }
    }
}
