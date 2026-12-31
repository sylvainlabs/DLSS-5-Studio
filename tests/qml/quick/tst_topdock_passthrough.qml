import QtQuick
import QtTest
import Studio
import StudioTest 1.0

Item {
    width: 640
    height: 200

    // Minimal bridge mock so TopDock renders identically to Main.qml.
    property var studio: QtObject {
        property bool exportRunning: false
        property bool running: true
        property bool captureRecovering: false
        property string sourceKind: ""
        property bool gameInputActive: false
    }

    // Underlying control positioned directly behind TopDock's open capsule (y: 8..52).
    VSeg {
        id: behindSeg
        anchors.horizontalCenter: parent.horizontalCenter
        y: 14
        options: [
            { id: "list", label: "列表" },
            { id: "node", label: "节点" }
        ]
        current: "list"
        property int pickedCount: 0
        onPicked: id => { pickedCount++; current = id }
    }

    MouseArea {
        id: behindMouse
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: 360
        height: 44
        property int clicks: 0
        onClicked: clicks++
    }

    TopDock {
        id: dock
        currentPage: "pro"
        opened: true
        pinned: true
        property string lastPage: ""
        property int minimizeCount: 0
        onRequestPage: p => lastPage = p
        onRequestMinimize: minimizeCount++
        property int gameCount: 0
        onRequestGameMode: gameCount++
    }

    TestCase {
        name: "TopDockPassthrough"
        when: windowShown

        function init() {
            behindSeg.pickedCount = 0
            behindSeg.current = "list"
            behindMouse.clicks = 0
            dock.lastPage = ""
            dock.minimizeCount = 0
            dock.opened = true
            dock.pinned = true
            wait(20)
        }

        function test_simple_mode_sits_between_minimal_and_pro() {
            compare(dock.items.map(i => i.id).join(), "min,simple,pro,exp,set")
            tryVerify(() => Math.abs(dock.barY - 8) < 2, 1000)
            // The second button of the row, found by sweeping the capsule.
            const seen = []
            for (let x = dock.width / 2 - 170; x < dock.width / 2 + 60; x += 8) {
                dock.lastPage = ""; mouseClick(dock, x, 30)
                if (dock.lastPage && seen.indexOf(dock.lastPage) < 0) seen.push(dock.lastPage)
            }
            compare(seen.slice(0, 4).join(), "home,min,simple,pro")
        }
        function test_game_mode_starts_from_a_running_screen_capture() {
            const b = findChild(dock, "dock-game-mode"); verify(b); verify(!b.visible)
            studio.sourceKind = "capture"; verify(!b.visible)
            studio.sourceKind = "screen"; wait(300); verify(b.visible)
            mouseClick(b); compare(dock.gameCount, 1)
            studio.gameInputActive = true; verify(!b.visible)
            studio.gameInputActive = false; studio.sourceKind = ""
        }
        function test_clicking_dock_buttons_does_not_leak_underneath() {
            // Wait for spring animation if any (test env typically instant or fast).
            tryVerify(() => Math.abs(dock.barY - 8) < 2, 1000)

            // Click center of the capsule (directly over behindSeg and behindMouse).
            const cx = dock.width / 2
            const cy = 30
            mouseClick(dock, cx, cy)
            compare(behindSeg.pickedCount, 0, "underlying VSeg must NOT receive click through TopDock")
            compare(behindMouse.clicks, 0, "underlying MouseArea must NOT receive click through TopDock")

            // Click every 16px across the capsule width over the underlying controls.
            for (let dx = -120; dx <= 120; dx += 16) {
                mouseClick(dock, cx + dx, cy)
            }
            compare(behindSeg.pickedCount, 0, "sweeping clicks across TopDock must never hit VSeg behind it")
            compare(behindMouse.clicks, 0, "sweeping clicks across TopDock must never hit MouseArea behind it")
            verify(dock.lastPage.length > 0 || dock.minimizeCount > 0, "TopDock own controls must still respond")
        }
    }
}
