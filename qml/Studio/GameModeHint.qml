// Game mode has just taken the screen: the keys that leave it, for three seconds.
import QtQuick
import QtQuick.Window

Window {
    id: hint
    objectName: "game-mode-hint"
    required property Window owner
    property string keys: ""
    property bool ready: false
    // The game has the keyboard and mouse: only now are these the keys to press.
    property bool started: false
    property bool lower: false // another notice already has the first line
    property bool told: false
    readonly property alias duration: hide_.interval
    function check() {
        if (told || !ready || !started || !keys) return
        told = true
        hide_.restart()
    }
    onReadyChanged: check()
    onStartedChanged: check()
    onKeysChanged: check()
    visible: owner.visible && hide_.running
    transientParent: owner
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    width: line.implicitWidth + 36; height: 44
    x: owner.x + Math.round((owner.width - width) / 2)
    y: owner.y + (lower ? 70 : 28)
    Timer { id: hide_; interval: 3000 }
    Rectangle {
        anchors.fill: parent; radius: height / 2
        color: "#ef15181e"; border.color: "#42ffffff"
        Row {
            id: line
            anchors.centerIn: parent
            spacing: 12
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("退出游戏模式"); color: "#ffffff"
                font.family: Theme.fontUi; font.pixelSize: 15; font.weight: Font.Medium
            }
            KeyCap { objectName: "game-mode-hint-keys"; anchors.verticalCenter: parent.verticalCenter; text: hint.keys }
            Text {
                objectName: "game-mode-hint-pad"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("或长按手柄 View + Menu"); color: "#c8ffffff"
                font.family: Theme.fontUi; font.pixelSize: 15
            }
        }
    }
}
