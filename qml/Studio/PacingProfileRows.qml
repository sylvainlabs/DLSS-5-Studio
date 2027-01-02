// FPS 模式: free (up to the display refresh) or capped; the multiplier follows the game.
import QtQuick
import QtQuick.Layouts
import "FpsTarget.js" as Target

ColumnLayout {
    id: rows
    property var backend: studio
    readonly property var state: rows.backend.pacingProfile || ({ mode: "manual" })
    readonly property bool active: state.mode === "free" || state.mode === "cap"
    readonly property real game: Number(state.game || 0)
    spacing: 0
    VRow {
        label: qsTr("FPS 模式")
        hint: qsTr("自由：补到显示器刷新率。上限：稳定在你选的帧率。两种都会实测游戏帧率、逐对选择倍率、修正不均匀的帧节奏。手动：恢复你之前的设置。")
        VSeg {
            objectName: "pacing-mode"
            options: [{ id: "manual", label: qsTr("手动") }, { id: "free", label: qsTr("自由") }, { id: "cap", label: qsTr("上限") }]
            current: rows.state.mode || "manual"
            onPicked: id => rows.backend.setPacingProfile(id)
        }
    }
    VRow {
        visible: rows.state.mode === "cap"
        label: qsTr("帧率上限")
        VSelect {
            objectName: "pacing-cap"
            title: qsTr("帧率上限")
            options: Target.targets(rows.backend.displayRefreshHz).map(v => ({ id: String(v), label: v + " fps" }))
            value: (rows.state.fps || 60) + " fps"
            onPicked: id => rows.backend.setPacingProfile("cap", Number(id))
        }
    }
    Loader {
        active: rows.state.mode === "cap" && (rows.backend.gameLimit || {}).rivaInstalled === false
        visible: active
        Layout.fillWidth: true
        sourceComponent: AfterburnerNotice { backend: rows.backend }
    }
    VRow {
        objectName: "pacing-measured"
        visible: rows.active && rows.game > 0
        label: qsTr("游戏实测")
        hint: qsTr("把游戏限制在以下帧率时节奏最均匀：%1").arg((rows.state.exact || []).map(e => Number(e.fps).toFixed(1).replace(".0", "") + " (" + e.multiplier + "X)").join(" · "))
        Text {
            text: qsTr("%1 → %2 fps").arg(rows.game.toFixed(1)).arg(Math.round(rows.state.target || 0))
            color: Theme.t1
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
    }
}
