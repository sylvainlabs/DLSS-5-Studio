.pragma library
// The recent sources, whatever their kind: the one that ended last comes first. An entry
// without a time (kept from before times were) follows, in the order it came in.
function byEnd(entries) {
    return entries.map((entry, place) => ({ entry: entry, place: place }))
        .sort((a, b) => (b.entry.ended || 0) - (a.entry.ended || 0) || a.place - b.place).map(e => e.entry)
}
// Date and time as this Windows writes them.
function when(ended) { return ended > 0 ? new Date(ended).toLocaleString(Qt.locale(), 1) : "" }
function line() { return Array.prototype.filter.call(arguments, t => t).join(" · ") }
