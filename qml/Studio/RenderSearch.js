// Search behind the preset tuner (AutoTunePanel.qml): each look starts from a sensible
// setup, tries one setting at a time on the user's own picture and keeps what measures
// better for that look. No picture data here: the dialog measures and reports a score.
.pragma library

// gain: detail over the unprocessed picture the look aims at (0.07 = +7 %). Measured on an
// RTX 5090: plain NR adds 7 to 12 %, the strongest settings about 15 to 25 %.
// colour / light: drift allowed before it counts against the look.
var looks = [
    { kind: "natural", gain: 0.07, colour: 1.5, light: 3,
      start: { performance: 0, sizePercent: 100, total: 0.7, color: 0.6, correctionEnabled: 1, correctionAuto: 1, correctionAmount: 1 },
      axes: [["total", 0.2], ["color", 0.3], ["tone", 0.3], ["structure", 0.3]] },
    { kind: "pushed", gain: 0.14, colour: 3, light: 6,
      start: { performance: 0, sizePercent: 100, total: 1.15, color: 0.9, correctionEnabled: 1, correctionAuto: 1, correctionAmount: 0.7 },
      axes: [["total", 0.25], ["correctionAmount", 0.3], ["tone", 0.3], ["color", 0.3]] },
    { kind: "photo", gain: 0.22, colour: 5, light: 10,
      start: { performance: 0, sizePercent: 100, intensity: 1, structure: 1, tone: 1, total: 1.4, color: 1, correctionEnabled: 1, correctionAuto: 1, correctionAmount: 0.5 },
      axes: [["total", 0.3], ["correctionAmount", 0.25], ["tone", 0.3], ["color", 0.25]] }]

// Beyond the photo look, on purpose: from its best settings (0) to everything the model can
// do (1). For the user to pick by eye; these are never recommended by themselves.
// Above 1: the model is at its limit, one more pass draws over the result.
var ladder = [1 / 3, 2 / 3, 1, 4 / 3]
function exaggerate(best, level) {
    var amount = Math.min(1, level)
    var set = {}
    for (var k in best) set[k] = best[k]
    var total = best.total !== undefined ? best.total : 1.4, hold = best.correctionAmount !== undefined ? best.correctionAmount : 0.5
    set.intensity = set.structure = set.tone = set.color = 1
    set.total = round2(total + (2 - total) * amount)
    set.correctionAmount = round2(hold * (1 - amount))
    if (amount >= 1) set.correctionEnabled = 0
    return set
}

// Two proposals nobody could tell apart: same light, colour and detail. drift: colour and
// light difference per point (0 to 255); a moving scene is always far above it.
function alike(a, b, drift) {
    return !!a && !!b && !!drift && drift.light >= 0 && drift.light < 0.8 && drift.colour < 0.6
        && Math.abs(a.sharpness - b.sharpness) < 0.02 * Math.max(a.sharpness, b.sharpness)
}

// 改进当前设置: small steps away from the user's own settings. The values are differences,
// added to every NR layer; {} is the picture as it is now.
var aims = [
    { kind: "detail", axes: [["total", 0.2], ["structure", 0.25], ["tone", 0.25]], limits: { total: [0, 0.4], structure: [0, 0.5], tone: [0, 0.5] } },
    { kind: "colour", axes: [["color", 0.25], ["colorRetention", 0.25], ["correctionAmount", 0.25]], limits: { color: [-0.5, 0], colorRetention: [0, 0.5], correctionAmount: [0, 0.5] } }]
