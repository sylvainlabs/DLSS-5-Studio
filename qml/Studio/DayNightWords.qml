// 光线自适应 in words: what it does to the picture and what the detection does.
import QtQuick
import "DayNightText.js" as Words

QtObject {
    property var state: studio.dayNight || ({})
    readonly property var words: ({
        bright: qsTr("明亮场景 · 你的设置保持原样"), dark: qsTr("黑暗场景 · 阴影提亮减少 %1%"),
        day: qsTr("明亮场景：%1"), night: qsTr("黑暗场景：%1"), mix: qsTr("混合：%1 %2% + %3 %4%"),
        toDay: qsTr("%1 秒后切换到明亮场景"), toNight: qsTr("%1 秒后切换到黑暗场景"),
        active: qsTr("检测中"), moving: qsTr("过渡中"), measuring: qsTr("正在测量"), paused: qsTr("测试期间暂停"),
        nosource: qsTr("等待画面"), unready: qsTr("请选择两个预设")
    })
    readonly property bool active: !!state.enabled
    readonly property string preset: Words.preset(state, words)
    readonly property string phase: Words.phase(state, words)
    readonly property string line: Words.line(state, words)
    readonly property color colour: ["active"].indexOf(state.phase) >= 0 ? Theme.ok : ["moving", "pending", "measuring"].indexOf(state.phase) >= 0 ? "#8FA8FF" : Theme.t3
}
