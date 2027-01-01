.pragma library
// From this GPU load on (%) a setup has no reserve left and is not proposed.
var gpuFull = 92
// 目标帧率: which setups to try for a wanted output rate, and when one of them holds it.

// Smallest multiplier that reaches the target, 1 = without frame generation, 0 = out of reach.
function multiplier(target, content, max) {
    if (!(content > 0) || !(target > 0)) return 0
    const m = Math.max(1, Math.ceil(target * 0.97 / content - 1e-6))
    return m <= Math.max(1, max) ? m : 0
}
// The wanted rate, or the highest listed one below it that `max` times the content reaches.
function reachable(target, content, max, choices) {
    if (multiplier(target, content, max) > 0) return target
    const list = choices.filter(v => v < target && multiplier(v, content, max) > 0)
    return list.length ? Math.max.apply(null, list) : Math.round(content)
}
// Halving: what the machine can hold is somewhere on a list of setups, from the lightest (0) to
// the heaviest. The middle one first; every run rules out one side, so nothing heavier than a setup
// that failed is ever measured. A card with a lot of room goes straight to the top, one that is
// far off straight to the bottom.
function halvingStart(count) { return { low: 0, high: count - 1, at: Math.floor((count - 1) / 2), best: -1 } }
function halvingNext(s, r, target) {
    if (r.pass) {
        s.best = s.at; s.low = s.at + 1
        if (r.gpu > 85) s.high = s.at // no room for anything heavier
        s.at = s.low > s.high ? -1 : r.gpu >= 0 && r.gpu < 55 ? s.high : Math.ceil((s.low + s.high) / 2)
    } else {
        s.high = s.at - 1
        s.at = s.low > s.high ? -1 : r.fps < target * 0.6 ? s.low : Math.floor((s.low + s.high) / 2)
    }
    return s.at
}
// Quality steps, the least visible first: a smaller NR size, then the light NR model.
// Measured on faces at 4K: 90 % is 43 dB from full size, 80 % is 41 dB, 70 % is 38 dB.
// Few and far apart: 90 % and 70 % cost a run each and hardly change the answer.
function qualitySteps(size, performance) {
    const from = size > 0 ? size : 100
    const list = [80].filter(s => s < from).map(s => ({ sizePercent: s }))
    if (!performance) list.push({ sizePercent: Math.min(65, from), performance: 1 })
    if (from > 50) list.push(performance ? { sizePercent: 50 } : { sizePercent: 50, performance: 1 })
    return list
}
// How many stutters a minute a run proves. A short run sees a handful at most, and that number
// changes by chance from one run to the next: what chance explains is taken off (one standard
// deviation of the count). Without a duration the measured rate is used as it is.
// A rhythm nobody could measure is taken to be like the ones measured in the same run: a screen
// or a source that stutters does so with every way of generating frames.
function provenStutters(r) {
    if (r.unmeasuredRhythm) return r.assumedStutters >= 0 ? r.assumedStutters : 0
    if (!(r.stuttersPerMin > 0)) return 0
    if (!(r.pacedSec > 0)) return r.stuttersPerMin
    const count = r.stuttersPerMin * r.pacedSec / 60
    return Math.max(0, count - Math.sqrt(count)) * 60 / r.pacedSec
}
// Average at the target, slowest frames close to it, no late frames, few stutters, some GPU left.
function holds(r, target) {
    return !!r && !r.overload && r.fps >= target * 0.97 && (!(r.low1 > 0) || r.low1 >= target * 0.75)
        && !(r.stepDownSec >= 1) && !(r.expiredPct >= 2) && !(r.gpu >= gpuFull) && !(provenStutters(r) > 30)
}
// Everything is held, only the GPU has no reserve: the normal state of a small card under a game
// that is not limited. Accepted when nothing lighter leaves a reserve either.
function holdsFull(r, target) { return !!r && r.gpu >= gpuFull && holds(Object.assign({}, r, { gpu: 0 }), target) }
// The average rate is held with a GPU that has room left: what is uneven comes from the game or
// the screen, and no other way of generating frames would change it.
function roughOutside(r, target) {
    return !!r && !r.overload && !r.unmeasuredRhythm && r.fps >= target * 0.97 && !(r.stepDownSec >= 1) && !(r.expiredPct >= 2) && r.gpu >= 0 && r.gpu < 70
}
// Whether a run can end before its full time: the rate is far too low, or every limit is held
// with room to spare. Anything close to a limit keeps its full time.
function settled(r, seconds, least) {
    if (!r || seconds < 3 || !(r.target > 0)) return false
    if (r.fps < r.target * 0.85) return true
    if (r.rough && seconds >= 6) return true
    return seconds >= least && r.pass === true && !(r.stuttersPerMin > 15) && !(r.gpu >= 93)
}
// Whether less NR work can help a setup that missed: with a GPU that has room left, the
// stutters come from the source or the screen, and a smaller NR size only costs picture.
function lighterHelps(r) { return !!r.overload || r.stepDownSec >= 1 || !(r.gpu >= 0) || r.gpu >= 70 }
// Every setup failed at the same low rate, light ones included: the limit is not the setup,
// "gpu": another program holds it. "display": the GPU idles, so the pictures are held back on
// their way out (locked session, screen off, a frame rate limiter). "" otherwise.
function outsideLimit(results) {
    const list = results.filter(r => !r.userSkipped && r.fps > 0)
    if (list.length < 3 || list.some(r => r.pass)) return ""
    const rates = list.map(r => r.fps)
    if (Math.max.apply(null, rates) >= Math.min.apply(null, rates) * 1.15) return ""
    return list.every(r => r.gpu >= 90) ? "gpu" : list.every(r => r.gpu >= 0 && r.gpu < 50) ? "display" : ""
}
// One number for how a setup feels: rate, evenness, stutters, then delay and GPU reserve.
// A rhythm nobody could measure (XeSS presents its own frames) counts like the measured ones,
// or as a mediocre one with stutters at the limit when there are none.
function stutterCost(n) { return Math.min(60, n) + Math.min(40, Math.max(0, n - 60) / 3) }
function median(list) { const l = list.slice().sort((a, b) => a - b); return l.length ? l[Math.floor((l.length - 1) / 2)] : -1 }
function smoothness(r, target) {
    if (!r || r.fps === undefined || r.userSkipped) return -1e6
    return (holds(r, target) ? 0 : -200) - 200 * Math.max(0, 1 - r.fps / target)
         - (r.unevenPct >= 0 ? Math.min(60, r.unevenPct) : r.assumedUneven >= 0 ? Math.min(60, r.assumedUneven) : 20)
         - stutterCost(r.unmeasuredRhythm && !(r.assumedStutters >= 0) ? 30 : provenStutters(r))
         - 3 * (r.expiredPct || 0) - 0.15 * Math.max(0, r.latency || 0) - 0.2 * Math.max(0, (r.gpu || 0) - 85)
}
// Runs differ a little by themselves. An option that helps the picture or the delay is kept
// when it costs nothing measurable; any other one has to be clearly smoother.
function better(r, best, target) {
    if (!best) return true
    const gain = smoothness(r, target) - smoothness(best, target)
    return r.preferred ? gain > -2 : gain > 3
}
function targets(refresh) {
    const max = Math.round(refresh > 1 ? refresh : 60)
    const list = [60, 90, 100, 120, 144, 165, 240].filter(v => v <= max)
    if (list.indexOf(max) < 0) list.push(max)
    return list.sort((a, b) => a - b)
}
