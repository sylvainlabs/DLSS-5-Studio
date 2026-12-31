// 流畅: the live stutter analysis, the automatic correction and what helps.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: panel
    signal tabRequested(string id)
    readonly property var state: studio.stutter || ({ phase: "off" })
    readonly property var limit: studio.gameLimit || ({})
    readonly property bool live: state.phase !== "off"
    readonly property bool limited: Number(limit.fps) > 0
    readonly property color tone: state.phase === "rough" ? Theme.warn : state.phase === "some" ? Theme.t2 : state.phase === "smooth" ? Theme.ok : Theme.t3
    property var history: []
    readonly property int span: 180
    function refresh() { if (visible) { history = studio.stutterHistory(span); graph.requestPaint() } }
    onVisibleChanged: refresh()
    Connections { target: studio; ignoreUnknownSignals: true; function onStutterChanged() { panel.refresh() } }
    spacing: 8
    StutterWords { id: words }
    component Note: Text {
        Layout.fillWidth: true
        color: Theme.t2
        font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }

    VGroup {
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 10
            spacing: 8
            Rectangle { width: 9; height: 9; radius: 5; color: panel.tone; Layout.alignment: Qt.AlignVCenter }
            Text {
                objectName: "stutter-line"
                Layout.fillWidth: true
                text: words.line(panel.state)
                color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
            }
        }
        Note {
            objectName: "stutter-why"
            visible: text !== ""
            text: words.why(panel.state) === "" ? "" : qsTr("原因：%1").arg(words.why(panel.state))
                  + (panel.state.since > 5 ? " · " + qsTr("已持续 %1 秒").arg(Math.round(panel.state.since)) : "")
            color: panel.state.phase === "rough" ? Theme.warn : Theme.t2
        }
        // The game's frame rate over the last three minutes; a mark below for every second that stuttered.
        Canvas {
            id: graph
            objectName: "stutter-graph"
            Layout.fillWidth: true
            Layout.preferredHeight: 92
            visible: panel.history.length > 1
            onWidthChanged: requestPaint()
            Connections { target: Theme; ignoreUnknownSignals: true; function onAccentChanged() { graph.requestPaint() } }
            onPaint: {
                const g = getContext("2d"), h = panel.history, w = width, base = height - 14
                g.reset()
                let top = Number(panel.state.targetFps) || 0
                for (const s of h) top = Math.max(top, s.fps)
                top = Math.max(10, top) * 1.12
                const x = i => w - (h.length - 1 - i) * w / (panel.span - 1), y = v => 4 + (base - 4) * (1 - v / top)
                g.strokeStyle = String(Theme.stroke); g.lineWidth = 1
                g.beginPath(); g.moveTo(0, base + 0.5); g.lineTo(w, base + 0.5)
                if (panel.state.targetFps > 0) { g.moveTo(0, Math.round(y(panel.state.targetFps)) + 0.5); g.lineTo(w, Math.round(y(panel.state.targetFps)) + 0.5) }
                g.stroke()
                g.strokeStyle = String(Theme.accent); g.lineWidth = 2; g.lineJoin = "round"
                g.beginPath()
                let open = false
                for (let i = 0; i < h.length; ++i) {
                    if (!(h[i].fps > 0)) { open = false; continue } // a pause is a gap
                    if (open) g.lineTo(x(i), y(h[i].fps)); else g.moveTo(x(i), y(h[i].fps))
                    open = true
                }
                g.stroke()
                g.fillStyle = String(Theme.warn)
                const bar = Math.max(1.5, w / panel.span - 1)
                for (let i = 0; i < h.length; ++i) if (h[i].hitches > 0) g.fillRect(x(i) - bar, base + 3, bar, Math.min(11, 3 + 2 * h[i].hitches))
            }
        }
        RowLayout {
            visible: graph.visible
            Layout.fillWidth: true
            Rectangle { width: 12; height: 2; color: Theme.accent }
            Note { Layout.fillWidth: false; text: qsTr("游戏帧率") }
            Item { width: 6 }
            Rectangle { width: 4; height: 9; color: Theme.warn }
            Note { text: qsTr("卡顿") }
            Note { Layout.fillWidth: false; text: qsTr("最近 3 分钟"); color: Theme.t3 }
        }
        GridLayout {
            visible: panel.live
            Layout.fillWidth: true
            Layout.topMargin: 8
            Layout.bottomMargin: 10
            columns: 3
            rowSpacing: 8
            columnSpacing: 10
            component Fact: ColumnLayout {
                property string name
                property string value
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                spacing: 0
                Text { text: parent.value; color: Theme.t1; font.family: Theme.fontMono; font.pixelSize: Theme.fsBody }
                Text { Layout.fillWidth: true; text: parent.name; color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11; wrapMode: Text.WordWrap }
            }
            function percent(v) { return v >= 0 ? Math.round(v) + " %" : "—" }
            Fact { name: qsTr("游戏"); value: panel.state.gameFps > 0 ? Number(panel.state.gameFps).toFixed(1) : "—" }
            Fact { name: qsTr("显示"); value: panel.state.shownFps > 0 ? Math.round(panel.state.shownFps) : "—" }
            Fact { name: qsTr("显卡"); value: parent.percent(panel.state.gpu) }
            Fact { name: qsTr("游戏占用"); value: parent.percent(panel.state.gpuGame) }
            Fact { name: qsTr("增强占用"); value: parent.percent(panel.state.gpuSelf) }
            Fact { name: qsTr("其他程序"); value: parent.percent(panel.state.gpuOther) }
        }
    }

    VGroup {
        VRow {
            label: qsTr("自动修正卡顿")
            hint: qsTr("一次只试一项，测量 20 秒，有效才保留，否则恢复原样。画质设置不会改动。")
            VSwitch { objectName: "stutter-auto"; checked: panel.state.auto !== false; onToggled: on => studio.setStutterAuto(on) }
        }
        Note {
            objectName: "stutter-trying"
            visible: !!panel.state.trying && panel.state.trying !== "none"
            text: qsTr("正在测试：%1").arg(words.steps[panel.state.trying] || "")
            color: Theme.accent
            bottomPadding: 8
        }
        Repeater {
            model: panel.state.done || []
            Note {
                required property var modelData
                text: (modelData.kept ? qsTr("有效，已保留：%1") : qsTr("无效，已恢复：%1")).arg(words.steps[modelData.step] || "")
                color: modelData.kept ? Theme.ok : Theme.t2
                bottomPadding: 6
            }
        }
        VButton {
            objectName: "stutter-retry"
            visible: !!panel.state.exhausted || (panel.state.done || []).length > 0
            text: qsTr("重新测试")
            onClicked: studio.retryStutterFix()
        }
    }

    VGroup {
        visible: advice.count > 0
        Text { Layout.topMargin: 10; text: qsTr("建议"); color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold }
        Repeater {
            id: advice
            objectName: "stutter-advice"
            model: words.advice(panel.state, panel.limited)
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 8
                Note { text: "•  " + parent.modelData.text; bottomPadding: 8 }
                VButton { objectName: "stutter-limit"; visible: parent.modelData.id === "limit"; text: qsTr("设置"); onClicked: panel.tabRequested("fg") }
            }
        }
    }
}
