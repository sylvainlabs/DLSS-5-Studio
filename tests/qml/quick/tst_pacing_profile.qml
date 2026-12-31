import QtQuick
import QtTest
import Studio

Item {
    id: host
    width: 420; height: 300
    QtObject {
        id: fake
        property real displayRefreshHz: 165
        property var pacingProfile: ({ mode: "manual", fps: 60, target: 165, game: 0, exact: [] })
        property var calls: []
        function setPacingProfile(mode, fps) { calls = calls.concat([mode + ":" + (fps || 0)]); pacingProfile = Object.assign({}, pacingProfile, { mode: mode, fps: fps || pacingProfile.fps }) }
    }
    PacingProfileRows { id: rows; width: 400; backend: fake }
    TestCase {
        name: "PacingProfile"
        when: windowShown
        function init() { fake.calls = []; fake.pacingProfile = { mode: "manual", fps: 60, target: 165, game: 0, exact: [] }; wait(20) }
        function test_choices_reach_the_player() {
            const seg = findChild(rows, "pacing-mode")
            compare(seg.options.map(o => o.id).join(), "manual,free,cap"); compare(seg.current, "manual")
            seg.picked("free"); compare(seg.current, "free")
            seg.picked("cap"); compare(seg.current, "cap")
            const cap = findChild(rows, "pacing-cap")
            verify(cap.visible); compare(cap.options.map(o => o.id).join(), "60,90,100,120,144,165")
            cap.picked("120"); compare(cap.value, "120 fps")
            compare(fake.calls.join(), "free:0,cap:0,cap:120")
        }
        function test_measured_line_only_with_a_measured_game() {
            const line = findChild(rows, "pacing-measured")
            verify(!line.visible)
            fake.pacingProfile = { mode: "free", fps: 60, target: 165, game: 40.6, exact: [{ multiplier: 4, fps: 41.25 }] }
            verify(line.visible); verify(line.hint.indexOf("41.3 (4X)") >= 0 || line.hint.indexOf("41.2 (4X)") >= 0, line.hint)
            fake.pacingProfile = { mode: "manual", fps: 60, target: 165, game: 40.6, exact: [] }
            verify(!line.visible)
        }
    }
}
