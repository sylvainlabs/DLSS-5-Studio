// Professional-view reusable presentation component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

Item {
    id: orb
    property real fraction: 0
    property bool known: false
    property string value: "—"
    property string label: ""
    property string tip: ""
    // A limit on the ring, 0 to 1; below 0: none. Drawn in red once it has been crossed.
    property real mark: -1
    property bool markHit: false
    readonly property real shownMark: mark < 0 ? -1 : Math.round(Math.min(1, mark) * 200) / 200
    onShownMarkChanged: if (orb.visible) ring.requestPaint()
    onMarkHitChanged: if (orb.visible) ring.requestPaint()
    property int size: 56
    // Compact (the node page's 40px bar): no label under the ring; the
    // tooltip names the orb instead.
    property bool showLabel: true
    readonly property color tone: !known ? Theme.tint(0.25)
                                : fraction < 0.7 ? Theme.ok : fraction < 1.0 ? Theme.warn : Theme.err
    implicitWidth: Math.max(size, labelText.implicitWidth)
    implicitHeight: showLabel ? size + 4 + labelText.implicitHeight : size
    // The ring is only a few dozen pixels across. Sub-percent changes do
    // not add visible information; the numeric label retains full precision.
    readonly property real shown: Math.round(telemetry.value * 100) / 100
    VTelemetryValue {
        id: telemetry
        targetValue: orb.known ? Math.min(1, Math.max(0, orb.fraction)) : 0
        animate: orb.visible && !Theme.reduced && (!studio.paused || (typeof vyTest !== "undefined" && vyTest.disablePausedUiIdle === true))
        duration: 600
    }
    onShownChanged: if (orb.visible) ring.requestPaint()
    onToneChanged: if (orb.visible) ring.requestPaint()
    onVisibleChanged: if (orb.visible) ring.requestPaint()
    // Layout footprint of the ring: always orb.size square, so rows of orbs
    // keep their spacing and the label sits where it always has.
    Item {
        id: ringBox
        width: orb.size; height: orb.size
        anchors.horizontalCenter: parent.horizontalCenter
    }
    // Lightweight dual-stroke halo replaces expensive CPU shadowBlur=8 on Canvas.
    readonly property real glowPad: 4
    Connections { target: Theme; function onPaletteNameChanged() { if (orb.visible) ring.requestPaint() } }
    Canvas {
        id: ring
        width: orb.size + orb.glowPad * 2; height: width
        anchors.centerIn: ringBox
        onPaint: {
            const c = getContext("2d"); c.reset()
            const r = orb.size / 2 - 4, cx = width / 2, cy = height / 2
            c.lineWidth = 5; c.lineCap = "round"
            c.strokeStyle = Theme.tint(Theme.light ? 0.11 : 0.08)
            c.beginPath(); c.arc(cx, cy, r, 0, Math.PI * 2); c.stroke()
            if (orb.shown > 0.001) {
                const startA = -Math.PI / 2, endA = startA + Math.PI * 2 * orb.shown
                c.save()
                c.globalAlpha = 0.22
                c.lineWidth = 9
                c.strokeStyle = orb.tone
                c.beginPath(); c.arc(cx, cy, r, startA, endA); c.stroke()
                c.restore()
                c.lineWidth = 5
                c.strokeStyle = orb.tone
                c.beginPath(); c.arc(cx, cy, r, startA, endA); c.stroke()
            }
            if (orb.shownMark >= 0) {
                // A notch across the ring, on a gap of the panel's colour so it reads on any tone.
                const a = -Math.PI / 2 + Math.PI * 2 * orb.shownMark, x = Math.cos(a), y = Math.sin(a)
                const line = (from, to, w, colour) => {
                    c.lineCap = "butt"; c.lineWidth = w; c.strokeStyle = colour
                    c.beginPath(); c.moveTo(cx + x * from, cy + y * from); c.lineTo(cx + x * to, cy + y * to); c.stroke()
                }
                line(r - 4, r + 4, 6, Theme.card)
                line(r - 5, r + 6, 2.5, orb.markHit ? Theme.err : Theme.t1)
            }
        }
    }
    readonly property bool splitMs: orb.size < 54 && orb.value.endsWith("ms") && orb.value.length >= 5
    Text {
        visible: !orb.splitMs
        anchors.centerIn: ringBox
        width: Math.max(16, orb.size - 16)
        horizontalAlignment: Text.AlignHCenter
        text: orb.value
        color: orb.known ? Theme.t1 : Theme.t3
        font.family: Theme.fontMono
        font.pixelSize: orb.size >= 50 ? 11 : 9
        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
    }
    Column {
        visible: orb.splitMs
        anchors.centerIn: ringBox
        width: Math.max(16, orb.size - 14)
        spacing: -2
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: orb.splitMs ? orb.value.slice(0, -2) : ""
            color: orb.known ? Theme.t1 : Theme.t3
            font.family: Theme.fontMono
            font.pixelSize: orb.size >= 44 ? 10 : 9
            font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "ms"
            color: Theme.t3
            font.family: Theme.fontMono
            font.pixelSize: 8
        }
    }
    Text {
        id: labelText
        visible: orb.showLabel
        anchors.top: ringBox.bottom; anchors.topMargin: 4
        anchors.horizontalCenter: parent.horizontalCenter
        text: orb.label
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: 10
    }
    HoverHandler { id: orbHover }
    ToolTip.visible: orbHover.hovered && (orb.tip.length > 0 || !orb.showLabel)
    ToolTip.text: (orb.showLabel ? "" : orb.label + "：") + orb.tip
}
