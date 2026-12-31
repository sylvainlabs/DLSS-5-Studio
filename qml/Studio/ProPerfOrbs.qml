// Professional-view reusable presentation component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

RowLayout {
    id: orbsRow
    property int size: 56
    property bool showLabels: true
    signal diagnosticsRequested()
    spacing: 10
    // Share of the budget from which 3X / 4X frame generation steps down by itself.
    readonly property bool reduceKnown: (studio.fgReduceAtMs ?? -1) > 0 && studio.stageBudgetMs > 0
    readonly property real reduceAt: reduceKnown ? studio.fgReduceAtMs / studio.stageBudgetMs : -1
    readonly property bool reducedNow: studio.fgReducedNow === true
    readonly property string reduceTip: !reduceKnown ? ""
        : "\n" + (reducedNow ? qsTr("补帧倍率已自动降低：超过了 %1 ms 的标记（预算的 %2%）。") : qsTr("环上的标记：超过 %1 ms（预算的 %2%），补帧倍率会自动降低。"))
            .arg(studio.fgReduceAtMs.toFixed(1)).arg(Math.round(reduceAt * 100))
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: orbsRow.diagnosticsRequested() }
    ProPerfOrb {
        objectName: "perf-orb-chain"
        size: parent.size
        showLabel: parent.showLabels
        known: studio.chainTotalMsKnown && studio.stageBudgetMs > 0
        fraction: known ? studio.chainTotalMs / studio.stageBudgetMs : 0
        mark: orbsRow.reduceAt
        markHit: orbsRow.reducedNow
        value: studio.chainTotalMsKnown ? studio.chainTotalMs.toFixed(1) + "ms" : "—"
        label: qsTr("处理耗时")
        tip: qsTr("增强链最近一秒平均耗时，环 = 占单帧时间预算") + (studio.stageBudgetMs > 0 ? " " + studio.stageBudgetMs.toFixed(1) + " ms" : "") + qsTr(" 的比例 · 点击打开性能诊断") + orbsRow.reduceTip
    }
    ProPerfOrb {
        objectName: "perf-orb-gpu"
        size: parent.size
        showLabel: parent.showLabels
        known: studio.gpuUtilizationKnown
        fraction: studio.gpuUtilization / 100
        value: known ? Math.round(studio.gpuUtilization) + "%" : "—"
        label: qsTr("GPU 占用")
        tip: qsTr("Windows GPU 引擎占用率（") + (studio.gpuMonitorName || qsTr("全部显卡")) + qsTr("），每秒采样；可在「设置 → 性能」更换监控显卡 · 点击打开性能诊断")
    }
    // How much of one source frame's time the enhancement chain uses (the plan's
    // "负载预算 = 耗时 / 预算"). It used to show output fps / target fps, which
    // reads 100% whenever the output keeps up, however light the load.
    ProPerfOrb {
        objectName: "perf-orb-budget"
        size: parent.size
        showLabel: parent.showLabels
        known: studio.chainTotalMsKnown && studio.stageBudgetMs > 0
        fraction: known ? studio.chainTotalMs / studio.stageBudgetMs : 0
        mark: orbsRow.reduceAt
        markHit: orbsRow.reducedNow
        value: known ? Math.round(studio.chainTotalMs / studio.stageBudgetMs * 100) + "%" : "—"
        label: qsTr("负载预算")
        tip: qsTr("增强链 GPU 耗时占单帧时间预算（") + studio.stageBudgetMs.toFixed(1)
             + qsTr(" ms）的比例；超过 100% 就跟不上源帧率。当前状态：") + studio.runStatus + qsTr(" · 点击打开性能诊断") + orbsRow.reduceTip
    }
    // Quieter than the rings: a plain figure, only while a live picture is measured.
    Item {
        id: addedDelay
        objectName: "perf-added-delay"
        readonly property real ms: studio.addedDelayMs ?? -1
        readonly property real p95: studio.addedDelayP95Ms ?? -1
        // 0 low (up to 50 ms), 1 medium (up to 110 ms), 2 high. The limits are where delay
        // alone takes the ITU-T G.1072 rating (delay-sensitive games) under R 90 (53 ms) and
        // R 80 (110 ms). 3 ms of slack each way, so a value on the limit does not blink.
        property int level: 0
        onMsChanged: {
            if (ms < 0) { level = 0; return }
            const up = ms > 113 ? 2 : ms > 53 ? 1 : 0, down = ms > 107 ? 2 : ms > 47 ? 1 : 0
            level = Math.max(up, Math.min(level, down))
        }
        readonly property color shade: [Theme.ok, Theme.warn, Theme.err][level]
        visible: ms >= 0
        implicitWidth: Math.max(delayValue.implicitWidth, delayLabel.implicitWidth)
        implicitHeight: delayValue.implicitHeight + delayLabel.implicitHeight
        Layout.alignment: Qt.AlignVCenter
        Text {
            id: delayValue
            objectName: "perf-added-delay-value"
            anchors.horizontalCenter: parent.horizontalCenter
            text: "+" + Math.round(addedDelay.ms) + " ms"
            color: addedDelay.shade
            font.family: Theme.fontMono
            font.pixelSize: orbsRow.size >= 50 ? 11 : 10
        }
        Text {
            id: delayLabel
            anchors.top: delayValue.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("附加延迟")
            color: Theme.t3
            font.family: Theme.fontUi
            font.pixelSize: 9
        }
        HoverHandler { id: delayHover }
        ToolTip.visible: delayHover.hovered
        ToolTip.text: qsTr("本软件增加的延迟：从采集到画面到送去显示，最近一秒平均 %1 ms，P95 %2 ms。不含游戏自身和显示器的延迟。")
            .arg(addedDelay.ms.toFixed(1)).arg(addedDelay.p95 >= 0 ? addedDelay.p95.toFixed(1) : "—")
            + "\n" + qsTr("绿色：50 ms 以内。黄色或橙色：50 到 110 ms。红色：超过 110 ms。界限按 ITU-T G.1072 模型计算（对延迟敏感的游戏）。")
    }
}
