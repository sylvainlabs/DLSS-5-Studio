import QtQuick
import QtTest
import Studio

Item {
    DayNightWords { id: words }
    TestCase {
        name: "DayNightWords"
        function state(o) { return Object.assign({ enabled: true, day: "Plage", night: "Manoir", weight: 0, applied: "day", phase: "active", remaining: 0 }, o) }
        function test_the_applied_preset_and_the_detection_are_named() {
            words.state = state({})
            verify(words.preset.indexOf("Plage") >= 0 && words.preset.indexOf("Manoir") < 0); compare(words.colour, Theme.ok)
            words.state = state({ applied: "night", weight: 1 })
            verify(words.preset.indexOf("Manoir") >= 0)
            words.state = state({ applied: "mix", weight: 0.3, phase: "moving" })
            verify(words.preset.indexOf("70") >= 0 && words.preset.indexOf("30") >= 0)
            words.state = state({ phase: "pending", remaining: 2.2 })
            verify(words.phase.indexOf("3") >= 0)
            words.state = state({ applied: "none", phase: "nosource" })
            compare(words.preset, ""); compare(words.line, words.phase); verify(words.line !== "")
            words.state = state({ applied: "auto", brightness: 60, reduced: 0 })
            verify(words.preset !== ""); const bright = words.preset
            words.state = state({ applied: "auto", brightness: 8, reduced: 70 })
            verify(words.preset !== bright && words.preset.indexOf("70") >= 0)
            words.state = { enabled: false, phase: "off", applied: "none" }
            compare(words.active, false); compare(words.line, "")
        }
    }
}
