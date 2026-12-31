import QtQuick
import QtTest
import Studio

Item {
    id: root
    width: 960; height: 600
    VBackdrop { id: backdrop; anchors.fill: parent }

    TestCase {
        name: "Palettes"
        when: windowShown
        function cleanup() { Theme.paletteName = "light" }
        function lum(c) {
            const f = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
            return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b)
        }
        function over(top, base) {
            return Qt.rgba(top.r * top.a + base.r * (1 - top.a), top.g * top.a + base.g * (1 - top.a), top.b * top.a + base.b * (1 - top.a), 1)
        }
        function ratio(top, base) {
            const a = lum(over(top, base)), b = lum(base)
            return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05)
        }
        function test_unknown_palette_is_light() {
            Theme.paletteName = "dusk"
            verify(Theme.light && !Theme.night && !Theme.studio)
        }
        function test_rainbow_tiles_are_readable() {
            Theme.paletteName = "studio"
            verify(Theme.rainbow && !Theme.light)
            compare(Theme.flag.length, 6); compare(Theme.flagInk.length, 6)
            for (let i = 0; i < 6; ++i) {
                verify(ratio(Qt.color(Theme.flagInk[i]), Qt.color(Theme.flag[i])) >= 4.5, "flag colour " + i)
                // The same tile under the mouse.
                verify(ratio(Qt.color(Theme.flagInk[i]), Qt.lighter(Theme.flag[i], 1.12)) >= 3, "hovered " + i)
            }
            Theme.paletteName = "console"; verify(!Theme.rainbow && !Theme.light)
        }
        function test_own_background_appears_with_every_theme() {
            const make = Qt.createComponent("Studio", "VBackdrop")
            const item = createTemporaryObject(make, null, { width: 400, height: 300 }); verify(item)
            const own = findChild(item, "own-background"); verify(own); verify(!own.visible)
            const picture = String(Qt.createComponent("Studio", "VBackdrop").url).replace("VBackdrop.qml", "home-tiles.jpg")
            studio.backgroundImage = picture
            tryCompare(own, "visible", true)
            for (const name of ["light", "console", "studio", "tiles", "duo", "wide"]) {
                Theme.paletteName = name; verify(own.visible, name)
                compare(findChild(item, "rainbow-stripe").visible, name === "studio")
            }
            studio.backgroundImage = ""; tryCompare(own, "visible", false)
        }
        function test_contrast_data() { return [{ tag: "light" }, { tag: "console" }, { tag: "studio" }, { tag: "tiles" }, { tag: "duo" }, { tag: "wide" }] }
        function test_contrast(data) {
            Theme.paletteName = data.tag
            const paper = data.tag === "light" || data.tag === "duo"
            compare(Theme.light, paper)
            for (const base of ["bgOuter", "card", "card2", "card3", "popover", "dialog"])
                for (const ink of ["t1", "t2", "t3"])
                    verify(ratio(Theme[ink], Theme[base]) >= 4.5, data.tag + " " + ink + " on " + base + " " + ratio(Theme[ink], Theme[base]).toFixed(2))
            for (const ink of ["accent", "ok", "warn", "err", "exp"])
                verify(ratio(Theme[ink], Theme.card) >= 4.5, data.tag + " " + ink + " " + ratio(Theme[ink], Theme.card).toFixed(2))
            verify(ratio(Theme.accentInk, Theme.accent) >= 4.5)
            verify(ratio(Theme.actionInk, Theme.action) >= 4.5)
            waitForRendering(backdrop)
            const shot = grabImage(backdrop)
            compare(shot.alpha(200, 120), 255)
            verify(paper ? shot.red(200, 120) > 210 : shot.red(200, 120) < 80)
        }
    }
}
