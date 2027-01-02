import QtQuick
import QtTest
import Studio

// 流畅: the analysis panel, and the game's frame rate limit with its anti-cheat warning.
Item {
    id: root
    width: 420; height: 1400
    QtObject {
        id: studio
        property var stutter: ({ phase: "off" })
        property var gameLimit: ({ choice: "auto", next: "own", target: "" })
        property var calls: []
        function stutterHistory(n) { return [{ fps: 30, hitches: 0, cause: "none" }, { fps: 27, hitches: 3, cause: "gpuShared" }] }
        function startStutterTest() { calls = calls.concat([["start"]]); return true }
        function stopStutterTest() { calls = calls.concat([["stop"]]) }
        function applyStutterTest() { calls = calls.concat([["apply"]]); return true }
        function setGameLimit(fps, understood) { calls = calls.concat([["limit", fps, understood === true]]) }
        function setGameLimitMethod(m) { calls = calls.concat([["method", m]]) }
        function openRivaTuner() { calls = calls.concat([["riva"]]) }
    }
    property string went: ""
    Rectangle { anchors.fill: parent; color: Theme.bg }
    Column {
        width: 400; spacing: 10; x: 10; y: 10
        ProStutterPanel { id: panel; width: 400; onTabRequested: id => root.went = id }
        VGroup { width: 400; GameLimitRows { id: limits } }
    }
    TestCase {
        name: "Stutter"
        when: windowShown
        function init() { studio.calls = []; studio.stutter = { phase: "off" }; studio.gameLimit = { choice: "auto", next: "own", target: "" }; root.went = "" }
        function item(n) { const i = findChild(root, n); verify(i, n); return i }
        function test_a_struggling_game_is_explained_and_gets_the_limit_as_advice() {
            studio.stutter = { phase: "rough", cause: "gpuShared", perMinute: 34, gameFps: 34.6, targetFps: 60, shownFps: 68, since: 40, samePc: true, gpu: 97, gpuGame: 41, gpuSelf: 52, gpuOther: 3, test: { phase: "trying", step: "priority", progress: .4, left: 60, tried: [{ step: "faster", helped: true }] }, uneven: 20, cpu: 30 }
            wait(50)
            verify(item("stutter-line").text.indexOf("34") >= 0)
            verify(item("stutter-why").visible); verify(item("stutter-trying").visible); verify(item("stutter-graph").visible)
            const go = item("stutter-limit"); verify(go.visible)
            go.clicked(); compare(root.went, "fg")
            verify(panel.width <= 400); verify(panel.implicitHeight > 200)
        }
        function test_the_correction_is_a_test_that_waits_for_apply() {
            const live = t => ({ phase: "rough", cause: "gpuShared", perMinute: 34, gameFps: 25, targetFps: 30, shownFps: 40, since: 9, test: t })
            studio.stutter = live({ phase: "idle" }); wait(20)
            compare(studio.calls.length, 0)
            verify(!findChild(root, "stutter-auto")); verify(!item("stutter-apply").visible); verify(!item("stutter-progress").visible)
            item("stutter-test").clicked(); compare(studio.calls, [["start"]])
            studio.stutter = live({ phase: "baseline", step: "none", progress: .1, left: 80, tried: [] }); wait(20)
            verify(item("stutter-trying").text.indexOf("80") >= 0); verify(item("stutter-progress").visible)
            item("stutter-test").clicked(); compare(studio.calls[1], ["stop"])
            const done = { phase: "done", step: "none", progress: 1, left: 0, tried: [{ step: "equal", helped: true }, { step: "fewer", helped: false }], recommended: ["equal"], before: { perMinute: 120 }, after: { perMinute: 8 }, smooth: false, applied: false }
            studio.stutter = live(done); wait(20)
            verify(item("stutter-recommended").visible); verify(item("stutter-gain").text.indexOf("120") >= 0); verify(!item("stutter-nothing").visible)
            const apply = item("stutter-apply"); verify(apply.visible && apply.enabled); compare(studio.calls.length, 2)
            apply.clicked(); compare(studio.calls[2], ["apply"])
            studio.stutter = live(Object.assign({}, done, { applied: true })); wait(20); verify(!apply.enabled)
            studio.stutter = live(Object.assign({}, done, { recommended: [] })); wait(20)
            verify(item("stutter-nothing").visible); verify(!apply.visible)
        }
        function test_a_smooth_game_gets_no_advice() {
            studio.stutter = { phase: "smooth", cause: "none", perMinute: 0, gameFps: 30, targetFps: 30, shownFps: 60 }
            wait(20)
            verify(!item("stutter-why").visible); compare(item("stutter-advice").count, 0)
        }
        function test_the_built_in_limit_warns_before_it_does_anything() {
            studio.gameLimit = { choice: "own", next: "own", target: "game.exe", remembered: 0, understood: false }
            wait(20)
            verify(item("limit-warning").visible)
            const sw = item("limit-on"); verify(sw.enabled); verify(!item("limit-understood").visible)
            sw.toggled(true); compare(studio.calls.length, 0)
            verify(item("limit-understood").visible); item("limit-understood").clicked(); compare(studio.calls[0], ["limit", 30, true])
        }
        function test_an_anti_cheat_locks_the_built_in_limit() {
            studio.gameLimit = { choice: "own", next: "own", target: "game.exe", antiCheat: "EasyAntiCheat", understood: true }
            wait(20)
            verify(!item("limit-on").enabled); verify(item("limit-warning").text.indexOf("EasyAntiCheat") >= 0)
            studio.gameLimit = { choice: "riva", next: "riva", target: "game.exe", antiCheat: "EasyAntiCheat", rivaRunning: true }
            wait(20)
            verify(item("limit-on").enabled); verify(!item("limit-warning").visible)
        }
        function test_rivatuner_is_offered_when_it_is_not_running() {
            studio.gameLimit = { choice: "auto", next: "own", target: "game.exe", rivaInstalled: true, rivaRunning: false }
            wait(20)
            const open = item("limit-riva"); verify(open.visible); open.clicked(); compare(studio.calls[0][0], "riva")
        }
        function test_afterburner_is_offered_only_when_rivatuner_is_missing() {
            studio.gameLimit = { choice: "own", next: "own", target: "game.exe", rivaInstalled: false, rivaRunning: false }
            wait(20)
            verify(item("afterburner-notice").visible); verify(!item("limit-riva").visible)
            item("afterburner-get").clicked(); compare(studio.calls[0][0], "riva")
            studio.gameLimit = { choice: "own", next: "own", target: "game.exe", rivaInstalled: true, rivaRunning: false }
            wait(20)
            verify(!item("afterburner-notice").visible)
        }
        function test_a_limit_in_force_can_be_taken_away() {
            studio.gameLimit = { choice: "riva", next: "riva", target: "game.exe", rivaRunning: true, fps: 30, method: "riva", remembered: 30 }
            wait(20)
            const sw = item("limit-on"); verify(sw.checked)
            sw.toggled(false); compare(studio.calls[0], ["limit", 0, false])
        }
        function test_a_limit_needs_no_button_and_waits_for_the_capture() {
            studio.gameLimit = { choice: "riva", next: "riva", target: "game.exe", rivaRunning: true, remembered: 0 }
            wait(20)
            verify(!item("limit-on").checked); item("limit-quick").picked("40"); wait(500); compare(studio.calls.length, 0) // off: only chosen
            item("limit-on").toggled(true); compare(studio.calls[0], ["limit", 40, false])
            studio.gameLimit = { choice: "riva", next: "riva", target: "game.exe", rivaRunning: true, remembered: 40, active: false }
            wait(20)
            verify(item("limit-state").text.indexOf("40") >= 0); verify(!item("limit-global").visible)
            item("limit-quick").picked("60"); item("limit-quick").picked("30"); compare(studio.calls.length, 1)
            wait(500); compare(studio.calls.length, 2); compare(studio.calls[1], ["limit", 30, false])
        }
        function test_a_limit_for_every_program_is_pointed_out() {
            studio.gameLimit = { choice: "riva", next: "riva", target: "game.exe", rivaRunning: true, global: 30 }
            wait(20)
            verify(item("limit-global").visible); verify(item("limit-global").text.indexOf("30") >= 0)
        }
    }
}