function createAim(kind, layer) {
    var a = aims.find(function (x) { return x.kind === kind })
    var auto = !!(layer && layer.correctionEnabled && layer.correctionAuto), own = !!(layer && layer.correctionEnabled && !layer.correctionAuto)
    // Only what this layer listens to.
    var axes = a.axes.filter(function (x) { return x[0] === "colorRetention" ? own : x[0] === "correctionAmount" ? auto : true })
    var base = {}
    for (var i = 0; i < axes.length; i++) base[axes[i][0]] = 0
    return { kind: kind, base: base, limits: a.limits, axes: axes, best: {}, bestScore: null, axis: 0, dir: 0, tried: 0, trial: {}, done: false, own: null }
}
// Against the picture of the current settings (0): more is better.
function aimScore(kind, shot, own) {
    if (!shot || !own || !(own.sharpness > 0)) return -1e9
    var gain = shot.sharpness / own.sharpness - 1, colour = shot.colourShift - own.colourShift, light = shot.lightShift - own.lightShift
    var harm = 6 * Math.max(0, light - 2) + 5 * Math.max(0, shot.clipped - own.clipped)
    return kind === "detail" ? 100 * Math.min(0.2, gain) - 12 * Math.max(0, colour - 0.4) - harm
                             : -12 * colour - 200 * Math.max(0, -gain - 0.02) - harm
}
// Worth showing: a gain one can see, without giving up something else.
function improves(kind, shot, own) {
    if (!shot || !own || !(own.sharpness > 0)) return false
    var gain = shot.sharpness / own.sharpness - 1, colour = shot.colourShift - own.colourShift
    if (shot.lightShift - own.lightShift > 4) return false
    return kind === "detail" ? gain >= 0.03 && colour < 1 : kind === "colour" ? colour <= -0.4 && gain > -0.04 : gain >= 0.02 && colour <= -0.3
}
function shifted(value, by, limit) { return round2(Math.min(limit[1], Math.max(limit[0], value + by))) }

// 日夜搭配: two presets for one game. Good pictures, close to each other, and able to fade.
// a, b: { score, shot, name }; drift: colour and light difference per point between them.
function pairScore(a, b, drift, fades) {
    return (a.score + b.score) / 2 - 6 * Math.max(0, drift.colour) - 2 * Math.max(0, drift.light - 2) - (fades ? 0 : 25)
}
// The gentler one, which moves the light less, is the one for the dark.
function nightOf(a, b) { return b.shot.lightShift <= a.shot.lightShift ? b : a }

function look(kind) { return looks.find(function (l) { return l.kind === kind }) }

// 0 is the look's own target; every miss is negative. Too little detail costs more than
// a little too much, but far too much is ringing and noise.
function score(kind, shot, reference) {
    var l = look(kind)
    if (!l || !shot || !reference || !(reference.sharpness > 0)) return -1e9
    var miss = shot.sharpness / reference.sharpness - 1 - l.gain
    return -100 * (miss < 0 ? -miss : 0.7 * miss)
         - 12 * Math.max(0, shot.colourShift - l.colour)
         - 6 * Math.max(0, shot.lightShift - l.light)
         - 5 * Math.max(0, shot.clipped - reference.clipped)
}

// base: the user's own values, for settings a look does not name. axes: how many are tried.
function create(kind, base, limits, axes) {
    var l = look(kind), set = {}
    for (var k in l.start) set[k] = l.start[k]
    return { kind: kind, base: base || {}, limits: limits, axes: l.axes.slice(0, axes), best: set, bestScore: null, axis: 0, dir: 0, tried: 0, trial: set, done: false }
}

// NR size (% per side) of the nth layer (0: first). The first one draws the picture, the later
// ones only refine it: two thirds of its size, like 1440p after 4K.
function layerSize(nth, size) { return nth > 0 ? Math.max(25, Math.round(size * 2 / 3)) : size }

function round2(v) { return Math.round(v * 100) / 100 }

function advance(s) {
    for (; s.axis < s.axes.length; s.axis++, s.dir = 0) {
        var key = s.axes[s.axis][0], step = s.axes[s.axis][1], lim = s.limits[key]
        var from = s.best[key] !== undefined ? s.best[key] : s.base[key] !== undefined ? s.base[key] : 1
        while (s.dir < 2) {
            var next = round2(Math.min(lim[1], Math.max(lim[0], from + (s.dir === 0 ? step : -step))))
            s.dir++
            if (Math.abs(next - from) < 0.05) continue
            s.trial = {}
            for (var k in s.best) s.trial[k] = s.best[k]
            s.trial[key] = next
            return
        }
    }
    s.trial = null
    s.done = true
}

// Score of the setup in s.trial (null: no picture, counts as worse). Sets the next trial.
function report(s, value) {
    if (s.done) return
    s.tried++
    var v = value === null ? -1e9 : value
    if (s.bestScore === null) s.bestScore = v
    // A tiny difference is the noise of a moving scene, not an improvement.
    else if (v > s.bestScore + 0.5) { s.best = s.trial; s.bestScore = v; s.axis++; s.dir = 0 }
    advance(s)
}

function plannedTrials(axes) { return looks.length * (1 + 2 * axes) }
