import QtQuick
import QtTest
import Studio

Item {
    width: 420; height: 900
    SimplePanel { id: panel; width: 380 }
    CompareHandle { id: handle; width: 400; height: 200; shown: false }
    WishTile { id: tile; width: 300; label: "A"; hint: "B"; property int hits: 0; onToggled: on => { hits += 1; checked = on } }

    TestCase {
        name: "SimplePanel"
        when: windowShown

        function test_strength_slider_writes_the_look_but_not_the_size() {
            const size = panel.firstNr ? panel.firstNr.sizePercent : undefined
            panel.setStrength(2)
            const l = studio.nrLayers.find(x => x.enabled && !x.residualStack)
            verify(l); compare(l.total, 1.4); compare(l.sizePercent, size); compare(panel.strength, 2)
            panel.setStrength(4); compare(panel.strength, 4)
            panel.setStrength(0); compare(panel.strength, 0)
        }
        function test_half_nr_is_one_switch() {
            const s = findChild(panel, "simple-reuse"), row = findChild(panel, "simple-reuse-row"); verify(s && row)
            compare(s.checked, false); const kept = studio.nrLayers
            studio.nrLayers = [{ index: 0, enabled: true, residualStack: false, runtime: 2 }]
            verify(row.wanted)
            s.toggled(true); compare(studio.nrReuseMode, 1); compare(s.checked, true)
            s.toggled(false); compare(studio.nrReuseMode, 0); verify(row.wanted)
            studio.nrLayers = kept
        }
        function test_style_is_one_click_and_survives_the_strength_slider() {
            const seg = findChild(panel, "simple-style"), name = findChild(panel, "simple-style-name")
            verify(seg && name)
            const seen = []
            for (const id of ["1", "2", "0", "2"]) {
                seg.picked(id)
                compare(studio.nrLayers.find(x => x.enabled && !x.residualStack).style, Number(id))
                compare(seg.current, id); seen.push(name.text)
            }
            verify(seen[0] !== seen[1] && seen[1] !== seen[2])
            panel.setStrength(1); compare(panel.style, 2)
            seg.picked("0"); compare(panel.style, 0)
        }
        function test_quality_slider_uses_the_light_model_below_80() {
            panel.setQuality(1)
            let l = studio.nrLayers.find(x => x.enabled && !x.residualStack)
            compare(l.sizePercent, 65); compare(l.performance, 1)
            panel.setQuality(2)
            l = studio.nrLayers.find(x => x.enabled && !x.residualStack)
            compare(l.sizePercent, 80); compare(l.performance, 0)
        }
        function test_quality_slider_shows_the_size_really_computed() {
            const step = (policy, w, h) => panel.nearest(panel.sizes, panel.sizeShare({ manualSize: false, sizePolicy: policy }, w, h), s => s.size)
            compare(step(0, 3840, 2160), 0); compare(step(0, 5120, 2160), 0) // 1080p on 4K: the lowest step
            compare(step(0, 2560, 1440), 2); compare(step(5, 3840, 2160), 1)
            compare(step(0, 1920, 1080), 4); compare(step(0, 1280, 720), 4); compare(step(1, 3840, 2160), 4) // whole picture
            panel.setQuality(4); compare(panel.quality, 4)
            panel.setQuality(0); compare(panel.quality, 0)
        }
        function test_second_layer_is_two_thirds_of_the_first() {
            const before = studio.nrLayers
            studio.nrLayers = [{ index: 1, enabled: true }, { index: 2, enabled: true }, { index: 3, enabled: true, residualStack: true, sizePercent: 100 }]
            const sizes = () => studio.nrLayers.map(l => l.sizePercent).join()
            panel.setQuality(4); compare(sizes(), "100,65,100"); compare(panel.quality, 4)
            panel.setQuality(0); compare(sizes(), "50,33,100")
            studio.nrLayers = before
        }
        function test_sliders_are_together_and_switches_together() {
            studio.ecoState = "choice"; wait(50)
            const y = ["simple-style-row", "simple-strength", "simple-quality", "simple-motion", "simple-eco-row", "simple-daynight"]
                .map(n => { const i = findChild(panel, n); verify(i, n); return i.mapToItem(panel, 0, 0).y })
            for (let i = 1; i < y.length; ++i) verify(y[i] > y[i - 1], i + ": " + y)
        }
        function test_eco_switch_is_for_rtx_50() {
            const eco = findChild(panel, "simple-eco"), note = findChild(panel, "simple-eco-note")
            verify(eco && note)
            studio.ecoState = "choice"; studio.ecoActive = false
            verify(eco.enabled && !eco.checked)
            eco.toggled(true); compare(studio.preferences.ecoMode, true)
            studio.ecoActive = true; verify(eco.checked); studio.ecoActive = false; verify(!eco.checked)
            const text = note.text
            studio.ecoState = "default"; verify(!eco.enabled && eco.checked); verify(note.text !== text)
            studio.ecoState = "none"; verify(!findChild(panel, "simple-eco-row").visible)
            studio.ecoState = "choice"; studio.setPreference("ecoMode", false)
        }
        function test_the_program_that_takes_the_card_is_named() {
            const now = findChild(panel, "simple-now"); verify(now)
            const before = now.text; verify(before.indexOf("ComfyUI") < 0)
            studio.gpuHog = "ComfyUI"; verify(now.text.indexOf("ComfyUI") > 0); verify(now.text !== before)
            studio.gpuHog = ""; compare(now.text, before)
        }
        function test_motion_slider_goes_from_off_to_4x() {
            panel.setMotion(4); compare(studio.fgEnabled, true); compare(studio.fgMultiplier, 4); compare(panel.motion, 4)
            panel.setMotion(1); compare(studio.fgEnabled, false); compare(panel.motion, 1)
        }
        function test_motion_slider_leaves_the_automatic_60() {
            studio.pacingProfile = { mode: "cap", fps: 60 }
            compare(panel.autoFps, 60)
            verify(panel.motionText(3).indexOf("60") >= 0, panel.motionText(3)); verify(panel.motionText(3).indexOf("3") < 0) // what one gets
            panel.setMotion(4)
            compare(studio.pacingProfile.mode, "manual"); compare(panel.autoFps, 0); compare(studio.fgMultiplier, 4)
        }
        function test_strength_reaches_the_second_layer_downwards_only() {
            const before = studio.nrLayers
            studio.nrLayers = [{ index: 1, enabled: true }, { index: 2, enabled: true, total: 1 }, { index: 3, enabled: true, residualStack: true, total: 1 }]
            panel.setStrength(0); compare(studio.nrLayers[1].total, studio.nrLayers[0].total); verify(studio.nrLayers[1].total < 1)
            panel.setStrength(4); compare(studio.nrLayers[0].total, 2); compare(studio.nrLayers[1].total, 1); compare(studio.nrLayers[2].total, 1)
            studio.nrLayers = before
        }
        function test_guide_has_no_list_of_test_modes() {
            const guide = findChild(panel, "simple-guide")
            verify(guide); compare(guide.mode, "guide"); compare(findChild(guide, "autotune-mode").visible, false)
        }
        function test_wish_toggles_once_per_click_and_with_space() {
            tile.hits = 0; mouseClick(tile); compare(tile.hits, 1); compare(tile.checked, true)
            tile.forceActiveFocus(); keyClick(Qt.Key_Space); compare(tile.checked, false)
        }
        function test_explanations_are_tooltips_only() {
            const help = findChild(tile, "wish-help"); verify(help && help.visible); compare(help.text, "B"); verify(!help.open)
            tile.hits = 0; mouseClick(help); compare(tile.hits, 0); verify(help.open); mouseClick(help)
            for (const n of ["simple-eco-note", "daynight-explain", "guide-help"]) {
                const h = findChild(panel, n); verify(h, n); verify(h.pinned !== undefined, n); verify(h.text.length > 0, n)
            }
        }
        function test_compare_handle_is_hidden_until_asked() { compare(handle.visible, false) }
    }
}
