import QtQuick
import QtTest
import Studio

Item {
    id: host
    width: 760; height: 900
    property string dialog: ""
    property real motionScale: 1
    property var gamePanel: null
    function close() { host.dialog = "" }
    ScreenSourceDialog { id: dlg; dialogHost: host }

    TestCase {
        name: "ScreenSource"
        when: windowShown
        function cleanup() {
            host.dialog = ""; studio.screenPreview = {}; studio.setScreenOption("range", ""); studio.setScreenOption("hdrwin", false); studio.setScreenOption("kind", 0)
            wait(50); studio.screenCalls = []
        }
        function test_the_preview_runs_only_while_the_dialog_is_open() {
            host.dialog = "screen"
            tryVerify(() => studio.screenCalls.indexOf(true) >= 0)
            host.dialog = ""
            tryVerify(() => studio.screenCalls[studio.screenCalls.length - 1] === false)
        }
        function test_the_preview_shows_the_picture_or_says_why_not() {
            host.dialog = "screen"; wait(700)
            const box = findChild(dlg, "screen-preview"), image = findChild(dlg, "screen-preview-image")
            verify(box); verify(box.visible); verify(box.width > 300); verify(!image.visible)
            studio.screenPreview = { state: "picture", width: 1920, height: 1080, url: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==" }
            tryCompare(image, "visible", true); tryCompare(image, "status", Image.Ready)
            studio.screenPreview = { state: "minimized" }
            tryCompare(image, "visible", false)
        }
        function test_the_game_mode_switch_is_centred_in_its_frame() {
            host.dialog = "screen"; wait(700)
            const sw = findChild(dlg, "screen-game-mode")
            let row = sw; while (row && row.isRow !== true) row = row.parent
            verify(row)
            let frame = row; while (frame && frame.radius === undefined) frame = frame.parent
            for (const box of [row, frame]) {
                const middle = sw.mapToItem(box, 0, sw.height / 2).y
                verify(Math.abs(middle - box.height / 2) <= 1.5, middle + " of " + box.height)
            }
        }
        function test_the_limit_stays_while_a_game_is_captured() {
            host.dialog = "screen"; wait(300)
            const box = findChild(dlg, "game-limit"); verify(box)
            for (const live of [false, true]) { studio.running = live; wait(20); verify(box.visible, "running " + live) }
            studio.running = false
        }
        function test_the_hdr_switch_follows_what_was_found() {
            host.dialog = "screen"; wait(300)
            const hdr = findChild(dlg, "screen-hdr-window")
            compare(hdr.checked, false)
            studio.setScreenOption("hdrwin", true); studio.setScreenOption("range", "hdr")
            compare(hdr.checked, true)
            studio.setScreenOption("kind", 1)
            verify(findChild(dlg, "screen-hdr-monitor").visible)
        }
    }
}
