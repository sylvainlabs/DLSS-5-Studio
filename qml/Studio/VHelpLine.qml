// One short line in place of an explanation paragraph; the text itself is in the tooltip.
import QtQuick
import QtQuick.Layouts

RowLayout {
    id: line
    property string text: ""
    property string label: qsTr("说明")
    visible: text.length > 0
    spacing: 4
    VHelp { text: line.text; hoverAlso: over.hovered }
    Text {
        text: line.label
        color: Theme.t3
        font.family: Theme.fontUi; font.pixelSize: 11
        HoverHandler { id: over }
    }
    Item { Layout.fillWidth: true }
}
