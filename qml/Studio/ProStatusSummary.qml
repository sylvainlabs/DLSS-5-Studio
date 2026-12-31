// Professional-view reusable presentation component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

GridLayout {
    id: summaryRoot
    property bool compact: false
    readonly property DayNightWords dayNight: DayNightWords {}
    readonly property string optionsLine: (dayNight.active ? [qsTr("光线自适应：%1").arg(dayNight.line)] : []).concat(
        studio.runOptions.length > 0 ? [qsTr("已开启：%1").arg(studio.runOptions.join("；"))] : []).join("  |  ")
    property int maximumStatusLines: compact ? 1 : (optionsLine !== "" ? 1 : 2)
    columns: compact ? 2 : 1
    columnSpacing: 12
    rowSpacing: 2
    Text {
        objectName: "run-active-options"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: summaryRoot.compact ? Math.min(implicitWidth, Math.max(0, summaryRoot.width * 0.55)) : -1
        Layout.maximumWidth: summaryRoot.compact ? Math.min(implicitWidth, Math.max(0, summaryRoot.width * 0.55)) : Infinity
        visible: summaryRoot.optionsLine !== ""
        text: summaryRoot.optionsLine
        color: Theme.t2
        font.family: Theme.fontUi
        font.pixelSize: 11
        wrapMode: Text.NoWrap
        maximumLineCount: 1
        elide: Text.ElideRight
        HoverHandler { id: optionsHover }
        ToolTip.visible: optionsHover.hovered
        ToolTip.delay: 400
        ToolTip.text: text
    }
    ProStatusLight {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: summaryRoot.compact ? Math.max(0, summaryRoot.width * 0.45) : -1
        maximumLines: summaryRoot.maximumStatusLines
    }
}
