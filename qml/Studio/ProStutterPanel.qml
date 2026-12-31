// 流畅: the live stutter analysis, a test that ends in a recommendation, and what helps.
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

    // Nothing here changes by itself: the test puts everything back and only Apply keeps something.
    VGroup {
        id: fix
        readonly property var test: panel.state.test || ({ phase: "idle" })
        readonly property bool running: test.phase === "baseline" || test.phase === "trying"
        readonly property bool done: test.phase === "done"
        readonly property var recommended: test.recommended || []
        VRow {
            label: qsTr("修正卡顿")
            hint: qsTr("逐项测试并测量，结束后全部恢复原样，再给出推荐设置。测试期间请继续玩。画质设置不会改动。")
            VButton {
                objectName: "stutter-test"
                primary: !fix.running && !(fix.done && fix.recommended.length > 0)
                enabled: panel.live
                text: fix.running ? qsTr("停止测试") : fix.done ? qsTr("重新测试") : qsTr("开始测试")
                onClicked: { if (fix.running) studio.stopStutterTest(); else studio.startStutterTest() }
            }
        }
        Rectangle {
            objectName: "stutter-progress"
            visible: fix.running
            Layout.fillWidth: true
            Layout.topMargin: 4; Layout.bottomMargin: 4
            implicitHeight: 5; radius: 3
            color: Theme.tint(0.09)
            Rectangle { width: parent.width * Math.max(0, Math.min(1, Number(fix.test.progress) || 0)); height: parent.height; radius: 3; color: Theme.accent }
        }
        Note {
            objectName: "stutter-trying"
            visible: fix.running
            text: (fix.test.phase === "baseline" || !words.steps[fix.test.step] ? qsTr("正在测量…") : qsTr("正在测试：%1").arg(words.steps[fix.test.step]))
                  + " · " + qsTr("剩余约 %1 秒").arg(Math.round(Number(fix.test.left) || 0))
            color: Theme.accent
            bottomPadding: 8
        }
        Repeater {
            model: fix.running || fix.done ? fix.test.tried || [] : []
            Note {
                required property var modelData
                text: (modelData.helped ? qsTr("有帮助：%1") : qsTr("没有帮助：%1")).arg(words.steps[modelData.step] || "")
                color: modelData.helped ? Theme.ok : Theme.t3
                bottomPadding: 4
            }
        }
        Note {
            objectName: "stutter-nothing"
            visible: fix.done && fix.recommended.length === 0
            text: fix.test.smooth ? qsTr("画面已经流畅，无需修改。") : qsTr("没有一项明显有效，设置保持原样。请看下面的建议。")
            bottomPadding: 10
        }
        Text {
            visible: fix.done && fix.recommended.length > 0
            Layout.topMargin: 6
            text: qsTr("推荐设置")
            color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold
        }
        Note {
            objectName: "stutter-recommended"
            visible: fix.done && fix.recommended.length > 0
            text: fix.recommended.map(id => "•  " + (words.steps[id] || id)).join("\n")
            color: Theme.t1
        }
        Note {
            objectName: "stutter-gain"
            visible: fix.done && fix.recommended.length > 0 && !!fix.test.before && !!fix.test.after
            text: visible ? qsTr("每分钟卡顿：之前 %1，之后 %2").arg(Math.round(fix.test.before.perMinute)).arg(Math.round(fix.test.after.perMinute)) : ""
        }
        VButton {
            objectName: "stutter-apply"
            visible: fix.done && fix.recommended.length > 0
            Layout.topMargin: 6
            Layout.bottomMargin: 10
            primary: true
            enabled: !fix.test.applied
            text: fix.test.applied ? qsTr("已应用") : qsTr("应用")
            onClicked: studio.applyStutterTest()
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
