import QtQuick
import QtTest
import Studio

Item {
    id: host
    width: 760; height: 900
    property string dialog: "autotune"
    property real motionScale: 1
    function close() { dialog = "" }

    AutoTunePanel { id: tune; width: 340; dialogHost: host }

    TestCase {
        name: "AutoTuneRender"
        when: windowShown

        function test_only_a_busy_gpu_makes_a_look_lighter() {
            const T = tune.targetLogic
            verify(!T.lighterHelps({ gpu: 51, stepDownSec: 0 }))
            verify(T.lighterHelps({ gpu: 88, stepDownSec: 0 }))
            verify(T.lighterHelps({ gpu: 40, stepDownSec: 2 }))
            verify(T.lighterHelps({ gpu: -1, stepDownSec: 0 }))
        }
        function test_each_way_of_generating_frames_keeps_to_its_multiplier() {
            compare(["vfg", "dlss", "anr", "rife", "fsr3", "fsr4", "amdfrc"].map(id => tune.backendMax(id)).join(), "4,4,4,3,2,2,2")
            compare(tune.backendMax("xess"), tune.caps.xess && tune.caps.xess.maxMultiplier ? tune.caps.xess.maxMultiplier : 2)
            compare(tune.backendName("rife"), "RIFE")
        }
        function test_a_short_run_is_not_judged_by_chance() {
            const T = tune.targetLogic, run = { fps: 119, gpu: 60, stuttersPerMin: 37, pacedSec: 8 }
            verify(T.holds(run, 120)) // 5 stutters in 8 s could be 3
            verify(!T.holds(Object.assign({}, run, { pacedSec: 60 }), 120))
        }
        function test_an_unmeasured_rhythm_is_taken_to_be_like_the_others() {
            const T = tune.targetLogic
            const vfg = { fps: 118, gpu: 60, stuttersPerMin: 80, unevenPct: 25, pacedSec: 30 }
            const xess = { fps: 119, gpu: 60, stuttersPerMin: -1, unevenPct: -1, unmeasuredRhythm: true, assumedStutters: T.provenStutters(vfg), assumedUneven: 25 }
            verify(!T.holds(xess, 120)); verify(!T.better(xess, vfg, 120))
            verify(T.better({ fps: 119, gpu: 60, stuttersPerMin: 5, unevenPct: 10, pacedSec: 30 }, xess, 120))
            compare(T.median([9, 1, 5]), 5); compare(T.median([]), -1)
        }
        // A picture that answers to the settings the way the real one does, with limits.
        function improved(set, own) {
            const n = set.nr, c = set.colour, v = k => n[k] || 0, w = k => c[k] || 0
            return { sharpness: own.sharpness * (1 + 0.3 * v("total") + 0.15 * v("structure") + 0.003 * w("texture") + 0.002 * w("clarity")),
                     colourShift: Math.max(0, own.colourShift * (1 + v("color") + 0.5 * v("total") - 0.6 * v("correctionAmount"))),
                     chroma: own.chroma * (1 + 0.004 * w("vibrance") + 0.006 * w("saturation") + 0.1 * v("color")), lightShift: 3,
                     contrast: own.contrast * (1 + 0.005 * w("contrast") - 0.001 * w("shadows")), dark: own.dark * (1 + 0.006 * w("shadows") - 0.004 * w("contrast")),
                     brightness: own.brightness + 0.05 * w("shadows"), clipped: own.clipped }
        }
        readonly property var ownPicture: ({ sharpness: 10, colourShift: 4, lightShift: 3, clipped: 0, chroma: 30, contrast: 50, dark: 20, brightness: 90 })
        readonly property var ownLayer: ({ manualSize: false, sizePercent: 100, correctionEnabled: true, correctionAuto: true })
        function improveAll(ids, own, layer) {
            const S = tune.searchEngine, b = S.createBoost(ids)
            b.own = own
            for (let i = 0; i < 40 && !b.done; ++i) S.reportBoost(b, improved(S.boostSet(b.x, layer), own))
            verify(b.done); verify(b.tried <= 13, ids.join() + " " + b.tried)
            return b
        }
        function test_every_proposal_improves_every_ticked_point() {
            const S = tune.searchEngine
            for (const ids of [["detail"], ["detail", "faithful"], ["soft", "faithful"], ["detail", "vivid", "depth"], ["depth", "shadows"], ["detail", "faithful", "depth", "shadows", "light"]]) {
                const b = improveAll(ids, ownPicture, ownLayer)
                compare(b.stuck.length, 0, ids.join() + " " + JSON.stringify(b))
                compare(b.found.filter(x => !!x).length, 4)
                let sizes = []
                for (const x of b.found) {
                    const set = S.boostSet(x, ownLayer), shot = improved(set, ownPicture)
                    for (const id of ids) if (id !== "light") verify(S.pictureGain(id, shot, ownPicture) >= S.points[id].least, ids.join() + " " + id)
                    sizes.push(set.sizePercent || 100)
                }
                if (ids.indexOf("light") >= 0) verify(sizes[0] > sizes[1] && sizes[1] > sizes[2] && sizes[2] > sizes[3] && sizes[0] < 100, sizes.join())
                // From gentle to strong.
                const first = ids[0], g = b.found.map(x => S.pictureGain(first, improved(S.boostSet(x, ownLayer), ownPicture), ownPicture))
                verify(g[0] < g[3], first + " " + g.join())
            }
        }
        function test_a_point_with_nothing_to_gain_is_said_and_left_alone() {
            const plain = Object.assign({}, ownPicture, { colourShift: 0.1 })
            const b = improveAll(["detail", "faithful"], plain, ownLayer)
            compare(b.stuck.join(), "faithful"); compare(b.found.filter(x => !!x).length, 4)
            compare(tune.searchEngine.boostSet(b.found[3], ownLayer).nr.color, undefined)
            verify(improveAll(["faithful"], plain, ownLayer).found.every(x => !x))
            compare(improveAll(["light"], plain, ownLayer).found.filter(x => !!x).length, 4)
        }
        function test_a_moving_scene_gets_fixed_strengths() {
            const S = tune.searchEngine, p = k => ({ sharpness: k })
            verify(!S.moving(p(10), p(10.1), { light: 0.5, colour: 0.3 })); verify(S.moving(p(10), p(10.1), { light: 9, colour: 3 })); verify(S.moving(p(10), p(11), { light: 0, colour: 0 }))
            const b = S.createBoost(["vivid", "light"]); S.fixedBoost(b)
            verify(b.done && b.fixed); compare(b.found.map(x => x.vivid + "/" + x.light).join(), "0.3/0.3,0.5/0.5,0.75/0.75,1/1")
        }
        function test_only_settings_the_layer_uses_change() {
            const S = tune.searchEngine, own = S.boostSet({ faithful: 1 }, { correctionEnabled: true, correctionAuto: false })
            verify(own.nr.colorRetention > 0 && own.nr.correctionAmount === undefined && own.nr.color < 0)
            const auto_ = S.boostSet({ faithful: 1 }, ownLayer)
            verify(auto_.nr.correctionAmount > 0 && auto_.nr.colorRetention === undefined)
            compare(S.boostSet({ light: 1 }, { manualSize: true, sizePercent: 65 }).sizePercent, 39)
            // An automatic size is lightened from what it really is, never made heavier.
            compare(S.boostSet({ light: 0.3 }, { manualSize: false, sizePercent: 100, sizePolicy: 0 }, 2160).sizePercent, 42)
            compare(S.boostSet({ light: 1 }, { manualSize: false, sizePercent: 100, sizePolicy: 1 }, 2160).sizePercent, 60)
            compare(S.shifted(1.9, 0.2, [0, 2]), 2)
        }
        function test_improve_page_asks_what_first() {
            tune.guideOnly = true; tune.mode = "guide"; tune.guidePage = 0; wait(30)
            findChild(tune, "guide-improve").clicked(); wait(30)
            compare(tune.aim, "improve"); compare(tune.phase, "setup")
            const tile = id => findChild(tune, "improve-point-" + id)
            verify(tile("light")); verify(tile("detail").checked)
            tile("soft").toggled(true)
            verify(tune.improving.soft && !tune.improving.detail) // opposite wishes
            tile("vivid").toggled(true); tile("depth").toggled(true)
            compare(tune.chosenPoints.join(), "soft,vivid,depth")
            for (const id of tune.chosenPoints) tune.setPoint(id, false)
            verify(!tune.actions.find(a => a.primary).enabled)
            tune.setPoint("detail", true); tune.setPoint("faithful", true)
            tune.actionTriggered(qsTr("返回")); compare(tune.aim, ""); compare(tune.mode, "guide")
            tune.guideOnly = false
        }
        function test_only_complete_proposals_are_shown() {
            const S = tune.searchEngine, before = tune.boost
            tune.aim = "improve"; tune.mode = "render"; tune.sceneMoved = false
            tune.boost = Object.assign(S.createBoost(["detail", "light", "faithful"]), { stuck: ["faithful"] })
            const own = { name: "own", kind: "current", pass: true, gpu: 70, fps: 60, shot: ownPicture }
            const r = (name, gpu, sharpness, pass) => ({ name: name, kind: "boost", pass: pass !== false, gpu: gpu, fps: 60, shot: Object.assign({}, ownPicture, { sharpness: sharpness }), set: {} })
            tune.finishImprove([own, r(tune.boostNames[0], 65, 10.5), r(tune.boostNames[1], 60, 11), r("dull", 50, 10), r("heavy", 71, 12), r("slow", 50, 12, false)])
            compare(tune.results.map(x => x.name).join(), ["own", tune.boostNames[0], tune.boostNames[1]].join())
            compare(tune.results[2].badges.length, 3); compare(tune.results[2].badges[0], qsTr("推荐"))
            verify(tune.runNote.indexOf(tune.improvePoints.find(p => p.id === "faithful").label) > 0)
            tune.phase = "setup"; tune.results = []; tune.runNote = ""; tune.aim = ""; tune.boost = before
        }
        function test_a_day_and_night_pair_is_close_and_fades() {
            const S = tune.searchEngine, a = { score: 10, shot: { lightShift: 9 } }, b = { score: 10, shot: { lightShift: 4 } }
            verify(S.nightOf(a, b) === b); verify(S.nightOf(b, a) === b)
            verify(S.pairScore(a, b, { colour: 1, light: 2 }, true) > S.pairScore(a, b, { colour: 3, light: 2 }, true))
            verify(S.pairScore(a, b, { colour: 1, light: 2 }, true) > S.pairScore(a, b, { colour: 1, light: 2 }, false))
        }
        function test_a_clear_result_ends_the_run_early() {
            const T = tune.targetLogic, good = { target: 120, fps: 119, pass: true, stuttersPerMin: 0, gpu: 70 }
            verify(!T.settled(good, 2, 4)); verify(!T.settled(good, 3.5, 4)); verify(T.settled(good, 4, 4)); verify(!T.settled(good, 5, 8))
            verify(T.settled({ target: 120, fps: 90, pass: false }, 3, 8))
            verify(!T.settled({ target: 120, fps: 112, pass: false, stuttersPerMin: 0 }, 7, 4)) // close to the limit
            verify(!T.settled(Object.assign({}, good, { stuttersPerMin: 24 }), 6, 4))
        }
        function test_only_looks_of_the_same_cost_share_a_measurement() {
            const mode = tune.mode, length = tune.lengthIndex
            tune.mode = "render"; tune.lengthIndex = 0
            const k = (set, more) => tune.costKey(Object.assign({ kind: "photo", set: set }, more || {}))
            compare(k({ intensity: 1 }), k({ intensity: 0.4, tone: 0.8 }))
            verify(k({}) !== k({ sizePercent: 80 })); verify(k({}) !== k({ performance: 1 }))
            verify(k({}) !== k({}, { kind: "region" })); verify(k({}) !== k({}, { layers: 2 }))
            compare(k({}, { kind: "reference" }), ""); compare(k({}, { kind: "preset" }), "")
            tune.lengthIndex = 2; compare(k({}), "")
            tune.mode = mode; tune.lengthIndex = length
        }
        function test_unreachable_rate_becomes_the_highest_reachable_one() {
            const T = tune.targetLogic, all = T.targets(165)
            compare(T.reachable(165, 30, 4, all), 120)
            compare(T.reachable(165, 60, 4, all), 165)
            compare(T.reachable(120, 24, 4, all), 90)
            compare(T.reachable(120, 10, 4, all), 10)
        }
        function test_assistant_answer_is_limited_to_known_settings() {
            const text = "Here you go:\n[{\"name\":\"<b>Net</b>\",\"settings\":{\"intensity\":9,\"sizePercent\":61.4,\"total\":-3,"
                + "\"runtime\":4,\"performance\":true,\"tone\":\"high\",\"correctionAmount\":0.5}},"
                + "{\"name\":\"empty\",\"settings\":{\"unknown\":1}},{\"name\":\"no settings\"},null]\nDone."
            const list = tune.parseProposals(text)
            compare(list.length, 1)
            compare(list[0].name, "bNet/b")
            const s = list[0].set
            compare(s.intensity, 1); compare(s.sizePercent, 61); compare(s.total, 0)
            compare(s.performance, 1); compare(s.correctionEnabled, 1); compare(s.correctionAuto, 1)
            compare(s.runtime, undefined); compare(s.tone, undefined)
        }
        function test_target_frame_rate_uses_the_smallest_multiplier() {
            const T = tune.targetLogic
            compare(T.multiplier(120, 60, 4), 2); compare(T.multiplier(165, 60, 4), 3); compare(T.multiplier(60, 60, 4), 1)
            compare(T.multiplier(60, 59.4, 4), 1); compare(T.multiplier(165, 30, 4), 0); compare(T.multiplier(120, 0, 4), 0)
            compare(T.targets(165).join(), "60,90,100,120,144,165"); compare(T.targets(75).join(), "60,75")
        }
        function test_quality_steps_go_down_and_never_above_the_own_size() {
            const T = tune.targetLogic
            for (const own of [100, 70, 50]) for (const light of [false, true]) {
                let last = 101
                for (const s of T.qualitySteps(own, light)) { verify(s.sizePercent <= own && s.sizePercent <= last && s.sizePercent >= 50); last = s.sizePercent }
            }
            compare(T.qualitySteps(100, false).length, 3); compare(T.qualitySteps(50, true).length, 0)
        }
        function test_target_holds_only_when_steady() {
            const ok = { fps: 118, low1: 100, expiredPct: 0.4, gpu: 80, stepDownSec: 0 }, T = tune.targetLogic
            verify(T.holds(ok, 120))
            for (const bad of [{ fps: 110 }, { low1: 60 }, { expiredPct: 5 }, { gpu: 99 }, { stepDownSec: 2 }, { overload: true }])
                verify(!T.holds(Object.assign({}, ok, bad), 120), JSON.stringify(bad))
        }
        function test_combinations_build_the_announced_layers() {
            const before = studio.nrLayers
            const own = [{ index: 1, enabled: true, residualStack: false, runtime: 2, intensity: 0.8, tone: 0.5, structure: 0.6, sizePercent: 100, manualSize: false },
                         { index: 2, enabled: true, residualStack: false, runtime: 2 }, { index: 3, enabled: true, residualStack: true, runtime: 2 }]
            for (const c of [{ runtime: 3, layers: 1, residual: false }, { runtime: 3, layers: 2, residual: false }, { runtime: 3, layers: 2, residual: true }]) {
                studio.nrLayers = own.map(l => Object.assign({}, l))
                tune.applyCombo(Object.assign({ set: { total: 1, structure: 0.9, sizePercent: 100 } }, c))
                const real = studio.nrLayers.filter(l => !l.residualStack)
                compare(real.length, c.layers); compare(studio.nrLayers.length, c.layers + (c.residual ? 1 : 0))
                compare(real[0].runtime, 3); compare(real[0].total, 1)
                for (const l of real) { compare(l.structure, 0.9); compare(l.intensity, 0.8) }
                if (real.length > 1) { compare(real[1].total, 0.7); compare(real[0].sizePercent, 90); compare(real[1].sizePercent, 65) }
                verify(studio.nrEnabled)
            }
            studio.nrLayers = before
        }
        function test_smoothest_setup_wins_not_the_fastest() {
            const T = tune.targetLogic, best = { fps: 119, low1: 105, unevenPct: 4, stuttersPerMin: 0, expiredPct: 0, gpu: 70, latency: 30 }
            const v = o => Object.assign({}, best, o)
            verify(!T.holds(v({ stuttersPerMin: 40 }), 120))
            verify(!T.better(v({ fps: 121, unevenPct: 15 }), best, 120)); verify(!T.better(v({ stuttersPerMin: 12 }), best, 120))
            verify(!T.better(v({ unevenPct: 3 }), best, 120)); verify(T.better(v({ unevenPct: 3 }), v({ unevenPct: 12 }), 120))
            // An option that helps the picture stays when it costs nothing, not when it stutters.
            verify(T.better(v({ unevenPct: 5, preferred: true }), best, 120)); verify(!T.better(v({ stuttersPerMin: 8, preferred: true }), best, 120))
            verify(!T.better(v({ userSkipped: true, preferred: true }), best, 120))
        }
        function test_a_gpu_held_by_another_program_is_recognised() {
            const T = tune.targetLogic, at = (fps, o) => Object.assign({ fps: fps, gpu: 97, pass: false }, o || {})
            compare(T.outsideLimit([at(19.3), at(18.9), at(19.5)]), "gpu")
            compare(T.outsideLimit([at(19.3, { gpu: 12 }), at(18.9, { gpu: 13 }), at(20.1, { gpu: 10 })]), "display")
            compare(T.outsideLimit([at(60), at(85), at(104)]), ""); compare(T.outsideLimit([at(19), at(19), at(19, { pass: true })]), "")
            compare(T.outsideLimit([at(19), at(19), at(19, { gpu: 40 })]), ""); compare(T.outsideLimit([at(19), at(19)]), "")
        }
        function test_every_interpolation_option_is_tried_from_the_best_setup() {
            const fg = { border: true, aegis: false, lite: false, lowLatency: false, profile: 0 }
            const base = { name: "base", backend: "vfg", quality: 1, mult: 2, fg: fg }
            verify(tune.targetStageCandidates(1, base).some(c => c.quality === 2 && c.preferred))
            compare(tune.targetStageCandidates(2, base)[0].fg.border, false)
            const delay = tune.targetStageCandidates(3, base)
            compare(delay.length, 2); compare(delay[0].fg.lowLatency, true); compare(delay[1].fg.profile, 2)
            for (const c of delay) { compare(c.fg.border, true); compare(c.quality, 1); verify(c.name !== base.name) }
            compare(tune.targetStageCandidates(2, Object.assign({}, base, { backend: "xess" })).length, 2)
            compare(tune.targetStageCandidates(1, Object.assign({}, base, { mult: 1 })).length, 0)
        }
        function test_choosing_what_to_optimise_never_starts_a_test() {
            const modes = findChild(tune, "autotune-mode")
            verify(modes); verify(modes.options.length >= 3)
            for (const o of modes.options.concat(modes.options)) {
                modes.picked(o.id); wait(20)
                compare(tune.mode, o.id === "improve" ? "render" : o.id); compare(tune.aim, o.id === "improve" ? o.id : ""); compare(tune.phase, "setup"); compare(tune.results.length, 0)
            }
            wait(1700); compare(tune.phase, "setup"); compare(tune.current, -1)
            tune.mode = "render"; tune.aim = ""
        }
        function test_guide_asks_picture_then_motion_and_never_starts_by_itself() {
            tune.mode = "guide"; tune.guidePage = 0; wait(30)
            verify(findChild(tune, "guide-wish-faces")); compare(findChild(tune, "guide-wish-quick"), null)
            tune.actionTriggered(qsTr("继续")); wait(30)
            compare(tune.guidePage, 1); compare(tune.phase, "setup")
            const quick = findChild(tune, "guide-wish-quick")
            verify(quick); quick.toggled(true); compare(tune.wishes.quick, true); tune.setWish("quick", false)
            tune.actionTriggered(qsTr("返回")); compare(tune.guidePage, 0); compare(tune.phase, "setup")
        }
        function test_guide_only_tries_what_was_ticked() {
            const before = tune.wishes
            tune.wishes = { natural: true, scene: true }
            compare(tune.guideCandidates().map(c => c.wish || c.kind).slice(0, 2).join(), "reference,natural")
            compare(tune.guideKinds.join(), "natural,photo")
            tune.wishes = {}
            const looks = tune.guideCandidates()
            compare(looks.map(c => c.kind).slice(0, 4).join(), "reference,natural,pushed,photo")
            verify(looks.length > 5); verify(looks.slice(6).every(c => c.wish === "more" && !(c.amount >= 1)))
            compare(looks.slice(4, 6).map(c => c.kind + c.eco).join(), "naturaltrue,pushedtrue")
            compare(new Set(looks.map(c => c.name)).size, looks.length)
            tune.wishes = { bold: true }
            verify(tune.guideCandidates().slice(1).filter(c => c.wish !== "more" && !c.eco).every(c => c.kind === "level" && c.amount > 0.5))
            tune.wishes = before
        }
        function test_cinema_is_a_wish_and_gives_the_style_back() {
            const before = tune.wishes, layers = studio.nrLayers, first = () => studio.nrLayers.find(l => l.enabled && !l.residualStack)
            studio.nrLayers = [{ index: 0, enabled: true, runtime: 3, style: 0 }]
            tune.wishes = { cinema: true }
            const c = tune.guideCandidates()[1]
            compare(c.kind, "cinema"); compare(c.set.style, 1)
            studio.nrEnabled = true; tune.baseLayers = studio.nrLayers.filter(l => l.enabled && !l.residualStack).map(l => Object.assign({}, l, { style: 0 }))
            tune.applyRender(c); compare(first().style, 1); compare(first().correctionAmount, 0.6)
            tune.applyRender({ kind: "natural", set: { tone: 0.5 } }); compare(first().style, 0)
            tune.wishes = before; studio.nrLayers = layers
        }
        function test_guide_keeps_one_look_per_wish_first() {
            const r = (name, wish, pass) => ({ name: name, wish: wish, kind: "photo", pass: pass })
            const list = tune.pickGuideLooks([{ kind: "reference", pass: true }, r("a", "bold", true), r("b", "bold", true), r("c", "faces", false), r("d", "scene", true)])
            compare(list.map(x => x.name).join(), "a,d,b")
        }
        function test_guide_offers_more_looks_without_the_worst() {
            const r = (name, wish, score) => ({ name: name, wish: wish, kind: "photo", pass: true, score: score })
            const all = [r("asked", "bold", -20), r("good", "more", 30), r("best", "more", 40), r("far", "more", 5), r("worse", "more", -3)]
            compare(tune.pickGuideLooks(all).map(x => x.name).join(), "asked,best,good")
            const many = []; for (let i = 0; i < 12; ++i) many.push(r("m" + i, "more", 40 - i))
            compare(tune.pickGuideLooks(many).length, 8)
        }
        function test_eco_mode_is_proposed_and_given_back() {
            const r = (name, wish, score) => ({ name: name, wish: wish, kind: "photo", eco: wish === "eco", pass: true, score: score })
            const many = [r("eco", "eco", -5)]; for (let i = 0; i < 12; ++i) many.push(r("m" + i, "more", 40 - i))
            const kept = tune.pickGuideLooks(many)
            compare(kept.length, 8); compare(kept[7].name, "eco") // measured like the others, always shown when it holds
            verify(tune.buildRenderCandidates().some(c => c.eco))
            const key = e => { const before = tune.mode; tune.mode = "guide"; const k = tune.costKey({ kind: "guide", eco: e, set: {} }); tune.mode = before; return k }
            verify(key(true) !== key(false)) // lighter: never takes the frame rate of the full model
            studio.setPreference("ecoMode", false); studio.ecoActive = false
            tune.setEco(true); compare(studio.preferences.ecoMode, true); studio.ecoActive = true
            tune.applyRender({ kind: "reference", set: {} }); compare(studio.preferences.ecoMode, false); studio.ecoActive = false
            studio.nrEnabled = true
            for (const state of ["default", "none"]) {
                studio.ecoState = state
                verify(!tune.guideCandidates().some(c => c.eco)); verify(!tune.buildRenderCandidates().some(c => c.eco))
                tune.setEco(true); compare(studio.preferences.ecoMode, false)
            }
            studio.ecoState = "choice"
        }
        function test_nvidia_tries_vfg_then_dlss_and_nothing_else() {
            const caps = studio.effectCapabilities
            studio.effectCapabilities = Object.assign({}, caps, { vfg: { available: true }, dlss: { available: true }, xess: { available: true, maxMultiplier: 4 }, rife: { available: true } })
            verify(tune.nvidia)
            const keep = [tune.guide, tune.targetFps, tune.lengthIndex, tune.mode]
            tune.targetFps = 120; tune.mode = "guide"
            for (const g of [0, 2]) {
                tune.guide = g
                const list = tune.buildTargetCandidates().map(c => c.backend)
                verify(list.length > 0); verify(list.every(b => b === "vfg" || b === "dlss"), list.join())
                if (list.indexOf("vfg") >= 0) { compare(list[0], "vfg"); verify(list.lastIndexOf("vfg") < (list.indexOf("dlss") < 0 ? 99 : list.indexOf("dlss"))) }
            }
            verify(tune.buildCandidates().every(c => c.backend === "vfg" || c.backend === "dlss"))
            studio.ecoState = "none"; verify(!tune.nvidia); studio.ecoState = "choice"
            studio.effectCapabilities = caps
            tune.guide = keep[0]; tune.targetFps = keep[1]; tune.lengthIndex = keep[2]; tune.mode = keep[3]
        }
        function test_what_the_machine_holds_is_found_by_halving() {
            const T = tune.targetLogic
            // can: the heaviest step of five that holds; gpu: the load there, 12 points less per step below.
            const find = (can, gpu) => { const s = T.halvingStart(5), runs = []; let at = s.at
                while (at >= 0) { runs.push(at); const pass = at <= can; at = T.halvingNext(s, { pass: pass, gpu: pass ? gpu - 12 * (can - at) : 97, fps: pass ? 120 : 120 - 20 * (at - can) }, 120) }
                return { best: s.best, runs: runs } }
            for (let can = -1; can < 5; ++can) for (const gpu of [30, 60, 84, 91]) {
                const f = find(can, gpu)
                compare(f.best, can, "can " + can + " gpu " + gpu + " runs " + f.runs.join()); verify(f.runs.length <= 3, f.runs.join())
                const failed = f.runs.filter(x => x > can); for (let i = 1; i < failed.length; ++i) verify(failed[i] < failed[i - 1]) // never heavier than a failed one
            }
            compare(find(4, 30).runs.join(), "2,4") // a strong card: straight to the top
            const layers = tune.baseLayers; tune.baseLayers = [{ index: 0, manualSize: false, sizePercent: 100 }]
            const vfg = q => ({ backend: "vfg", quality: q, mult: 4, set: {} })
            compare(tune.machineSteps([vfg(1), vfg(0), { backend: "dlss", quality: -1, mult: 4, set: {} }]).map(c => c.quality + ":" + (c.set.sizePercent || 100)).join(), "0:50,0:65,0:80,0:100,1:100")
            compare(tune.machineSteps([{ backend: "dlss", quality: -1, mult: 4, set: {} }]).length, 0)
            tune.baseLayers = layers
        }
        function test_a_full_card_that_is_smooth_is_accepted_without_dlss() {
            // Measured 2026-12-31 under a game that is not limited: 117 of 100 fps, even, card at 99 %.
            const T = tune.targetLogic, run = { backend: "vfg", fps: 117, low1: 90, gpu: 99, stuttersPerMin: 0, pacedSec: 6, expiredPct: 0, stepDownSec: 0, pass: false }
            verify(!T.holds(run, 100)); verify(T.holdsFull(run, 100)); verify(!T.holdsFull(Object.assign({}, run, { fps: 80 }), 100)); verify(!T.holdsFull(Object.assign({}, run, { gpu: 60 }), 100))
            const keep = [tune.rungs, tune.rung, tune.results, tune.candidates, tune.targetFps, tune.targetBest, tune.guideFull]
            const step = n => ({ backend: "vfg", quality: 0, mult: 4, set: {}, name: "s" + n })
            tune.targetFps = 100; tune.rungs = [step(0), step(1), step(2)]; tune.guideFull = false; tune.targetBest = null
            tune.rung = T.halvingStart(3); tune.candidates = [step(1)]; tune.results = [run]
            tune.nextRung(run); compare(tune.candidates.length, 2); compare(tune.candidates[1].name, "s0")
            tune.nextRung(run); compare(tune.candidates.length, 2); verify(tune.guideFull)
            tune.rungs = keep[0]; tune.rung = keep[1]; tune.results = keep[2]; tune.candidates = keep[3]; tune.targetFps = keep[4]; tune.targetBest = keep[5]; tune.guideFull = keep[6]
        }
        function test_stutters_of_the_game_do_not_reject_vfg() {
            // Measured 2026-12-31: VFG held 119.6 of 120 at 45 % GPU and lost to XeSS, whose stutters nobody measures.
            const T = tune.targetLogic, run = { fps: 119.6, low1: 60, gpu: 45, stuttersPerMin: 60, pacedSec: 60, expiredPct: 0, stepDownSec: 0 }
            verify(!T.holds(run, 120)); verify(T.roughOutside(run, 120))
            for (const o of [{ fps: 100 }, { gpu: 80 }, { stepDownSec: 2 }, { expiredPct: 5 }, { unmeasuredRhythm: true }, { gpu: -1 }]) verify(!T.roughOutside(Object.assign({}, run, o), 120))
        }
        function test_only_setups_that_hold_are_listed() {
            const r = (name, pass, fps) => ({ name: name, wish: "photo", kind: "guide", pass: pass, fps: fps, target: 120, gpu: 80, score: 1, badges: [], shot: null })
            tune.finishGuide([r("a", false, 70), r("b", true, 119), r("c", false, 90)])
            compare(tune.results.map(x => x.name).join(), "b"); verify(tune.results[0].badges.indexOf(qsTr("推荐")) >= 0)
            tune.finishGuide([r("a", false, 70), r("c", false, 90)])
            compare(tune.results.length, 0); verify(tune.runNote.indexOf("90") >= 0)
            verify(!tune.targetLogic.holds({ fps: 120, low1: 110, gpu: 93 }, 120)); verify(tune.targetLogic.holds({ fps: 120, low1: 110, gpu: 90 }, 120))
            tune.results = []; tune.phase = "setup"; tune.runNote = ""
        }
        function test_unusable_answers_give_nothing() {
            for (const text of ["", "no json", "[", "[}", "{\"a\":1}", "[1,2,\"x\"]"]) compare(tune.parseProposals(text).length, 0)
        }
        function test_too_heavy_look_steps_down_in_size_and_stops() {
            let c = tune.buildRenderCandidates().find(x => x.kind === "photo")
            const sizes = []
            while ((c = tune.smallerSize(c)) !== null) { sizes.push(c.set.sizePercent); compare(c.kind, "photo"); compare(c.set.performance, c.set.sizePercent < 80 ? 1 : 0) }
            compare(sizes.join(), "80,65,50")
            compare(tune.smallerSize({ kind: "current", set: {} }), null)
        }
        // A picture whose measurements follow the settings: the search has to end nearer to
        // each look's target than it started, inside the limits, in the announced number of tries.
        function simulate(set) {
            const total = set.total !== undefined ? set.total : 1, colour = set.color !== undefined ? set.color : 1
            return { sharpness: 4 * (1 + 0.45 * total * (set.structure !== undefined ? set.structure : 1)),
                     colourShift: 5 * total * colour * (1.2 - (set.correctionAmount || 0)), lightShift: 6 * total * (set.tone !== undefined ? set.tone : 1), clipped: 1 }
        }
        function test_search_improves_every_look_within_limits() {
            const reference = { sharpness: 4, colourShift: 0, lightShift: 0, clipped: 1 }
            const S = tune.searchEngine
            const totals = []
            let improved = 0
            for (const look of S.looks) {
                const s = S.create(look.kind, {}, tune.renderKeys, 4)
                const first = S.score(look.kind, simulate(s.trial), reference)
                while (!s.done) {
                    for (const k in tune.renderKeys) if (s.trial[k] !== undefined) verify(s.trial[k] >= tune.renderKeys[k][0] && s.trial[k] <= tune.renderKeys[k][1], k)
                    S.report(s, S.score(look.kind, simulate(s.trial), reference))
                    verify(s.tried <= 9)
                }
                verify(s.bestScore >= first, look.kind + " " + first + " -> " + s.bestScore)
                improved += s.bestScore > first ? 1 : 0
                totals.push(s.best.total)
            }
            verify(improved >= 2, "improved: " + improved)
            verify(totals[0] < totals[1] && totals[1] < totals[2], "the three looks differ: " + totals.join())
        }
        function test_levels_go_from_photo_to_the_strongest() {
            const S = tune.searchEngine, best = { total: 1.3, correctionAmount: 0.6, sizePercent: 100, performance: 0 }
            let last = 1.3
            for (const a of S.ladder) { const e = S.exaggerate(best, a); verify((e.total > last || a > 1) && e.total <= 2); last = e.total; compare(e.performance, 0) }
            compare(last, 2); compare(best.total, 1.3)
        }
        function test_only_pictures_nobody_can_tell_apart_are_dropped() {
            const S = tune.searchEngine
            verify(S.alike({ sharpness: 5 }, { sharpness: 5.05 }, { colour: 0.2, light: 0.3 }))
            verify(!S.alike({ sharpness: 5 }, { sharpness: 5.3 }, { colour: 0.2, light: 0.3 }))
            verify(!S.alike({ sharpness: 5 }, { sharpness: 5 }, { colour: 0.2, light: 2 }))
            verify(!S.alike({ sharpness: 5 }, { sharpness: 5 }, {})); verify(!S.alike(null, { sharpness: 5 }, { colour: 0, light: 0 }))
        }
        function test_search_survives_missing_pictures() {
            const S = tune.searchEngine, s = S.create("natural", {}, tune.renderKeys, 2)
            const start = JSON.stringify(s.trial)
            while (!s.done) S.report(s, null)
            compare(JSON.stringify(s.best), start)
            verify(S.score("natural", null, null) < -1e8)
        }
        function shot(sharpness, colour, light, clipped) { return { sharpness: sharpness, colourShift: colour, lightShift: light, clipped: clipped } }
        function test_recommendation_prefers_detail_without_drift_and_never_a_failed_setup() {
            const all = [{ kind: "reference", pass: true, gpu: 20, shot: shot(4, 0, 0, 1) },
                         { kind: "faithful", pass: true, gpu: 60, shot: shot(5.6, 1, 2, 1) },
                         { kind: "detail", pass: true, gpu: 70, shot: shot(7, 9, 9, 6) },
                         { kind: "smooth", pass: true, gpu: 40, shot: shot(4.4, 1, 2, 1) },
                         { kind: "assistant", pass: false, gpu: 99, shot: shot(6.4, 0, 0, 1) }]
            for (const r of all) r.badges = []
            tune.labelRender(all)
            compare(all[1].badges[0], qsTr("推荐"))
            verify(all[2].badges.indexOf(qsTr("最清晰")) >= 0)
            verify(all[3].badges.indexOf(qsTr("最省显卡")) >= 0)
            compare(all[4].badges.length, 0); compare(all[0].badges.length, 0)
            compare(Math.round(all[1].gain), 40)
        }
    }
}
