// First start: choose the look before anything else. A tile applies at once behind the
// card; 设置 → 外观 offers the same choice later.
import QtQuick
import QtQuick.Controls

Item {
    id: root
    objectName: "first-theme"
    // Nothing saved yet, or a palette that no longer exists.
    readonly property bool needed: ["light", "console", "studio", "tiles", "duo", "wide"].indexOf((studio.preferences || ({})).palette || "") < 0
    property bool allowed: true
    property bool open: false
    function check() { if (needed && allowed) open = true }
    onAllowedChanged: check()
    Component.onCompleted: check()
    visible: open && allowed
    function finish() {
        if (needed) studio.setPreference("palette", "wide")
        open = false
    }
    Rectangle { anchors.fill: parent; color: "#000000"; opacity: Theme.light ? 0.28 : 0.45 }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: wheel => wheel.accepted = true }
    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 760)
        height: Math.min(root.height - 72, body.implicitHeight + 60 + done.height)
        radius: Theme.rCard
        color: Theme.dialog
        border.width: 1
        border.color: Theme.stroke2
        Flickable {
            id: scroll
            anchors.fill: parent
            anchors.margins: 24
            anchors.bottomMargin: 24 + done.height + 12
            contentHeight: body.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            // In the margin of the card: over the content it crossed the theme tiles.
            ScrollBar.vertical: VScrollBar {
                parent: card
                anchors.right: parent.right; anchors.rightMargin: 4
                anchors.top: scroll.top; anchors.bottom: scroll.bottom
            }
            Column {
                id: body
                width: parent.width
                spacing: 8
                Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("选择你喜欢的界面风格"); color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: 24; font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("点一个就能看到效果，之后随时可以在「设置 → 外观」里更换。"); color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: 14 }
                ThemePicker { width: parent.width + 24; x: -12 }
            }
        }
        // Outside the scrolling part: always in sight, however small the window.
        VButton {
            id: done
            objectName: "first-theme-done"
            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 24
            primary: true
            text: qsTr("开始使用")
            onClicked: root.finish()
        }
    }
}
