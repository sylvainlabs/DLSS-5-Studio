import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

// Fullscreen performance panel over the picture (Main.qml: the Home quick panel).
// A video cover (main.cpp syncVideoCovers) that refreshes only on the bridge's own
// notifications. It stays an on-demand panel: with a cover up for a whole session
// the chain took about 0.4 ms more GPU time and DXGI frame statistics were mostly
// missing (RTX 5080, 1440p), so F10 keeps the engine's in-swapchain overlay.
Rectangle {
    id: panel
    objectName: "fullscreen-timing-panel"
    readonly property bool videoCover: true
    readonly property real coverRadius: radius
    property bool expanded: true
    property real maximumHeight: 600
    signal closeRequested()
    height: Math.min(panel.maximumHeight, body.implicitHeight + 22)
    radius: 12
    color: Theme.card
    border.color: Theme.stroke2

    // Compact frame-generation backend names (product names, not translated).
    readonly property var fgShortNames: ({ vfg: "VFG", dlss: "DLSS", xess: "XeSS", fsr3: "FSR 3", fsr4: "FSR 4",
                                           anr: "ANR", amdfrc: "AMD FRC", rife: "RIFE" })
    readonly property string dedupText: {
        const mode = Number(studio.contentRate || 0)
        if (mode === 6) return "60→30 · " + qsTr("固定")
        if (mode === 5) return "60→30"
        return mode >= 1 && mode <= 4 ? qsTr("自动") : qsTr("关")
    }
    readonly property bool fgNotRunning: studio.fgEnabled === true && studio.running === true
                                         && studio.applying !== true && studio.fgActive === false
    readonly property string fgText: {
        if (studio.fgEnabled !== true) return qsTr("关")
        const name = panel.fgShortNames[studio.fgBackendName] || ""
        const rate = Number(studio.fgMultiplier || 0) + "X"
        return (name.length > 0 ? name + " " : "") + rate
    }
    // Why the requested multiplier is not what reaches the screen: its own wrapped
    // line, since the engine's badge text is longer than the value column.
    readonly property string fgNote: studio.fgEnabled !== true ? ""
        : studio.running === true && studio.sourceKind !== "image" && Number(studio.compareMode || 0) !== 0 ? qsTr("对比时补帧暂停，关闭对比后恢复")
        : (studio.fgEffectiveBadge || "").length > 0 ? studio.fgEffectiveBadge
        : panel.fgNotRunning ? qsTr("未生效") : ""
    // Requested but not in effect, e.g. while the XeSS SDK schedules presentation itself.
    readonly property bool lowLatencyNotRunning: studio.nvidiaLowLatency > 0 && studio.running === true
                                                 && studio.applying !== true && studio.nvidiaLowLatencyActive === false
    // Enhancement chain total (the engine's merged same-frame mean, never a sum of
    // stage percentiles) against the per-source-frame budget.
    readonly property bool totalKnown: studio.chainTotalMsKnown === true
    readonly property real totalFraction: totalKnown && studio.stageBudgetMs > 0 ? studio.chainTotalMs / studio.stageBudgetMs : -1
    readonly property string totalText: !totalKnown ? "—"
        : studio.chainTotalMs.toFixed(1) + " / " + (studio.stageBudgetMs > 0 ? studio.stageBudgetMs.toFixed(1) : "—") + " ms"
    readonly property color totalTone: totalFraction < 0 ? Theme.t2
        : totalFraction < 0.7 ? Theme.ok : totalFraction < 1.0 ? Theme.warn : Theme.err

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }
    Flickable {
        id: scroll
        anchors.fill: parent
        anchors.margins: 11
        contentWidth: width
        contentHeight: body.implicitHeight
        clip: true
        interactive: contentHeight > height
        ScrollBar.vertical: VScrollBar { policy: ScrollBar.AsNeeded }
        ColumnLayout {
            id: body
            width: scroll.width - (scroll.interactive ? 10 : 0)
            spacing: 5
            RowLayout {
                Layout.fillWidth: true
                // Mouse only: a focused button would keep Space/Enter and Tab from the
                // playback and enhancement shortcuts.
                VButton {
                    objectName: "timing-panel-expand"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    activeFocusOnTab: false
                    // The short title: the longer 性能与耗时 elides in Russian at 330 px.
                    text: qsTr("性能") + (panel.expanded ? "  ▾" : "  ▸")
                    onClicked: panel.expanded = !panel.expanded
                }
                VButton {
                    objectName: "timing-panel-close"
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.min(implicitWidth, Math.max(0, body.width * 0.58))
                    activeFocusOnTab: false
                    text: qsTr("%1 关闭").arg(studio.gameMode ? studio.shortcuts.gamePanel : "Home")
                    onClicked: panel.closeRequested()
                }
            }
            StatRow {
                objectName: "hud-submit"
                // Our submitted frames per second (XeSS: the SDK's): never display refresh.
                label: studio.submitFpsLabel
                value: studio.submitFpsKnown ? studio.submitFps.toFixed(1) : "—"
            }
            StatRow {
                objectName: "hud-scanout"
                label: qsTr("上屏")
                value: studio.scanoutFpsKnown ? studio.scanoutFps.toFixed(1) : "—"
                tone: studio.scanoutFpsKnown ? Theme.ok : Theme.t2
                tip: studio.scanoutFpsHint
            }
            StatRow {
                objectName: "hud-stutter"
                readonly property var state: studio.stutter || ({})
                visible: !!state.phase && state.phase !== "off"
                label: qsTr("流畅度")
                value: stutterWords.line(state)
                tone: state.phase === "rough" ? Theme.warn : state.phase === "smooth" ? Theme.ok : Theme.t2
                tip: stutterWords.why(state)
                StutterWords { id: stutterWords }
            }
            StatRow {
                objectName: "hud-low"
                label: qsTr("1% low")
                value: studio.scanoutLowFpsKnown ? studio.scanoutLowFps.toFixed(1) : "—"
                tip: studio.scanoutLowFpsHint
            }
            StatRow {
                objectName: "hud-capture"
                // Only a capture card reports a callback rate; streams and screens don't.
                visible: studio.sourceKind === "capture"
                label: qsTr("采集")
                value: studio.captureFps > 0 ? studio.captureFps.toFixed(1) : "—"
            }
            StatRow {
                objectName: "hud-dedup"
                visible: studio.isCapture === true
                label: qsTr("去重", "hud")
                value: panel.dedupText
            }
            StatRow {
                objectName: "hud-fg"
                label: qsTr("补帧")
                value: panel.fgText
                tone: studio.fgEnabled !== true ? Theme.t2 : panel.fgNote.length > 0 ? Theme.warn : Theme.t1
            }
            Text {
                objectName: "hud-fg-note"
                Layout.fillWidth: true
                visible: panel.fgNote.length > 0
                text: panel.fgNote
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignRight
                color: Theme.warn
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsSmall
            }
            StatRow {
                objectName: "hud-total"
                label: qsTr("处理耗时")
                value: panel.totalText
                tone: panel.totalTone
                tip: studio.fgEnabled === true && studio.fgBackendName === "xess" ? qsTr("不含 XeSS SDK 内部的补帧耗时") : ""
            }
            StatRow {
                objectName: "hud-low-latency"
                visible: studio.nvidiaLowLatencyAvailable === true
                label: qsTr("英伟达低延迟")
                value: !(studio.nvidiaLowLatency > 0) ? qsTr("关") : panel.lowLatencyNotRunning ? qsTr("未生效") : qsTr("开")
                tone: panel.lowLatencyNotRunning ? Theme.warn : Theme.t1
                tip: panel.lowLatencyNotRunning ? studio.presentationStatus : ""
            }
            ProPerfOrbs {
                objectName: "hud-orbs"
                Layout.alignment: Qt.AlignHCenter
                // Each orb is as wide as its label, so the row cannot shrink: a panel too
                // narrow for it (a small window, a docked controller panel) leaves it out
                // rather than letting it set the column's minimum width. The rows above
                // carry the same chain and budget numbers.
                visible: panel.expanded && implicitWidth <= scroll.width - 10
                size: Math.max(32, Math.min(44, (body.width - 40) / 3))
                spacing: 6
            }
            Text {
                visible: panel.expanded
                // Fills and wraps: a fixed-width line here set the column's minimum width
                // and pushed every row out of a narrow panel.
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: studio.stageBudgetMs > 0 ? qsTr("源帧预算 %1 ms").arg(studio.stageBudgetMs.toFixed(2)) : qsTr("源帧预算 —")
                color: Theme.t2
                font.family: Theme.fontMono
                font.pixelSize: Theme.fsSmall
            }
            VEyebrow { visible: panel.expanded; Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideRight; text: qsTr("GPU · 平均 / P95") }
            Repeater {
                model: panel.visible && panel.expanded ? studio.stageTimings.length : 0
                delegate: TimingRow {
                    required property int index
                    readonly property var timing: studio.stageTimings[index] || ({})
                    label: timing.label || ""
                    value: timing.measured ? timing.ms.toFixed(2) + " / " + timing.p95.toFixed(2) + " ms" : "—"
                }
            }
            VEyebrow { visible: panel.expanded; Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideRight; text: qsTr("CPU · P95") }
            Repeater {
                model: panel.visible && panel.expanded ? studio.cpuTimings.length : 0
                delegate: TimingRow {
                    required property int index
                    readonly property var timing: studio.cpuTimings[index] || ({})
                    label: timing.label || ""
                    value: timing.measured ? timing.p95.toFixed(2) + " ms" : "—"
                }
            }
        }
    }
    // One labelled value: label left, value right in the mono font.
    component StatRow: RowLayout {
        id: stat
        property string label
        property string value
        property color tone: Theme.t1
        property string tip: ""
        readonly property alias labelItem: statLabel
        readonly property alias valueItem: statValue
        Layout.fillWidth: true
        spacing: 8
        Text {
            id: statLabel
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: stat.label
            elide: Text.ElideRight
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
            HoverHandler { id: statHover }
            ToolTip.visible: statHover.hovered && stat.tip.length > 0
            ToolTip.text: stat.tip
        }
        Text {
            id: statValue
            // The column's width, not the row's own: binding to the row the layout is
            // sizing makes it rearrange recursively and overflow narrow panels.
            Layout.maximumWidth: (stat.parent ? stat.parent.width : 0) * 0.62
            text: stat.value
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignRight
            color: stat.tone
            font.family: Theme.fontMono
            font.pixelSize: Theme.fsSmall
        }
    }
    component TimingRow: RowLayout {
        required property string label
        required property string value
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: parent.label
            elide: Text.ElideRight
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsSmall
        }
        Text {
            Layout.minimumWidth: 0
            elide: Text.ElideRight
            text: parent.value
            color: Theme.t1
            font.family: Theme.fontMono
            font.pixelSize: Theme.fsSmall
        }
    }
}
