import QtQuick
import QtTest
import Studio

Item {
    id: host
    width: 1280; height: 760
    Flickable {
        id: view
        anchors.fill: parent
        contentWidth: width; contentHeight: home.implicitHeight
        ConsoleHome { id: home; width: view.width; viewport: view; property string last: ""; onActivated: act => last = act }
    }
    RecentList { id: list; width: 340; y: 2000 }
    FirstTheme { id: first; anchors.fill: parent; allowed: false }

    TestCase {
        name: "ConsoleHome"
        when: windowShown
        function test_tiles_come_up_data() { return rows() }
        function test_tiles_come_up(data) {
            const reduced = Theme.reduced
            Theme.reduced = false
            Theme.paletteName = data.tag; wait(260)
            const tiles = home.tilesOf(home, []); verify(tiles.length > 5)
            home.holding = true
            for (const t of tiles) compare(t.riseItem.opacity, 0)
            home.holding = false
            for (const t of tiles) compare(t.riseItem.opacity, 1)
            home.enter(); compare(tiles[0].riseItem.opacity, 0)
            for (const t of tiles) tryCompare(t.riseItem, "opacity", 1, 4000)
            Theme.reduced = reduced
        }
        function init() {
            studio.recentFiles = [{ path: "C:/a.mkv", label: "a.mkv", exists: true, pinned: true, folder: "C:/" },
                                 { path: "C:/b.mkv", label: "b.mkv", exists: true, pinned: false, folder: "C:/" }]
        }
        function cleanup() { Theme.paletteName = "light"; studio.recentFiles = []; studio.recentLive = []; studio.liveCalls = [] }
        function rows() { return [{ tag: "tiles" }, { tag: "duo" }, { tag: "wide" }] }
        function test_every_source_opens_with_mouse_and_keys_data() { return rows() }
        function test_every_source_opens_with_mouse_and_keys(data) {
            Theme.paletteName = data.tag; wait(260)
            for (const act of ["screen", "file", "capture", "ps5", "xbox", "moonlight", "network", "playlist", "settings"]) {
                const tile = home.find(act)
                verify(tile, act)
                verify(tile.width >= 44 && tile.height >= 44, act + " is large enough to hit")
                verify(tile.Accessible.name.length > 0)
                home.last = ""; tile.forceActiveFocus(); wait(200); keyClick(Qt.Key_Return); compare(home.last, act)
                home.last = ""; mouseClick(tile, tile.width / 2, tile.height * 0.7); compare(home.last, act)
            }
        }
        function test_nothing_chosen_means_the_big_screen_theme() {
            const before = studio.preferences
            studio.preferences = ({})
            first.finish()
            compare(studio.preferences.palette, "wide")
            studio.preferences = before
        }
        function test_recents_say_when_and_the_latest_is_first() {
            const day = 86400000, now = 1798700000000
            studio.recentFiles = [{ path: "C:/a.mkv", label: "old pinned", exists: true, pinned: true, folder: "C:/", ended: now - 3 * day },
                                 { path: "C:/b.mkv", label: "newer", exists: true, pinned: false, folder: "C:/", ended: now - day },
                                 { path: "C:/c.mkv", label: "no time", exists: true, pinned: false, folder: "C:/", ended: 0 }]
            studio.recentLive = [{ kind: "screen", label: "game", picture: "", ended: now - 2 * day }]
            compare(list.entries.map(e => e.label).join(), "newer,game,old pinned,no time")
            tryVerify(() => findChild(list, "home-recent-when-0") !== null)
            const word = i => findChild(list, "home-recent-when-" + i).text.split(" · ")[0]
            compare([0, 1].map(word).join(), "视频,游戏")
            verify(findChild(list, "home-recent-when-0").text.indexOf("视频 · " + new Date(now - day).toLocaleString(Qt.locale(), Locale.ShortFormat)) === 0)
            compare(findChild(list, "home-recent-when-3").text, "视频 · C:/")
            const kinds = list.kinds
            compare([{ kind: "screen", screenKind: 1 }, { kind: "capture" }, { kind: "ps5" }, { kind: "xbox" }, { kind: "moonlight" }, { kind: "network" }, { network: true, path: "x.png" }, { path: "C:/a.PNG" }, { kind: "file", label: "C:/a.mkv" }].map(kinds.of).join(), "屏幕,采集卡,PS5,Xbox,PC,Web,Web,图片,视频")
            compare(home.history.filter(e => e.act !== "resume" || e.live).map(e => e.title).join(), "newer,game,old pinned,no time")
            for (const name of ["tiles", "duo", "wide"]) {
                Theme.paletteName = name; wait(260)
                const shown = home.tilesOf(home, []).filter(t => t.objectName === "home-recent-tile").map(t => findChild(t, "home-recent-when"))
                verify(shown.length >= 3, name); verify(shown[0].text !== "" && shown[0].visible, name)
                verify(shown[0].y + shown[0].height <= shown[0].parent.height, name)
                const type = findChild(shown[0].parent, "home-recent-type")
                verify(type.visible && type.width > 20 && type.word === "视频", name)
            }
        }
        // This test runs with the software renderer, as the app does beside RTSS: no effects there.
        function test_tiles_show_their_picture_data() { return rows() }
        function test_tiles_show_their_picture(data) {
            Theme.paletteName = data.tag
            tryVerify(() => {
                const shot = grabImage(host), seen = {}
                const tile = home.find("file"), at = tile.mapToItem(host, 0, 0)
                for (let x = 0.15; x < 0.9; x += 0.05) for (let y = 0.15; y < 0.6; y += 0.05)
                    seen[String(shot.pixel(at.x + tile.width * x, at.y + tile.height * y))] = true
                return Object.keys(seen).length > 40
            }, 5000, "a picture has many colours")
        }
        function test_arrow_keys_reach_every_tile_data() { return rows() }
        function test_arrow_keys_reach_every_tile(data) {
            Theme.paletteName = data.tag; wait(260)
            const all = home.tilesOf(home, []), seen = [home.find("screen")], queue = [home.find("screen")]
            while (queue.length) {
                const from = queue.pop()
                for (const d of [[-1, 0], [1, 0], [0, -1], [0, 1]]) {
                    home.step(from, d[0], d[1])
                    const now = all.find(t => t.activeFocus)
                    if (now && seen.indexOf(now) < 0) { seen.push(now); queue.push(now) }
                }
            }
            compare(seen.length, all.length)
        }
        function test_a_captured_window_comes_back_with_its_picture_data() { return rows() }
        function test_a_captured_window_comes_back_with_its_picture(data) {
            const seen = String(Qt.createComponent("Studio", "RecentList").url).replace("RecentList.qml", "home-file.jpg") + "?1"
            studio.recentLive = [{ kind: "screen", label: "Mon jeu", picture: seen }]
            Theme.paletteName = data.tag; wait(260)
            const tile = home.tilesOf(home, []).find(t => t.entry.live === "Mon jeu"), file = home.tilesOf(home, []).find(t => t.entry.path === "C:/b.mkv")
            verify(tile); verify(file)
            const art = findChild(tile, "home-art"); verify(art)
            tryCompare(art, "pictured", true); compare(findChild(file, "home-art").pictured, false)
            tile.forceActiveFocus(); wait(200); keyClick(Qt.Key_Return)
            compare(JSON.stringify(studio.liveCalls), JSON.stringify([["screen", "Mon jeu"]]))
        }
        function test_the_list_shows_pictures_and_captured_windows() {
            Theme.paletteName = "light"
            studio.recentLive = [{ kind: "screen", label: "Mon jeu", picture: "" }]
            compare(list.entries.length, 3); verify(list.clearable)
            const live = findChild(list, "home-recent-0"); verify(live); live.open()
            compare(JSON.stringify(studio.liveCalls), JSON.stringify([["screen", "Mon jeu"]]))
            verify(!findChild(list, "home-pin-0").visible)
        }
        function test_pin_does_not_open_the_file() {
            Theme.paletteName = "tiles"; wait(100)
            const tile = home.tilesOf(home, []).find(t => t.entry.path === "C:/a.mkv")
            studio.pinCalls = []
            mouseClick(tile, tile.width - 22, 22)
            compare(JSON.stringify(studio.pinCalls), JSON.stringify([["C:/a.mkv", false]]))
        }
        function test_first_start_asks_for_a_palette_once() {
            verify(!first.visible)
            first.allowed = true; verify(first.visible)
            verify(findChild(first, "set-palette-wide"))
            const done = findChild(first, "first-theme-done"), whole = first.height
            first.anchors.fill = undefined; first.width = 620; first.height = 380; wait(50)
            const at = done.mapToItem(first, 0, 0)
            verify(at.y > 0 && at.y + done.height < first.height && at.x + done.width < first.width, "the button stays in sight")
            first.finish(); verify(!first.visible)
            first.allowed = false
        }
    }
}
