import QtQuick
import QtQuick.Window
import QtTest
import Studio

Item {
    width: 800; height: 500
    Window { id: screen_; x: 0; y: 0; width: 800; height: 500; visible: true }
    Component { id: maker; GameModeHint { owner: screen_ } }

    TestCase {
        name: "GameModeHint"
        when: windowShown

        function make(p) { const h = createTemporaryObject(maker, screen_.contentItem, p); verify(h); return h }
        function test_waits_for_the_game_then_shows_three_seconds() {
            const h = make({ keys: "Ctrl+Alt+Home" })
            h.ready = true; verify(!h.visible)
            h.started = true; tryCompare(h, "visible", true)
            compare(h.duration, 3000)
            compare(findChild(h.contentItem, "game-mode-hint-keys").text, "Ctrl+Alt+Home")
            verify(h.y > 0 && h.y < 100, "at the top")
            wait(2300); verify(h.visible)
            tryCompare(h, "visible", false, 1500)
            // Closing the adjust panel gives the input back: the message was already read.
            h.started = false; h.started = true; wait(50); verify(!h.visible)
        }
        function test_follows_the_chosen_keys_and_stays_quiet_without_any() {
            const h = make({ keys: "", started: true })
            h.ready = true; verify(!h.visible)
            h.keys = "Ctrl+F9"; tryCompare(h, "visible", true)
            compare(findChild(h.contentItem, "game-mode-hint-keys").text, "Ctrl+F9")
        }
        function test_leaves_the_first_line_to_another_notice() {
            const a = make({}), b = make({ lower: true })
            verify(b.y >= a.y + 34)
        }
    }
}
