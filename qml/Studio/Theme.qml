// Design tokens. Three palettes under 设置 → 外观 → 界面配色:
//   * "light"   (default): warm paper, white cards, deep green, one orange action colour;
//   * "console": the same in dark: charcoal, mint green, the same orange action colour;
//   * "studio":  the rainbow flag over a dark ground, one of its colours per tile.
// Each palette brings its own accent and corner radius, so there is one choice to make.
//   * "tiles":   black and green, a wall of tiles on the home page;
//   * "duo":     light grey with red and blue, one row of large squares;
//   * "wide":    deep blue, the home page shows one thing at a time over the whole window.
pragma Singleton
import QtQuick

QtObject {
    // --- palette ------------------------------------------------------------
    property string paletteName: "light"
    readonly property bool studio: paletteName === "studio"
    readonly property bool rainbow: studio
    // The six colours of the flag, and the text colour that reads on each.
    readonly property var flag: ["#D91C2B", "#FF8400", "#FFDD00", "#00853F", "#1B5FDB", "#8E30B0"]
    readonly property var flagInk: ["#FFFFFF", "#1F0E00", "#1C1400", "#FFFFFF", "#FFFFFF", "#FFFFFF"]
    readonly property bool night: paletteName === "console"
    readonly property bool tiles: paletteName === "tiles"
    readonly property bool duo: paletteName === "duo"
    readonly property bool wide: paletteName === "wide"
    readonly property bool light: !studio && !night && !tiles && !wide // light surfaces: "light" and "duo"
    readonly property bool dark: !light
    // The home page of the three console-like palettes has its own layout (ConsoleHome.qml).
    readonly property bool consoleHome: tiles || duo || wide
    // One value per palette; the last three fall back to the grey or the paper one.
    function pick(paper, black, grey, tile, two, big) {
        return tiles ? (tile !== undefined ? tile : grey) : wide ? (big !== undefined ? big : grey)
             : duo ? (two !== undefined ? two : paper) : night ? black : studio ? grey : paper
    }

    // --- surfaces -----------------------------------------------------------
    readonly property color card: pick("#FFFFFF", "#1D2126", "#211C2A", "#1F231F", "#FFFFFF", "#22232B")
    readonly property color card2: pick("#F4F7EF", "#252A30", "#2A2436", "#282D28", "#F5F5F5", "#2B2C35")
    readonly property color card3: pick("#E3E9DA", "#323841", "#393147", "#363D36", "#E2E2E2", "#383A44")
    readonly property color popover: pick("#FFFFFF", "#22272D", "#251F2F", "#1B1F1B", "#FFFFFF", "#1B1C25")
    readonly property color dialog: pick("#FBFCF8", "#1A1E23", "#1C1825", "#171A17", "#FBFBFB", "#171821")
    readonly property color stroke: pick(tint(0.10), tint(0.08), tint(0.08))
    readonly property color stroke2: pick(tint(0.18), tint(0.16), tint(0.16))
    readonly property color bgOuter: pick("#EDF1E6", "#121519", "#110D18", "#101210", "#EBEBEB", "#0B0C17")
    readonly property color bgMid: pick("#F1F4EB", "#171A1F", "#17121F", "#131613", "#EFEFEF", "#12131D")
    readonly property color bgInner: pick("#F6F8F1", "#1D2126", "#1E1927", "#1A1E1A", "#F5F5F5", "#1A1B24")
    readonly property color videoBlack: "#000000"

    // Ink-tinted translucent overlay for hovers, tracks, dividers and selection rings.
    function tint(a) {
        return duo ? Qt.rgba(0.176, 0.176, 0.176, a) : light ? Qt.rgba(0.055, 0.137, 0.114, a)
             : night ? Qt.rgba(0.92, 0.96, 1.0, a) : Qt.rgba(1, 1, 1, a)
    }

    // Neutral surfaces some components spell out (the node canvas, pills, overlays), given
    // as a dark grey and moved to the palette's own neutral.
    function shade(r, g, b, a) {
        const alpha = a === undefined ? 1 : a
        if (light) {
            const v = Math.max(216, Math.min(252, Math.round(252 - (r + g + b) / 3 * 0.55)))
            if (duo) return Qt.rgba(v / 255, v / 255, v / 255, alpha)
            return Qt.rgba(Math.max(0, v - 5) / 255, v / 255, Math.max(0, v - 10) / 255, alpha)
        }
        return night ? Qt.rgba(r / 255, Math.min(255, g + 4) / 255, Math.min(255, b + 1) / 255, alpha)
                       : Qt.rgba(Math.min(255, r + 9) / 255, Math.min(255, g + 13) / 255, Math.min(255, b + 11) / 255, alpha)
    }

    // --- top dock & floating playback bar tokens ----------------------------
    readonly property color dockBg: pick("#FFFFFF", "#1D2126", "#211C2A", "#171A17", "#FFFFFF", "#171821")
    readonly property color dockBorder: pick("#D5DDCA", "#363C45", "#40374E", "#363D36", "#CFCFCF", "#3E404B")
    readonly property color dockInd: pick("#DDEBE2", "#2B4A44", "#49365F", "#107C10", "#D5EEF5", "#383A44")
    readonly property color dockHover: tint(0.07)
    readonly property color dockFg: pick("#10241E", "#F1F4F6", "#F7F3FC", "#FFFFFF", "#2D2D2D", "#FFFFFF")

    // Bar borders are pre-blended to high opacity against barBg because QML Rectangle
    // draws its border directly over the transparent window surface.
    readonly property color barBg: pick(Qt.rgba(0.984, 0.988, 0.973, 0.96), Qt.rgba(0.094, 0.106, 0.122, 0.94), Qt.rgba(0.106, 0.086, 0.137, 0.94), Qt.rgba(0.082, 0.094, 0.082, 0.95), Qt.rgba(0.98, 0.98, 0.98, 0.96), Qt.rgba(0.082, 0.086, 0.122, 0.95))
    readonly property color barBorder: pick(Qt.rgba(0.835, 0.867, 0.792, 0.96), Qt.rgba(0.21, 0.24, 0.27, 0.94), Qt.rgba(0.25, 0.21, 0.31, 0.94), Qt.rgba(0.21, 0.24, 0.21, 0.94), Qt.rgba(0.80, 0.80, 0.80, 0.96), Qt.rgba(0.25, 0.26, 0.31, 0.94))
    readonly property color barPlayBg: pick(action, action, action, "#107C10", "#E60012", "#FFFFFF")
    readonly property color barPlayFg: pick(actionInk, actionInk, actionInk, "#FFFFFF", "#FFFFFF", "#0B0C17")
    readonly property color seekFill: accent
    readonly property color seekThumb: "#FFFFFF"
    readonly property color seekThumbBorder: light ? accent : "transparent"

    // --- text (t2 and t3 keep 4.5:1 or more on every surface above) ---------
    readonly property color t1: pick("#10241E", "#F1F4F6", "#F7F3FC", "#FFFFFF", "#2D2D2D", "#FFFFFF")
    readonly property color t2: pick(Qt.rgba(0.063, 0.141, 0.118, 0.78), Qt.rgba(0.949, 0.969, 0.937, 0.70), Qt.rgba(0.949, 0.953, 0.953, 0.72), Qt.rgba(1, 1, 1, 0.76), Qt.rgba(0.176, 0.176, 0.176, 0.86), Qt.rgba(1, 1, 1, 0.78))
    readonly property color t3: pick(Qt.rgba(0.063, 0.141, 0.118, 0.66), Qt.rgba(0.949, 0.969, 0.937, 0.56), Qt.rgba(0.949, 0.953, 0.953, 0.62), Qt.rgba(1, 1, 1, 0.64), Qt.rgba(0.176, 0.176, 0.176, 0.76), Qt.rgba(1, 1, 1, 0.68))

    // --- accent and state -------------------------------------------------
    readonly property color accent: pick("#0C6B58", "#5FD0B0", "#D3A6FF", "#7BD66C", "#00739B", "#7DC1FF")
    readonly property color accentInk: pick("#FFFFFF", "#06231B", "#1B1027", "#0B2A08", "#FFFFFF", "#0B0C17")
    readonly property color accentSoft: Qt.rgba(accent.r, accent.g, accent.b, light ? 0.12 : 0.15)
    readonly property color accentGlow: Qt.rgba(accent.r, accent.g, accent.b, light ? 0.24 : 0.32)
    // The one thing to press on a screen (primary buttons).
    readonly property color action: pick("#FF6A3D", "#FF6A3D", "#FFDD00", "#107C10", "#E60012", "#FFFFFF")
    readonly property color actionInk: pick("#2B0F04", "#2B0F04", "#1C1400", "#FFFFFF", "#FFFFFF", "#0B0C17")
    readonly property string logoImage: "logo.png"
    readonly property color ok: pick("#15803D", "#4ADE80", "#5BD08A")
    readonly property color okGlow: Qt.rgba(ok.r, ok.g, ok.b, 0.15)
    readonly property color warn: pick("#A85A00", "#F5C84B", "#F5D06B")
    readonly property color warnGlow: Qt.rgba(warn.r, warn.g, warn.b, 0.15)
    readonly property color err: pick("#C62828", "#FF6B6B", "#FF7068")
    readonly property color errGlow: Qt.rgba(err.r, err.g, err.b, 0.15)
    readonly property color exp: pick("#6D3BD1", "#B79BFF", "#B9A5F5")
    readonly property color expSoft: Qt.rgba(exp.r, exp.g, exp.b, 0.14)

    // Platform face-button accents are shared by the diagram and key reference.
    readonly property color padCross: "#6F9BE8"
    readonly property color padCircle: "#E86A6F"
    readonly property color padTriangle: "#4CC6A0"
    readonly property color padSquare: "#D58BD1"
    readonly property color padA: "#5CBF6A"
    readonly property color padB: "#E35B50"
    readonly property color padX: "#4C8DE6"
    readonly property color padY: "#E9C341"

    // --- geometry ---------------------------------------------------------
    readonly property int rWindow: 8
    readonly property int rCard: pick(14, 14, 14, 8, 6, 18)
    readonly property int rCtl: pick(9, 9, 9, 4, 6, 14)

    // --- motion (--spring / --spring-soft / --out) ------------------------
    property bool reduced: false
    function d(ms) { return reduced ? 0 : ms }

    readonly property int durFast: 150
    readonly property int durNormal: 240
    readonly property int durSlow: 450
    function linearEasing(stops) {
        var out = []
        for (var i = 1; i < stops.length; ++i) {
            var a = stops[i - 1], b = stops[i]
            out.push(a[0] + (b[0] - a[0]) / 3, a[1] + (b[1] - a[1]) / 3,
                     a[0] + (b[0] - a[0]) * 2 / 3, a[1] + (b[1] - a[1]) * 2 / 3,
                     b[0], b[1])
        }
        return out
    }
    readonly property var spring: linearEasing([
        [0, 0], [0.0105, 0.009], [0.021, 0.035], [0.044, 0.141], [0.129, 0.723],
        [0.167, 0.938], [0.202, 1.017], [0.24, 1.043],
        [0.441, 0.99], [0.607, 1.001], [1, 1]])
    readonly property var springSoft: linearEasing([
        [0, 0], [0.016, 0.02], [0.032, 0.08], [0.075, 0.3], [0.17, 0.84],
        [0.25, 1.01], [0.31, 1.025], [0.45, 1.004], [1, 1]])
    readonly property var easeOut: [0.2, 0.8, 0.2, 1.0, 1.0, 1.0]

    // --- type (--f-ui / --f-mono and the .h1/.h2/.h3 scale) ---------------
    // Noto Sans SC and Segoe UI Variable are not on every Windows; a missing family would leave the
    // choice, and the holes in it, to Qt.
    readonly property var families: Qt.fontFamilies()
    readonly property string fontZh: families.indexOf("Noto Sans SC") >= 0 ? "Noto Sans SC" : "Microsoft YaHei UI"
    readonly property string textFace: families.indexOf("Segoe UI Variable Text") >= 0 ? "Segoe UI Variable Text" : "Segoe UI"
    readonly property string fontUi: Qt.uiLanguage === "ja" ? "Yu Gothic UI"
                                   : Qt.uiLanguage === "ko" ? "Malgun Gothic"
                                   : Qt.uiLanguage === "zh-TW" ? "Microsoft JhengHei UI" :
                                     Qt.uiLanguage.startsWith("zh") ? fontZh : textFace
    readonly property var axesDemiBold: ({ "wght": 600 })
    readonly property var axesMedium: ({ "wght": 500 })
    readonly property string fontMono: "Consolas"
    readonly property real fsEyebrow: 11
    readonly property real fsSmall: 11.5
    readonly property real fsBody: 12.5
    readonly property real fsH3: 15
    readonly property real fsH2: 18
    readonly property real fsH1: 26

    // --- component metrics from the CSS -----------------------------------
    readonly property int ctlHeight: 32
    readonly property int rowMinHeight: 38
    readonly property int switchWidth: 34
    readonly property int switchHeight: 20
    readonly property int switchKnob: 14
    readonly property int sliderKnob: 13
    readonly property int tagHeight: 20
    readonly property int dialogWidth: 640
    readonly property int popoverMinWidth: 220
}
