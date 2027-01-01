// Search behind the preset tuner (AutoTunePanel.qml): each look starts from a sensible
// setup, tries one setting at a time on the user's own picture and keeps what measures
// better for that look. No picture data here: the dialog measures and reports a score.
.pragma library

// gain: detail over the unprocessed picture the look aims at (0.07 = +7 %). Measured on an
// RTX 5090: plain NR adds 7 to 12 %, the strongest settings about 15 to 25 %.
// colour / light: drift allowed before it counts against the look.
var looks = [
    { kind: "natural", gain: 0.07, colour: 1.5, light: 3,
      start: { performance: 0, sizePercent: 90, total: 0.7, color: 0.6, correctionEnabled: 1, correctionAuto: 1, correctionAmount: 1 },
      axes: [["total", 0.2], ["color", 0.3], ["tone", 0.3], ["structure", 0.3]] },
    { kind: "pushed", gain: 0.14, colour: 3, light: 6,
      start: { performance: 0, sizePercent: 90, total: 1.15, color: 0.9, correctionEnabled: 1, correctionAuto: 1, correctionAmount: 0.7 },
      axes: [["total", 0.25], ["correctionAmount", 0.3], ["tone", 0.3], ["color", 0.3]] },
    { kind: "photo", gain: 0.22, colour: 5, light: 10,
      start: { performance: 0, sizePercent: 90, intensity: 1, structure: 1, tone: 1, total: 1.4, color: 1, correctionEnabled: 1, correctionAuto: 1, correctionAmount: 0.5 },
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

// 改进当前设置: the user ticks points, and every proposal works on all of them at once. A point
// has levers, as differences from the user's own settings at full strength, and a gain read
// from the picture against the picture of those settings. least: the smallest visible gain,
// most: where more would look wrong. against: the opposite wish.
function percent(now, before) { return before > 0 ? 100 * (now / before - 1) : 0 }
var points = {
    detail: { nr: { total: 0.5, structure: 0.3 }, colour: { texture: 40, clarity: 15 }, least: 3, most: 35, against: "soft",
              gain: function (s, o) { return percent(s.sharpness, o.sharpness) } },
    soft: { nr: { total: -0.5, structure: -0.3 }, colour: { texture: -40, clarity: -15 }, least: 3, most: 25, against: "detail",
            gain: function (s, o) { return -percent(s.sharpness, o.sharpness) } },
    faithful: { nr: { color: -0.7, colorRetention: 0.5, correctionAmount: 0.5 }, colour: {}, least: 0.3, most: 50, against: "vivid",
                gain: function (s, o) { return o.colourShift - s.colourShift } },
    vivid: { nr: {}, colour: { vibrance: 50, saturation: 15 }, least: 4, most: 40, against: "faithful",
             gain: function (s, o) { return percent(s.chroma, o.chroma) } },
    depth: { nr: {}, colour: { contrast: 35, clarity: 30, highlights: 20 }, least: 2.5, most: 30,
             gain: function (s, o) { return percent(s.contrast, o.contrast) } },
    shadows: { nr: {}, colour: { shadows: 60 }, least: 3, most: 45,
               gain: function (s, o) { return percent(s.dark + 4, o.dark + 4) } },
    // Judged by the graphics card and not by the picture: its strength is the level itself.
    light: { nr: {}, colour: {}, size: 0.4, least: 5, most: 100 } }
var boostLevels = [0.3, 0.5, 0.75, 1]
var strongest = 1.6 // for a point that the others hold back
function pictureGain(id, shot, own) { return points[id].gain ? points[id].gain(shot, own) : 0 }

// What a layer really works at, in percent of the picture height: the automatic sizes stop at
// a number of lines. height 0: not known yet.
function ownSize(layer, height) {
    if (layer.manualSize) return layer.sizePercent
    var lines = [1080, 0, 480, 720, 900, 1440, 1080][layer.sizePolicy || 0]
    return lines && height > 0 ? Math.min(100, Math.round(100 * lines / height)) : 100
}
// The settings for strengths 0 to 1 per point. layer: the user's first NR layer.
function boostSet(x, layer, height) {
    var nr = {}, colour = {}, set = { nr: nr, colour: colour }
    for (var id in x) {
        var p = points[id], k
        if (!(x[id] > 0)) continue
        for (k in p.nr) {
            // Only what this layer listens to.
            if (k === "colorRetention" && !(layer.correctionEnabled && !layer.correctionAuto)) continue
            if (k === "correctionAmount" && !(layer.correctionEnabled && layer.correctionAuto)) continue
            nr[k] = round2((nr[k] || 0) + p.nr[k] * x[id])
        }
        for (k in p.colour) colour[k] = Math.round((colour[k] || 0) + p.colour[k] * x[id])
        if (p.size) {
            // Even the gentlest proposal has to make up for what the colour step costs.
            var own = ownSize(layer, height), least = Math.max(Math.min(own, 36), own * (1 - p.size))
            set.sizePercent = Math.round(own - (own - least) * (0.4 + 0.6 * x[id]))
            if (set.sizePercent < 0.85 * own) set.performance = 1
        }
    }
    return set
}

// First everything at full strength: what this picture lets each point gain. Then the gentlest
// share of it where every point still gains enough. The four proposals lie between the two.
function createBoost(ids) {
    var x = {}
    for (var i = 0; i < ids.length; i++) x[ids[i]] = 1
    return { ids: ids.slice(), x: x, own: null, reach: null, full: null, stuck: [], tries: 0, tried: 0, share: 1, low: 0, high: 1,
             found: [null, null, null, null], fixed: false, steady: false, done: ids.length === 0 }
}
function copy(x) { var y = {}; for (var k in x) y[k] = x[k]; return y }
function pictured(s) { return s.ids.filter(function (id) { return points[id].gain && s.stuck.indexOf(id) < 0 }) }
function tooFar(shot, own) { return shot.clipped - own.clipped > 1.5 || Math.abs(shot.brightness - own.brightness) > 20 }
function shareOf(s, f) { var x = {}; for (var id in s.full) x[id] = round2(Math.min(strongest, s.full[id] * f)); return x }
function spread(s) {
    // The gentlest and the strongest have to look different: a narrow range goes on upwards.
    var from = s.high, to = Math.max(1, Math.min(1.5, from * 1.8))
    s.found = [0, 1 / 3, 2 / 3, 1].map(function (f) { return shareOf(s, from + (to - from) * f) })
    s.done = true
}
// Two pictures of the same settings that differ: the scene moves, and no gain can be read.
function moving(a, b, drift) {
    return !!drift && drift.light >= 0 && (drift.light > 2 || drift.colour > 1.2 || Math.abs(a.sharpness / b.sharpness - 1) > 0.02)
}
// Then the strengths are set without measuring; every lever still works on its point.
function fixedBoost(s) {
    s.fixed = true; s.done = true
    s.found = boostLevels.map(function (f) { var x = {}; for (var id in s.x) x[id] = f; return x })
}
// shot: the picture with the strengths in s.x; null: none could be taken.
function reportBoost(s, shot) {
    if (s.done) return
    s.tried++; s.tries++
    var ids = pictured(s), gains = {}, i, id
    for (i = 0; i < ids.length; i++) gains[ids[i]] = shot ? pictureGain(ids[i], shot, s.own) : 0
    if (!s.reach) {
        var behind = ids.filter(function (id) { return gains[id] < points[id].least }), far = !shot || tooFar(shot, s.own)
        if ((far || behind.length) && s.tries < 4) {
            // Too much for this picture, or one point works against another: the ones that gain
            // enough give way, the ones left behind push harder.
            for (i = 0; i < ids.length; i++) {
                id = ids[i]
                s.x[id] = round2(far ? s.x[id] * 0.65 : behind.indexOf(id) < 0 ? s.x[id] * 0.75 : Math.min(strongest, s.x[id] * 1.3))
            }
            return
        }
        s.stuck = behind
        for (i = 0; i < behind.length; i++) s.x[behind[i]] = 0
        s.reach = {}
        for (id in gains) if (behind.indexOf(id) < 0) s.reach[id] = Math.min(points[id].most, gains[id])
        s.full = copy(s.x)
        if (s.ids.length === behind.length) { s.done = true; return }
        // A point past its limit, or one that dropped out: the rest is looked at again.
        var over = false
        for (id in s.reach) if (gains[id] > 1.25 * points[id].most) { s.full[id] = s.x[id] = round2(s.x[id] * points[id].most / gains[id]); over = true }
        s.tries = 0
        if (over || behind.length) { s.share = 1; return }
        s.share = boostLevels[0]; s.x = shareOf(s, s.share)
        return
    }
    var enough = ids.every(function (id) { return gains[id] >= points[id].least })
    if (enough) s.high = Math.min(s.high, s.share)
    else if (s.share < 1) s.low = s.share
    if (s.high <= boostLevels[0] || s.tries >= 4) { spread(s); return }
    s.share = round2((s.low + s.high) / 2)
    s.x = shareOf(s, s.share)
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
// ones only refine it: two thirds of its size, like 1440p after 4K. Above 90 % and 65 % the
// picture looks the same and only costs more: no proposal goes higher.
const mostFirst = 90, mostNext = 65
function layerSize(nth, size) { return nth > 0 ? Math.min(mostNext, Math.max(25, Math.round(size * 2 / 3))) : Math.min(mostFirst, size) }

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
