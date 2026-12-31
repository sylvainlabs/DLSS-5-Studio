// A small "i": the explanation shows on hover, on a click and with Space or Enter.
import QtQuick
import QtQuick.Controls
import "Keyboard.js" as K

Item {
    id: help
    property string text: ""
    property bool pinned: false
    // Also show while the pointer is on this item (a row's label).
    property bool hoverAlso: false
    readonly property bool open: visible && text.length > 0 && (pinned || hover.hovered || hoverAlso)
    visible: text.length > 0
    implicitWidth: 16
    implicitHeight: 16
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: help.text
    Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
    Keys.onPressed: event => K.activate(event, () => help.pinned = !help.pinned)
    onActiveFocusChanged: if (!activeFocus) pinned = false
    VIcon {
        anchors.centerIn: parent
        name: "info"; size: 13
        color: help.open ? Theme.accent : Theme.t3
    }
    HoverHandler { id: hover; margin: 5; cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (!hovered) help.pinned = false }
    TapHandler { margin: 5; onTapped: help.pinned = !help.pinned }
    // Built only while it is wanted: the settings pages hold hundreds of these.
    property bool wanted: false
    Timer { interval: 300; running: help.open && !help.wanted; onTriggered: help.wanted = true }
    onOpenChanged: if (!open) wanted = false
    Loader {
        active: help.wanted
        sourceComponent: ToolTip {
            id: tip
            parent: help
            visible: true
            y: help.height + 6
            x: (help.width - width) / 2
            margins: 8
            padding: 10
            width: Math.min(340, metrics.implicitWidth + 21)
            closePolicy: Popup.NoAutoClose
            Text { id: metrics; visible: false; text: help.text; font: content.font }
            contentItem: Text {
                id: content
                text: help.text
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsSmall
                wrapMode: Text.Wrap
            }
            background: Rectangle { radius: 9; color: Theme.card3; border.width: 1; border.color: Theme.stroke2 }
        }
    }
}
