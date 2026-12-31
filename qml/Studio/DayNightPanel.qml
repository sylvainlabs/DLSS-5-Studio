// 光线自适应: follows the brightness of the game picture. Automatic keeps the settings in use and
// holds the shadows back in dark scenes; or a preset for bright and one for dark scenes.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: panel
    readonly property var state: studio.dayNight || ({})
    readonly property var choices: (studio.presets || []).filter(p => !p.nodeMode).map(p => ({ id: p.name, label: p.name }))
    readonly property bool measuring: Number(state.brightness) >= 0
    signal pairRequested()
    property bool pairReady: false
    readonly property bool automatic: state.mode !== "presets"
    spacing: 6
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        VSeg {
            objectName: "daynight-mode"
            Layout.fillWidth: true
            options: [{ id: "auto", label: qsTr("自动") }, { id: "presets", label: qsTr("两个预设") }]
            current: panel.automatic ? "auto" : "presets"
            onPicked: id => studio.setDayNightOption("mode", id)
        }
        VHelp {
            objectName: "daynight-explain"
            visible: panel.automatic
            text: qsTr("保留你现在的设置，只在画面变暗时减少阴影的提亮，避免发灰的白雾。")
        }
    }
    VRow {
        visible: panel.automatic
        label: qsTr("暗部保护")
        hint: qsTr("数值越高，黑暗场景的黑色越深。脸部和灯光保持增强效果。")
        value: Math.round(panel.state.strength || 70) + "%"
        VSlider { objectName: "daynight-strength"; implicitWidth: 110; from: 10; to: 100; stepSize: 5; defaultValue: 70; value: panel.state.strength || 70; onMoved: v => studio.setDayNightOption("strength", v) }
    }
    VButton {
        objectName: "daynight-find-pair"
        visible: !panel.automatic
        iconName: "sparkles"
        text: qsTr("让 AI 挑选搭配")
        enabled: panel.pairReady
        onClicked: panel.pairRequested()
    }
    VRow {
        visible: !panel.automatic
        label: qsTr("明亮场景的预设")
        VSelect {
            objectName: "daynight-day"
            title: qsTr("明亮场景的预设"); options: panel.choices
            value: panel.state.day || qsTr("请选择")
            onPicked: id => studio.setDayNightOption("day", id)
        }
    }
    VRow {
        visible: !panel.automatic
        label: qsTr("黑暗场景的预设")
        VSelect {
            objectName: "daynight-night"
            title: qsTr("黑暗场景的预设"); options: panel.choices
            value: panel.state.night || qsTr("请选择")
            onPicked: id => studio.setDayNightOption("night", id)
        }
    }
    VRow {
        visible: !panel.automatic
        label: qsTr("柔和过渡")
        hint: qsTr("明暗之间按画面亮度逐渐混合两个预设；关闭后直接切换。")
        VSwitch { objectName: "daynight-smooth"; checked: panel.state.smooth !== false; onToggled: on => studio.setDayNightOption("smooth", on) }
    }
    Text {
        objectName: "daynight-obstacle"
        Layout.fillWidth: true
        visible: !panel.automatic && panel.state.smooth !== false && !!panel.state.ready && (panel.state.obstacle || "").length > 0
        text: qsTr("这两个预设无法柔和过渡：%1。将直接切换。").arg(panel.state.obstacle || "")
        color: Theme.warn
        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    VRow {
        label: qsTr("亮度分界")
        hint: qsTr("比它暗算黑暗场景，比它亮算明亮场景。把镜头对着昏暗场景，参考下面的实时亮度来调。")
        value: Math.round(panel.state.threshold || 22) + "%"
        VSlider { objectName: "daynight-threshold"; implicitWidth: 110; from: 5; to: 60; stepSize: 1; value: panel.state.threshold || 22; onMoved: v => studio.setDayNightOption("threshold", v) }
    }
    VRow {
        label: qsTr("过渡时间")
        hint: panel.automatic ? qsTr("画面变亮或变暗后，用多久跟上。") : qsTr("柔和过渡用多久完成；直接切换时，是新的明暗要持续多久才切换。")
        value: Math.round(panel.state.delay || 4) + " s"
        VSlider { objectName: "daynight-delay"; implicitWidth: 110; from: 1; to: 30; stepSize: 1; value: panel.state.delay || 4; onMoved: v => studio.setDayNightOption("delay", v) }
    }
    DayNightWords { id: words }
    RowLayout {
        visible: words.active
        Layout.fillWidth: true
        spacing: 8
        Rectangle { width: 8; height: 8; radius: 4; color: words.colour; Layout.alignment: Qt.AlignVCenter }
        Text {
            objectName: "daynight-live"
            Layout.fillWidth: true
            text: words.line
            color: Theme.t1
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall; font.weight: Font.Medium
            wrapMode: Text.WordWrap
        }
    }
    Text {
        objectName: "daynight-status"
        Layout.fillWidth: true
        text: !panel.measuring ? qsTr("窗口或屏幕采集运行时才能测量画面亮度。")
              : !panel.state.ready ? qsTr("请选择两个预设 · 当前亮度 %1%").arg(Math.round(panel.state.brightness))
              : panel.state.enabled && !panel.automatic ? qsTr("当前亮度 %1% · 黑暗预设占比 %2%").arg(Math.round(panel.state.brightness)).arg(Math.round(100 * (panel.state.weight || 0)))
              : qsTr("当前亮度 %1%").arg(Math.round(panel.state.brightness))
        color: Theme.t2
        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
}
