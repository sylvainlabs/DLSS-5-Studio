import QtQuick
import QtQuick.Window
import QtTest
import StudioTest 1.0
import Studio

Item {
    id: fixture

    Window {
        id: shell
        width: 720
        height: 370
        property string shownPage: "home"
        property string leavingPage: ""
        property bool fullscreen: false
        property bool maximized: false

        Item {
            id: surface
            anchors.fill: parent
        }
        HomePage {
            id: page
            home: surface
            pageId: "home"
        }

        Shortcut {
            sequence: "Space"
            onActivated: studio.homeOpenAction = "global"
        }
    }
    TestCase {
        name: "HomeSourceKeyboard"
        when: windowShown

        function cleanup() {
            shell.hide()
            if (fixture.Window.window) fixture.Window.window.requestActivate()
        }

        // The tiles wait for the window and the first-run choice, then come up on their own.
        function test_a_tiles_come_up_when_the_window_opens() {
            const reduced = Theme.reduced
            Theme.reduced = false
            page.opened = false; page.waiting = true
            shell.show()
            const tile = findChild(page, "home-source-xbox").parent
            tryCompare(tile, "opacity", 0)
            wait(150); compare(tile.opacity, 0); verify(!page.opened)
            page.waiting = false
            tryVerify(() => page.opened)
            compare(page.pace, 1)
            wait(700); verify(tile.opacity < 1) // the opening takes its time
            tryCompare(tile, "opacity", 1, 6000)
            // Shown without its animation while still held: nothing stays hidden.
            page.opened = false; compare(tile.opacity, 0)
            Theme.reduced = true; compare(tile.opacity, 1)
            Theme.reduced = reduced; page.opened = true
        }
        // A long title or name must not push the button out of its card.
        function test_the_last_source_keeps_its_margin() {
            const before = studio.lastSource
            studio.lastSource = { kind: "screen", screenKind: 0, label: "A window with quite a long name 3840x2160", summary: "x", ended: 1798700000000 }
            shell.show()
            const card = findChild(page, "home-resume"), go = findChild(page, "home-resume-go")
            tryVerify(() => card.visible && go.width > 0)
            tryVerify(() => { const p = go.mapToItem(card, go.width, go.height); return card.width - p.x >= 11 && p.x > 0 })
            const kind = findChild(page, "home-resume-kind")
            compare(kind.text.split(" · ")[0], "游戏")
            verify(kind.mapToItem(card, 0, kind.height).y <= card.height - 4)
            studio.lastSource = before
        }
        function test_capture_and_xbox() {
            shell.show()
            shell.requestActivate()
            tryVerify(() => testWindowKeys.focused(shell))
            const capture = findChild(page, "home-source-capture")
            const xbox = findChild(page, "home-source-xbox")
            verify(!!capture && !!xbox)
            verify(capture.activeFocusOnTab && xbox.activeFocusOnTab)
            capture.forceActiveFocus()
            verify(testWindowKeys.press(Qt.Key_Space))
            compare(studio.homeOpenAction, "capture")
            xbox.forceActiveFocus()
            verify(testWindowKeys.press(Qt.Key_Return))
            compare(studio.homeOpenAction, "xbox")
        }
    }
}
