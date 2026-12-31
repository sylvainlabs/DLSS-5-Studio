// One wish of the guided setup (引导): a large tick box, its explanation behind the "i".
import QtQuick

Rectangle {
    id: tile
    property string label: ""
    property string hint: ""
    property bool checked: false
    signal toggled(bool on)
    implicitHeight: words.implicitHeight + 24
    radius: Theme.rCtl
    color: checked ? Theme.accentSoft : hover.hovered ? Theme.tint(0.06) : Theme.card3
    border.width: activeFocus ? 2 : 1
    border.color: checked || activeFocus ? Theme.accent : Theme.stroke
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: label
    Accessible.description: hint
    Accessible.checked: checked
    Accessible.onToggleAction: tile.toggled(!tile.checked)
    Keys.onSpacePressed: tile.toggled(!tile.checked)
    Rectangle {
        id: box
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 20; height: 20
        radius: Math.min(6, Theme.rCtl)
        color: tile.checked ? Theme.accent : "transparent"
        border.width: tile.checked ? 0 : 2
        border.color: Theme.t3
        VIcon { anchors.centerIn: parent; visible: tile.checked; name: "check"; size: 14; color: Theme.card }
    }
    Column {
        id: words
        anchors.left: box.right; anchors.leftMargin: 12
        anchors.right: help.left; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text { width: parent.width; wrapMode: Text.WordWrap; text: tile.label; color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold }
    }
    VHelp { id: help; objectName: "wish-help"; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: tile.hint }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { gesturePolicy: TapHandler.WithinBounds; 
        // The "i" explains; it does not tick.
        onTapped: point => { if (point.position.x < help.x - 6) tile.toggled(!tile.checked) }
    }
}
