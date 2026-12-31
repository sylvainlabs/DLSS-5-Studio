import QtQuick
import QtQuick.Window
import QtTest
import Studio

Item {
    id: root
    Window { id: host; visible: true; width: 900; height: 500 }
    readonly property var pill: loader.item
    Loader {
        id: loader
        active: false
        sourceComponent: RecordingIndicator {
            owner: host
            paused: false
            elapsed: "00:03"
            onPauseRequested: pause => paused = pause
        }
    }
    SignalSpy { id: actions; target: pill; signalName: "pauseRequested" }
    TestCase {
        name: "RecordingIndicator"
        when: windowShown
        function init() {
            loader.active = true
            compare(pill.owner, host)
            actions.clear()
            pill.ready = true
            tryVerify(() => pill.visible && pill.width > 80)
            waitForRendering(pill.contentItem)
        }
        function cleanup() { loader.active = false }
        function test_corner_and_pause() {
            const owner = host
            tryVerify(() => Math.abs(pill.x + pill.width + 24 - owner.x - owner.width) <= 1)
            tryVerify(() => Math.abs(pill.y + pill.height + 24 - owner.y - owner.height) <= 1)
            verify((pill.flags & Qt.WindowDoesNotAcceptFocus) !== 0)
            mouseClick(pill.contentItem, pill.width - 20, 20)
            compare(actions.count, 1)
            verify(pill.paused)
            compare(findChild(pill.contentItem, "recording-indicator-time").text, "00:03")
            mouseClick(pill.contentItem, pill.width - 20, 20)
            compare(actions.count, 2)
            verify(!pill.paused)
            pill.elapsed = "1:23:45"
            compare(findChild(pill.contentItem, "recording-indicator-time").text, "1:23:45")
        }
        function test_fades_after_three_seconds_unless_paused() {
            mouseMove(host.contentItem, 5, 5)
            pill.seconds = 2.9; verify(pill.wanted)
            pill.seconds = 3; verify(!pill.wanted); tryVerify(() => !pill.visible, 2000)
            pill.paused = true; tryVerify(() => pill.visible)
            pill.paused = false; tryVerify(() => !pill.visible, 2000)
        }
        function test_drag_and_lock() {
            const before = pill.x
            mousePress(pill.contentItem, 25, 20)
            mouseMove(pill.contentItem, -15, 20, 20, Qt.LeftButton)
            mouseRelease(pill.contentItem, 25, 20)
            tryVerify(() => pill.x < before)
            compare(actions.count, 0)
            pill.interactive = false
            mouseClick(pill.contentItem, pill.width - 20, 20)
            compare(actions.count, 0)
        }
    }
}
