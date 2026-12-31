.pragma library
// Words for the state of the day / night presets (studio.dayNight), shared by the panel,
// the status line and the full screen notice.

function preset(s, t) {
    if (!s || s.applied === "none" || !s.applied) return ""
    if (s.applied === "auto") return !s.enabled || s.brightness < 0 ? "" : s.reduced < 5 ? t.bright : t.dark.arg(Math.round(s.reduced))
    const night = Math.round(100 * (s.weight || 0))
    return s.applied === "day" ? t.day.arg(s.day) : s.applied === "night" ? t.night.arg(s.night) : t.mix.arg(s.day).arg(100 - night).arg(s.night).arg(night)
}
function phase(s, t) {
    if (!s || !s.phase) return ""
    if (s.phase === "pending") return (s.applied === "night" ? t.toDay : t.toNight).arg(Math.ceil(s.remaining))
    return t[s.phase] || ""
}
function line(s, t) { return [preset(s, t), phase(s, t)].filter(x => x).join(" · ") }
