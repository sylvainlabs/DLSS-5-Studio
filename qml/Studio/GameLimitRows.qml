// The captured game's own frame rate limit: in the frame generation tab and in the window picker.
// It works with frame generation off as well.
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: limitBox
    objectName: "game-limit"
    spacing: 6
    readonly property var limit: studio.gameLimit || ({})
    readonly property bool limited: Number(limit.fps) > 0
    readonly property bool own: limit.next === "own"
    property int wanted: 30
    property bool warned: false
    readonly property string target: limitBox.limit.target || ""
    component Note: Text {
        Layout.fillWidth: true
        color: Theme.t2
        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
    // On for this game: in force while it is captured, gone afterwards.
    readonly property bool on: Number(limit.remembered) > 0
    onTargetChanged: { later.stop(); wanted = on ? limitBox.limit.remembered : 30; warned = false }
    function apply() {
        if (own && !limitBox.limit.understood && !warned) { warned = true; return }
        later.stop(); studio.setGameLimit(wanted, warned); warned = false
    }
    function choose(fps) { wanted = fps; if (on) later.restart() }
    Timer { id: later; objectName: "limit-later"; interval: 400; onTriggered: limitBox.apply() }
    Component.onDestruction: if (later.running) apply()
    VRow {
        label: qsTr("限制游戏帧率")
        hint: qsTr("用于没有自带 30 或 60 FPS 选项的游戏。只作用于所选窗口的游戏：开始捕获时应用，停止捕获或关闭本软件时取消。")
        VSwitch {
            objectName: "limit-on"
            checked: limitBox.on || limitBox.warned
            enabled: limitBox.target !== "" && (limitBox.on || !(limitBox.own && limitBox.limit.antiCheat))
            Accessible.name: qsTr("限制游戏帧率")
            onToggled: on => { if (on) limitBox.apply(); else { later.stop(); limitBox.warned = false; studio.setGameLimit(0) } }
        }
    }
    VRow {
        label: qsTr("目标帧率")
        value: limitBox.wanted + " FPS"
        VSlider { objectName: "limit-fps"; implicitWidth: 110; from: 20; to: 165; stepSize: 1; defaultValue: 30; value: limitBox.wanted; onMoved: v => limitBox.choose(Math.round(v)) }
    }
    VSeg {
        objectName: "limit-quick"
        Layout.fillWidth: true
        options: [30, 40, 60, 90, 120].map(v => ({ id: String(v), label: String(v) }))
        current: String(limitBox.wanted)
        onPicked: id => limitBox.choose(Number(id))
    }
    VRow {
        label: qsTr("限制方式")
        VSelect {
            objectName: "limit-method"
            title: qsTr("限制方式")
            options: [{ id: "auto", label: qsTr("自动") }, { id: "riva", label: "RivaTuner" }, { id: "own", label: qsTr("内置") }]
            value: (options.find(o => o.id === limitBox.limit.choice) || options[0]).label
            onPicked: id => { limitBox.warned = false; studio.setGameLimitMethod(id) }
        }
    }
    RowLayout {
        visible: !limitBox.limit.rivaRunning && limitBox.limit.choice !== "own"
        Layout.fillWidth: true
        spacing: 8
        Note { text: limitBox.limit.rivaInstalled ? qsTr("RivaTuner 已安装，但没有运行。") : qsTr("未安装 RivaTuner。它是免费的，推荐使用。") }
        VButton { objectName: "limit-riva"; text: limitBox.limit.rivaInstalled ? qsTr("打开 RivaTuner") : qsTr("下载页面"); onClicked: studio.openRivaTuner() }
    }
    Note {
        objectName: "limit-warning"
        visible: limitBox.own && limitBox.target !== ""
        text: limitBox.limit.antiCheat ? qsTr("检测到反作弊（%1）：内置限制已停用，否则你的账号可能被封禁。请使用 RivaTuner 或游戏自带的选项。").arg(limitBox.limit.antiCheat)
                                    : qsTr("警告：内置限制会在游戏中加载一个小模块。请勿用于带反作弊的游戏或在线游戏，账号可能被封禁。")
        color: Theme.warn
        bottomPadding: 6
    }
    Note {
        objectName: "limit-state"
        text: limitBox.target === "" ? qsTr("请先选择一个游戏窗口。")
            : limitBox.limit.busy ? qsTr("正在应用…")
            : limitBox.limited ? qsTr("%1 已限制在 %2 FPS（%3）").arg(limitBox.target).arg(limitBox.limit.fps).arg(limitBox.limit.method === "riva" ? "RivaTuner" : qsTr("内置"))
            : limitBox.limit.error === "declined" ? qsTr("Windows 的授权被拒绝，没有任何更改。")
            : limitBox.limit.error === "elevated" ? qsTr("游戏以管理员身份运行，内置限制无法使用。请改用 RivaTuner。")
            : limitBox.limit.error === "noHook" ? qsTr("内置限制不支持这个游戏（Vulkan 或 OpenGL）。请改用 RivaTuner。")
            : limitBox.limit.error === "antiCheat" ? ""
            : limitBox.limit.error ? qsTr("限制没有生效，游戏保持原样。")
            : limitBox.on && !limitBox.limit.active ? qsTr("开始捕获时，%1 会被限制在 %2 FPS。").arg(limitBox.target).arg(limitBox.wanted)
            : qsTr("%1 没有限制").arg(limitBox.target)
        visible: text !== ""
        color: limitBox.limited ? Theme.ok : limitBox.limit.error ? Theme.warn : Theme.t2
        bottomPadding: 6
    }
    Note {
        objectName: "limit-global"
        visible: Number(limitBox.limit.global) > 0
        text: qsTr("RivaTuner 的全局配置（Global）把所有程序限制在 %1 FPS，DLSS 5 Studio 忽略它，但游戏不会。请在 RivaTuner 中把它改回 0。").arg(limitBox.limit.global)
        color: Theme.warn
        bottomPadding: 6
    }
    VButton {
        objectName: "limit-understood"
        visible: limitBox.warned
        Layout.bottomMargin: 10
        primary: true
        text: qsTr("我了解风险，应用")
        onClicked: limitBox.apply()
    }
}
