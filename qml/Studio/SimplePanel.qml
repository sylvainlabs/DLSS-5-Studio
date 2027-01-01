// 简单 mode of the player's side panel: the AI guide first, then three sliders and the
// day / night switch. Everything it changes is an ordinary setting of the full panel.
import QtQuick
import QtQuick.Layouts
import "RenderSearch.js" as Search

ColumnLayout {
    id: panel
    objectName: "simple-panel"
    property var dialogHost: null
    readonly property bool busy: guidePanel.phase === "running"
    signal topRequested()
    spacing: 10

    readonly property var firstNr: (studio.nrLayers || []).find(l => l.enabled && !l.residualStack) || null
    readonly property var strengths: [
        { label: qsTr("自然"), set: Search.look("natural").start }, { label: qsTr("强化"), set: Search.look("pushed").start },
        { label: qsTr("照片级"), set: Search.look("photo").start }, { label: qsTr("略微夸张"), set: Search.exaggerate(Search.look("photo").start, 0.5) },
        { label: qsTr("最大夸张"), set: Search.exaggerate(Search.look("photo").start, 1) }]
    readonly property var sizes: [{ label: qsTr("最省"), size: 50 }, { label: qsTr("省电"), size: 65 }, { label: qsTr("均衡"), size: 80 },
                                  { label: qsTr("高"), size: 90 }, { label: qsTr("最高"), size: 100 }]
    function nearest(list, value, of) {
        let at = 0
        for (let i = 1; i < list.length; ++i) if (Math.abs(of(list[i]) - value) < Math.abs(of(list[at]) - value)) at = i
        return at
    }
    readonly property int strength: firstNr ? nearest(strengths, firstNr.total !== undefined ? firstNr.total : 1, s => s.set.total) : 0
    // A fixed size (1080p, 1440p…) as a share of the picture, so the slider shows what is really
    // computed: 1080p on a 4K picture is the lowest step, not the highest. Before a source is
    // open the picture is taken to be as large as the screen.
    function sizeShare(l, w, h) {
        if (l.manualSize) return l.sizePercent
        const limit = [1080, 0, 480, 720, 900, 1440, 1080][l.sizePolicy] || 0 // NrSizePolicy; 0: native
        return limit > 0 && w > 0 && h > 0 ? 100 * Math.min(1, limit * 16 / 9 / w, limit / h) : 100
    }
    readonly property bool sourceKnown: studio.sourceWidth > 0 && studio.sourceHeight > 0
    readonly property real share: firstNr ? sizeShare(firstNr, sourceKnown ? studio.sourceWidth : Screen.width * Screen.devicePixelRatio,
                                                      sourceKnown ? studio.sourceHeight : Screen.height * Screen.devicePixelRatio) : 100
    readonly property int quality: nearest(sizes, share, s => s.size)
    readonly property int motion: studio.fgEnabled ? Math.max(2, Math.min(4, Number(studio.fgMultiplier) || 2)) : 1
    function nrLayer() {
        if (!firstNr) studio.addEffect("nr")
        if (!studio.nrEnabled) studio.nrEnabled = true
        return (studio.nrLayers || []).find(l => l.enabled && !l.residualStack) || null
    }
    function setStrength(i) {
        const l = nrLayer()
        if (!l) return
        const set = strengths[i].set
        // The size and the model belong to the quality slider.
        for (const k in set) if (k !== "sizePercent" && k !== "performance") studio.setNrLayerParameter(l.index, k, set[k])
        // The layers after it follow downwards only: "natural" stays natural, and two strong passes stain faces.
        const second = Math.min(1, set.total !== undefined ? set.total : 1)
        for (const x of studio.nrLayers || []) if (x.enabled && !x.residualStack && x.index !== l.index) studio.setNrLayerParameter(x.index, "total", second)
    }
    readonly property var styles: [qsTr("自然写实"), qsTr("影院立体"), qsTr("通透鲜活")]
    readonly property int style: firstNr ? Math.max(0, Math.min(2, Number(firstNr.style) || 0)) : 0
    // The AMD model has no styles.
    readonly property bool styled: !firstNr || firstNr.runtime !== 4
    function setStyle(i) {
        const l = nrLayer()
        if (l) studio.setNrLayerParameter(l.index, "style", i)
    }
    function setQuality(i) {
        if (!nrLayer()) return
        const layers = studio.nrLayers.filter(x => x.enabled && !x.residualStack)
        for (let n = 0; n < layers.length; ++n) {
            const l = layers[n]
            studio.setNrLayerParameter(l.index, "sizePercent", n ? Search.layerSize(n, sizes[i].size) : sizes[i].size) // a choice, not a proposal: up to 100
            studio.setNrLayerParameter(l.index, "performance", sizes[i].size < 80 ? 1 : 0)
        }
    }
    // "Auto 60 fps" presets choose the multiplier themselves: the target is what one gets.
    readonly property int autoFps: {
        const p = studio.pacingProfile || ({}), top = Math.round(studio.displayRefreshHz) || 0
        return p.mode === "cap" ? (top > 1 ? Math.min(p.fps || 60, top) : p.fps || 60) : p.mode === "free" ? top : 0
    }
    function setMotion(m) {
        // Choosing by hand leaves the automatic mode, which would undo the choice.
        if (autoFps > 0) studio.setPacingProfile("manual")
        if (m > 1) {
            // 高 costs 2.6 times 中 and looks the same: too much from 3X on.
            if (m > 2 && studio.fgBackendName === "vfg" && studio.vfgQuality === 2 && !guidePanel.mediumLocked) studio.vfgQuality = 1
            studio.fgMultiplier = m
        }
        studio.fgEnabled = m > 1
    }
    function motionText(m) {
        if (m > 1 && autoFps > 0) return qsTr("自动 · 约 %1 fps").arg(autoFps)
        // 5 and 6 keep every second picture of a 60 FPS program before generating.
        const guess = guidePanel.contentFpsGuess(), halved = m > 1 && (studio.contentRate === 5 || studio.contentRate === 6) && guess >= 55 && guess <= 62
        const fps = halved ? guess / 2 : guess, top = studio.displayRefreshHz > 1 ? studio.displayRefreshHz : 1000
        return m === 1 ? qsTr("原始帧率") : qsTr("%1X · 约 %2 fps").arg(m).arg(Math.round(Math.min(top, fps * m)))
    }

    component Card: Rectangle {
        default property alias content: inner.data
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight + 24
        radius: Theme.rCard
        color: Theme.tint(0.03)
        border.width: 1
        border.color: Theme.stroke
        ColumnLayout { id: inner; x: 12; y: 12; width: parent.width - 24; spacing: 8 }
    }
    component Head: RowLayout {
        property string glyph: ""
        property string text: ""
        Layout.fillWidth: true
        spacing: 8
        VIcon { name: parent.glyph; size: 17; color: Theme.accent }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: parent.text; color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody + 2; font.weight: Font.DemiBold }
    }
    component Step: ColumnLayout {
        id: step
        property string label: ""
        property string valueText: ""
        property string hint: ""
        property int value: 0
        property int from: 0
        property int to: 4
        signal moved(int value)
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Text { Layout.maximumWidth: Math.ceil(implicitWidth); Layout.fillWidth: true; elide: Text.ElideRight; text: step.label; color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; HoverHandler { id: stepHover } }
            VHelp { objectName: step.objectName + "-help"; hoverAlso: stepHover.hovered; text: step.hint }
            Item { Layout.fillWidth: true }
            Text { text: step.valueText; color: Theme.accent; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold }
        }
        VSlider {
            objectName: step.objectName + "-slider"
            Layout.fillWidth: true
            from: step.from; to: step.to; stepSize: 1; editable: false; live: false
            value: step.value
            Accessible.name: step.label
            onMoved: v => { if (Math.round(v) !== step.value) step.moved(Math.round(v)) }
        }
    }

    Card {
        Head { glyph: "sparkles"; text: qsTr("让 AI 帮你选") }
        AutoTunePanel {
            id: guidePanel
            objectName: "simple-guide"
            Layout.fillWidth: true
            guideOnly: true
            dialogHost: panel.dialogHost
            onPhaseChanged: if (phase !== "running") panel.topRequested()
            onGuidePageChanged: panel.topRequested()
        }
    }
    Card {
        visible: !panel.busy
        Head { glyph: "sliders"; text: qsTr("快速调整") }
        ColumnLayout {
            objectName: "simple-style-row"
            visible: panel.styled
            enabled: guidePanel.nrAvailable
            opacity: enabled ? 1 : 0.4
            Layout.fillWidth: true
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Text { Layout.maximumWidth: Math.ceil(implicitWidth); Layout.fillWidth: true; elide: Text.ElideRight; text: qsTr("画面风格"); color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; HoverHandler { id: styleHover } }
                VHelp { hoverAlso: styleHover.hovered; text: qsTr("自然：接近原作。影院：光影更立体。鲜活：颜色更亮") }
                Item { Layout.fillWidth: true }
                Text { objectName: "simple-style-name"; text: qsTr("风格 %1").arg(panel.style); color: Theme.accent; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; font.weight: Font.DemiBold }
            }
            VSeg {
                objectName: "simple-style"
                options: panel.styles.map((name, i) => ({ id: String(i), label: name }))
                current: String(panel.style)
                onPicked: id => panel.setStyle(Number(id))
            }
        }
        Step {
            objectName: "simple-strength"
            enabled: guidePanel.nrAvailable
            hint: qsTr("效果有多明显：越往右越夸张")
            label: qsTr("效果强度"); value: panel.strength; valueText: panel.strengths[panel.strength].label
            onMoved: v => panel.setStrength(v)
        }
        Step {
            objectName: "simple-quality"
            enabled: guidePanel.nrAvailable
            hint: qsTr("NR 计算的画面大小：越高越清晰，也越占显卡")
            label: qsTr("画面质量"); value: panel.quality; valueText: panel.sizes[panel.quality].label
            onMoved: v => panel.setQuality(v)
        }
        Step {
            objectName: "simple-motion"
            enabled: guidePanel.anyFg
            hint: qsTr("在游戏画面之间补出更多画面：更流畅，也更占显卡")
            label: qsTr("流畅度"); from: 1; to: 4; value: panel.motion; valueText: panel.motionText(panel.motion)
            onMoved: v => panel.setMotion(v)
        }
        Text {
            objectName: "simple-now"
            readonly property bool full: studio.gpuUtilization >= 95
            readonly property string hog: studio.gpuHog ?? ""
            visible: studio.running && studio.submitFps > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("现在：%1 fps · 显卡 %2%").arg(Math.round(studio.submitFps)).arg(Math.round(studio.gpuUtilization))
                  + (hog ? "\n" + qsTr("%1 正在大量占用显卡：请关闭或暂停它").arg(hog) : full ? " · " + qsTr("显卡已满，请降低质量或流畅度") : "")
            color: full || hog ? Theme.warn : Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        Text {
            objectName: "simple-relief"
            visible: studio.running && studio.captureRelief === true
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("显卡跟不上：每两张游戏画面只处理一张，保持流畅")
            color: Theme.t2
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
        }
        RowLayout {
            objectName: "simple-eco-row"
            readonly property string state_: studio.ecoState ?? "none"
            visible: state_ !== "none"
            Layout.fillWidth: true
            spacing: 10
            Text { Layout.maximumWidth: Math.ceil(implicitWidth); Layout.fillWidth: true; elide: Text.ElideRight; text: qsTr("节能模式"); color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; HoverHandler { id: ecoHover } }
            VHelp {
                objectName: "simple-eco-note"
                hoverAlso: ecoHover.hovered
                text: parent.state_ === "choice" ? qsTr("改用更轻的模型 B：显卡更省力，人脸细节稍少") : qsTr("只适用于 RTX 50：你的显卡已默认使用模型 B")
            }
            Item { Layout.fillWidth: true }
            VSwitch {
                objectName: "simple-eco"
                enabled: parent.state_ === "choice"
                opacity: enabled ? 1 : 0.4
                checked: parent.state_ === "default" || studio.ecoActive === true
                Accessible.name: qsTr("节能模式")
                onToggled: on => studio.setPreference("ecoMode", on)
            }
        }
        RowLayout {
            objectName: "simple-reuse-row"
            readonly property bool wanted: !!panel.firstNr && panel.firstNr.runtime !== 4
            visible: wanted
            Layout.fillWidth: true
            spacing: 10
            Text { Layout.maximumWidth: Math.ceil(implicitWidth); Layout.fillWidth: true; elide: Text.ElideRight; text: qsTr("NR Boost（自动）"); color: Theme.t1; font.family: Theme.fontUi; font.pixelSize: Theme.fsBody; HoverHandler { id: reuseHover } }
            VHelp {
                hoverAlso: reuseHover.hovered
                text: qsTr("只在显卡跟不上时启用，并逐级加大：先每 4 帧复用 1 帧，再每 3 帧，最多每 2 帧。每升一级都会先看是否够用。") + "\n" + qsTr("中间帧可能缺少部分增强，画面会闪烁，30 fps 左右时尤其明显。") + (studio.nrReuseMode > 0 && studio.nrReuseStatus ? "\n" + studio.nrReuseStatus : "")
            }
            Item { Layout.fillWidth: true }
            VSwitch {
                objectName: "simple-reuse"
                checked: studio.nrReuseMode > 0
                Accessible.name: qsTr("NR Boost（自动）")
                onToggled: on => studio.nrReuseMode = on ? 1 : 0
            }
        }
    }
    Card {
        visible: !panel.busy
        RowLayout {
            Layout.fillWidth: true
            Head { glyph: "eye"; text: qsTr("光线自适应") }
            VSwitch { objectName: "simple-daynight"; checked: !!(studio.dayNight || ({})).enabled; onToggled: on => studio.setDayNightOption("enabled", on) }
        }
        DayNightPanel { pairReady: guidePanel.renderReady && guidePanel.phase === "setup"; onPairRequested: { panel.topRequested(); guidePanel.startAim("pair") } visible: !!(studio.dayNight || ({})).enabled; Layout.fillWidth: true }
    }
}
