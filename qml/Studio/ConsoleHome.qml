// 首页 for the three console-like palettes. The same sources and history as HomePage.qml:
//   tiles  a large tile, a wall of small ones, the history in a row;
//   duo    one row of large squares, round buttons under it;
//   wide   a row of small icons; the one under the pointer or the focus fills the page.
// Arrow keys go to the nearest tile, Enter opens it.
import QtQuick
import QtQuick.Controls
import "Keyboard.js" as K
import "Recents.js" as Recents

Item {
    id: root
    objectName: "console-home"
    property Flickable viewport: null
    signal activated(string act)
    signal clearRequested()
    // From HomePage: the tiles come up, the nearest to the top left corner first.
    signal enter()
    property bool holding: false
    property real pace: 1
    readonly property real pad: Math.max(24, Math.min(64, width * 0.045))
    readonly property real room: Math.min(1320, width - 2 * pad)
    readonly property real edge: Math.round((width - room) / 2)
    implicitHeight: page.item ? page.item.implicitHeight : 0
    height: Math.max(implicitHeight, viewport ? viewport.height : 0)

    readonly property var sources: [
        { act: "screen", title: qsTr("增强游戏或窗口"), sub: qsTr("游戏保持运行，增强后的画面显示在它上面。"), go: qsTr("选择窗口") },
        { act: "file", title: qsTr("打开视频"), sub: qsTr("MP4 · MKV · 图片") },
        { act: "capture", title: qsTr("采集卡"), sub: qsTr("HDMI 采集设备") },
        { act: "ps5", title: qsTr("PS5 / PS4 串流"), sub: qsTr("PSN 远程 / 局域网") },
        { act: "xbox", title: qsTr("Xbox 串流"), sub: qsTr("账号登录 · 实验") },
        { act: "moonlight", title: qsTr("PC 串流"), sub: qsTr("Sunshine 主机") },
        { act: "network", title: qsTr("播放地址…"), sub: "" },
        { act: "playlist", title: qsTr("播放列表 · 导入文件夹"), sub: "" },
        { act: "settings", title: qsTr("设置"), sub: "" }]
    readonly property RecentKinds kinds: RecentKinds { }
    readonly property var history: {
        const last = studio.lastSource || ({}), list = [], first = []
        if (last.kind !== undefined) first.push({ act: "resume", kind: last.kind, type: kinds.of(last), title: qsTr("继续上次"), sub: last.summary || "", picture: last.picture || "", when: Recents.when(last.ended) })
        for (const s of studio.recentLive || []) list.push({ act: "resume", kind: s.kind, live: s.label, type: kinds.of(s), title: s.label, sub: "", picture: s.picture || "", ended: s.ended || 0 })
        for (const e of (studio.recentFiles || []).filter(e => e.pinned || last.kind !== "file" || e.path !== last.label)) // the last one has its tile
            list.push({ act: "", type: kinds.of(e), path: e.path, network: e.network === true, picture: e.picture || "", title: e.label, sub: e.exists ? (e.folder || "") : qsTr("文件已不存在"), pinned: e.pinned === true, gone: !e.exists, ended: e.ended || 0 })
        return first.concat(Recents.byEnd(list).map(e => Object.assign(e, { when: Recents.when(e.ended) })))
    }
    readonly property bool clearable: (studio.recentFiles || []).some(e => !e.pinned) || (studio.recentLive || []).length > 0 || ((studio.lastSource || ({})).picture || "") !== ""
    function open(entry) {
        if (entry.live) studio.resumeRecentLive(entry.kind, entry.live)
        else if (entry.act) activated(entry.act)
        else if (!entry.gone) studio.openPath(entry.path)
    }
    function tilesOf(item, out) {
        for (const c of item.children) { if (c.isTile === true && c.visible) out.push(c); tilesOf(c, out) }
        return out
    }
    function find(act) { return tilesOf(root, []).find(t => t.entry.act === act) || null }
    function step(from, dx, dy) {
        const a = from.mapToItem(root, from.width / 2, from.height / 2)
        let best = null, score = 1e9
        for (const t of tilesOf(root, [])) {
            if (t === from) continue
            const b = t.mapToItem(root, t.width / 2, t.height / 2)
            const along = (b.x - a.x) * dx + (b.y - a.y) * dy, off = Math.abs((b.x - a.x) * dy) + Math.abs((b.y - a.y) * dx)
            if (along > 4 && along + 2.5 * off < score) { best = t; score = along + 2.5 * off }
        }
        if (best) best.forceActiveFocus(Qt.TabFocusReason)
    }
    function reveal(item) {
        if (!viewport) return
        const top = item.mapToItem(viewport.contentItem, 0, 0).y - 12, bottom = top + item.height + 40
        if (top < viewport.contentY) viewport.contentY = Math.max(0, top)
        else if (bottom > viewport.contentY + viewport.height) viewport.contentY = Math.min(viewport.contentHeight - viewport.height, bottom - viewport.height)
    }

    component Label: Text {
        color: Theme.t1
        font.family: Theme.fontUi
        elide: Text.ElideRight
    }
    // One thing to open. The look around it belongs to the layout; focus, click, keys and the pin are shared.
    component Tile: Item {
        id: tile
        required property var entry
        property real corner: Theme.rCard
        property color fill: "#16181C" // under the picture: a light one shows at its round corners
        property bool caption: true
        readonly property bool file: entry.act === ""
        property color ring: Theme.duo ? "#00B4DC" : Theme.t1
        readonly property bool isTile: true
        readonly property bool hot: hover.hovered || activeFocus
        signal lit()
        property Item riseItem: tile // what comes up with it: a round button has its name under it
        VRise {
            page: root; target: tile.riseItem; hold: root.holding; pace: root.pace
            from: 34; small: 0.9; step: 65
            order: () => { const p = tile.mapToItem(root, 0, 0); return Math.min(9, Math.max(0, p.x / 230 + p.y / 200)) }
        }
        objectName: entry.act ? "home-source-" + entry.act : "home-recent-tile"
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: entry.title
        Accessible.description: Recents.line(entry.type, entry.sub, entry.when)
        Accessible.onPressAction: root.open(entry)
        Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
        Keys.onPressed: event => {
            const d = event.key === Qt.Key_Left ? [-1, 0] : event.key === Qt.Key_Right ? [1, 0] : event.key === Qt.Key_Up ? [0, -1] : event.key === Qt.Key_Down ? [0, 1] : null
            if (d) { event.accepted = true; root.step(tile, d[0], d[1]) }
            else K.activate(event, () => root.open(tile.entry))
        }
        onActiveFocusChanged: if (activeFocus) { root.reveal(tile); lit() }
        scale: tap.pressed ? 0.97 : 1
        Behavior on scale { NumberAnimation { duration: Theme.d(120) } }
        Rectangle {
            anchors.fill: parent
            anchors.margins: -5
            radius: tile.corner + 5
            color: "transparent"
            border.width: 3
            border.color: tile.ring
            opacity: tile.hot ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.d(120) } }
        }
        Rectangle {
            anchors.fill: parent
            radius: tile.corner
            color: tile.entry.gone ? Theme.card2 : tile.fill
            border.width: tile.entry.gone ? 1 : 0
            border.color: Theme.stroke2
        }
        Art {
            objectName: "home-art"
            visible: tile.caption && !tile.entry.gone
            entry: tile.entry
            anchors.fill: parent
            corner: tile.corner
        }
        Label {
            visible: tile.caption
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.leftMargin: 14; anchors.rightMargin: 12; anchors.bottomMargin: tileWhen.visible ? 11 + tileWhen.height : 11
            id: tileTitle
            text: tile.entry.gone ? tile.entry.title + "\n" + tile.entry.sub : tile.entry.title
            color: tile.entry.gone ? Theme.t2 : "#FFFFFF"
            font.pixelSize: 14
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            maximumLineCount: tile.entry.gone ? 3 : 2
        }
        Label {
            id: tileWhen
            objectName: "home-recent-when"
            visible: tile.caption && text !== ""
            anchors.left: tileTitle.left; anchors.right: tileTitle.right; anchors.top: tileTitle.bottom
            text: tile.entry.when || ""
            color: tile.entry.gone ? Theme.t2 : "#D8DCE2"
            font.pixelSize: 12
        }
        Rectangle {
            objectName: "home-recent-type"
            readonly property string word: tile.entry.type || ""
            visible: tile.caption && word !== ""
            x: 8; y: 8
            width: Math.min(typeText.implicitWidth + 16, tile.width - 16 - (tile.file ? 34 : 0)); height: 22; radius: 11
            color: "#A0000000"
            Label { id: typeText; anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 12); text: parent.word; color: "#FFFFFF"; font.pixelSize: 11; font.weight: Font.DemiBold }
        }
        HoverHandler { id: hover; cursorShape: tile.entry.gone ? Qt.ArrowCursor : Qt.PointingHandCursor; onHoveredChanged: if (hovered) tile.lit() }
        TapHandler { id: tap; gesturePolicy: TapHandler.WithinBounds; onTapped: point => { if (!pin.visible || !pin.contains(pin.mapFromItem(tile, point.position))) root.open(tile.entry) } }
        Rectangle {
            id: pin
            objectName: "home-tile-pin"
            visible: tile.file && (tile.hot || tile.entry.pinned === true)
            anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
            width: 30; height: 30; radius: 15
            color: tile.entry.pinned ? Theme.action : "#A0000000"
            VIcon { anchors.centerIn: parent; name: "pin"; size: 15; color: tile.entry.pinned ? Theme.actionInk : "#FFFFFF" }
            HoverHandler { id: pinHover }
            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: studio.setRecentPinned(tile.entry.path, !tile.entry.pinned) }
            ToolTip.visible: pinHover.hovered
            ToolTip.delay: 400
            ToolTip.text: tile.entry.pinned ? qsTr("取消固定") : qsTr("固定，始终保留在列表里")
        }
    }
    // The scene of a source or, for something opened before, the last picture seen in it. The words
    // of the tile stand on the dark end.
    component Art: Item {
        id: art
        property var entry: ({})
        property bool plain: false
        readonly property bool pictured: seen.status === Image.Ready
        readonly property string scene: entry.act === "resume" ? (entry.kind || "file") : entry.act || (entry.network ? "network" : "file")
        property real corner: 0 // the ring around a tile is round, so is the picture in it
        RoundPicture { id: seen; anchors.fill: parent; picture: art.entry.picture || ""; corner: art.corner; shade: !art.plain; cache: false }
        RoundPicture { anchors.fill: parent; visible: !art.pictured; picture: visible ? Qt.resolvedUrl("home-" + art.scene + ".jpg") : ""; corner: art.corner; shade: !art.plain }
    }
    component Head: Row {
        spacing: 14
        Image { source: Theme.logoImage; sourceSize.width: 44; sourceSize.height: 44; anchors.verticalCenter: parent.verticalCenter }
        Label { text: "DLSS 5 Studio"; font.pixelSize: 22; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
    }
    component HistoryTitle: Item {
        width: root.room
        height: 32
        visible: root.history.length > 0
        Label { text: qsTr("最近"); font.pixelSize: 18; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
        VButton { anchors.right: parent.right; visible: root.clearable; ghost: true; text: qsTr("清空"); onClicked: root.clearRequested() }
    }

    Loader {
        id: page
        width: parent.width
        height: Math.max(root.height, item ? item.implicitHeight : 0)
        sourceComponent: Theme.tiles ? tilesPage : Theme.duo ? duoPage : widePage
    }

    Component {
        id: tilesPage
        Item {
            implicitHeight: wall.y + wall.implicitHeight + 16
            Column {
                id: wall
                x: root.edge; y: 10
                width: root.room
                spacing: 18
                readonly property bool broad: root.room >= 860
                readonly property int gap: 14
                readonly property int unit: broad ? Math.floor((root.room - 4 * gap) / 6.6) : Math.floor((root.room - 3 * gap) / 4)
                Head { }
                Flow {
                    width: parent.width
                    spacing: wall.gap
                    Tile {
                        id: lead
                        entry: root.sources[0]
                        width: wall.broad ? root.room - 4 * (wall.unit + wall.gap) : root.room
                        height: wall.broad ? 2 * wall.unit + wall.gap : 170
                        caption: false
                        Art {
                            entry: lead.entry
                            corner: lead.corner
                            anchors.fill: parent
                        }
                        Column {
                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                            anchors.margins: 24
                            spacing: 8
                            Label { width: parent.width * (wall.broad ? 1 : 0.56); color: "#FFFFFF"; text: lead.entry.title; font.pixelSize: wall.broad ? 25 : 21; font.weight: Font.DemiBold; wrapMode: Text.Wrap; maximumLineCount: 2 }
                            Label { width: parent.width; visible: wall.broad; text: lead.entry.sub; color: "#D6E8D8"; font.pixelSize: 14; wrapMode: Text.Wrap; maximumLineCount: 2 }
                            Rectangle {
                                width: goText.implicitWidth + 40; height: 42; radius: 4; color: Theme.action
                                Label { id: goText; anchors.centerIn: parent; text: lead.entry.go; color: Theme.actionInk; font.pixelSize: 15; font.weight: Font.DemiBold }
                            }
                        }
                    }
                    Grid {
                        columns: 4
                        spacing: wall.gap
                        Repeater {
                            model: root.sources.slice(1)
                            Tile { required property var modelData; entry: modelData; width: wall.unit; height: wall.broad ? wall.unit : Math.min(wall.unit, 130) }
                        }
                    }
                }
                HistoryTitle { }
                Flow {
                    width: parent.width
                    spacing: wall.gap
                    readonly property int across: wall.broad ? 5 : 3
                    Repeater {
                        model: root.history
                        Tile {
                            required property var modelData
                            entry: modelData
                            width: Math.floor((root.room - (parent.across - 1) * wall.gap) / parent.across); height: Math.round(width * 0.56)
                        }
                    }
                }
            }
        }
    }

    Component {
        id: duoPage
        Item {
            id: duo
            property var shown: root.sources[0]
            implicitHeight: 90 + square + 220
            readonly property int square: Math.max(150, Math.min(236, Math.floor(Math.min(root.room / 4.4, root.height * 0.36))))
            readonly property real lift: Math.max(0, (root.height - implicitHeight) * 0.35)
            Head { x: root.edge; y: 10 }
            Label { x: root.edge; y: duo.lift + 72; width: root.room; text: duo.shown.title; color: Theme.accent; font.pixelSize: 20; font.weight: Font.DemiBold }
            Flickable {
                id: rail
                x: 0; y: duo.lift + 98
                width: root.width; height: duo.square + 20
                contentWidth: squares.width + 2 * root.edge
                contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                function show(item) {
                    const x = item.mapToItem(contentItem, 0, 0).x
                    if (x - root.edge < contentX) contentX = Math.max(0, x - root.edge)
                    else if (x + item.width + root.edge > contentX + width) contentX = Math.min(contentWidth - width, x + item.width + root.edge - width)
                }
                Row {
                    id: squares
                    x: root.edge; y: 10
                    spacing: 16
                    Tile {
                        id: first
                        entry: root.sources[0]
                        width: duo.square; height: duo.square; corner: 4; caption: false
                        onLit: duo.shown = entry
                        onActiveFocusChanged: if (activeFocus) rail.show(first)
                        Art { entry: first.entry; plain: true; corner: first.corner; anchors.fill: parent }
                    }
                    Repeater {
                        model: root.history
                        Tile {
                            id: past
                            required property var modelData
                            entry: modelData
                            width: duo.square; height: duo.square; corner: 4
                            onLit: duo.shown = entry
                            onActiveFocusChanged: if (activeFocus) rail.show(past)
                        }
                    }
                }
            }
            Flow {
                id: round
                readonly property int slot: Math.max(100, Math.min(122, Math.floor(root.room / 8)))
                y: rail.y + rail.height + 22
                width: Math.min(root.room, 8 * slot)
                anchors.horizontalCenter: parent.horizontalCenter
                Repeater {
                    model: root.sources.slice(1)
                    Item {
                        id: cell
                        required property var modelData
                        width: round.slot; height: 136
                        Tile {
                            id: dot
                            riseItem: cell
                            entry: cell.modelData
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 6
                            width: 84; height: 84; corner: 42; caption: false
                            onLit: duo.shown = entry
                            Image { anchors.fill: parent; source: "home-round-" + dot.entry.act + ".png"; mipmap: true }
                        }
                        Label {
                            anchors.top: dot.bottom; anchors.topMargin: 8
                            width: parent.width - 8; x: 4
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.modelData.title; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 2; lineHeight: 0.95
                        }
                    }
                }
            }
            VButton { anchors.right: parent.right; anchors.rightMargin: root.edge; y: duo.lift + 66; visible: root.clearable; ghost: true; text: qsTr("清空"); onClicked: root.clearRequested() }
        }
    }

    Component {
        id: widePage
        Item {
            id: wide
            property var shown: root.sources[0]
            implicitHeight: 510
            readonly property int icon: Math.max(60, Math.min(84, Math.floor((root.room - 9 * 14) / 9.4)))
            Row {
                id: icons
                x: root.edge; y: 22
                spacing: 14
                Repeater {
                    model: root.sources
                    Tile {
                        id: small
                        required property var modelData
                        readonly property bool on: wide.shown.act === modelData.act
                        entry: modelData
                        width: on ? wide.icon * 1.3 : wide.icon; height: width; corner: width * 0.22; caption: false
                        Behavior on width { NumberAnimation { duration: Theme.d(160); easing.type: Easing.OutCubic } }
                        onLit: wide.shown = entry
                        Art { entry: small.entry; plain: true; corner: small.corner; anchors.fill: parent }
                        Label {
                            anchors.top: parent.bottom; anchors.topMargin: 9
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width + 12
                            horizontalAlignment: Text.AlignHCenter
                            text: small.entry.title; color: small.on ? Theme.t1 : Theme.t2
                            font.pixelSize: 12; lineHeight: 0.95; wrapMode: Text.Wrap; maximumLineCount: 3
                        }
                    }
                }
            }
            // The source under the pointer, large on the right.
            Art {
                id: hero
                objectName: "home-hero"
                visible: root.room >= 860
                entry: wide.shown
                plain: true
                readonly property real space: past.y - icons.y - wide.icon * 1.3 - 40
                height: Math.min(space, 460); width: Math.min(root.room * 0.46, height * 1.4)
                anchors.right: parent.right; anchors.rightMargin: root.edge
                y: icons.y + wide.icon * 1.3 + 30 + (space - height) / 2
                onEntryChanged: if (!Theme.reduced) appear.restart()
                NumberAnimation { id: appear; target: hero; property: "opacity"; from: 0; to: 1; duration: Theme.d(260) }
            }
            Column {
                x: root.edge
                width: hero.visible ? root.room - hero.width - 24 : Math.min(root.room, 760)
                anchors.bottom: past.top
                anchors.bottomMargin: 34
                spacing: 12
                Label { width: parent.width; text: wide.shown.title; font.pixelSize: root.height < 520 ? 30 : 44; font.weight: Font.Light; wrapMode: Text.Wrap; maximumLineCount: 2 }
                Label { width: parent.width; visible: text.length > 0; text: wide.shown.sub; color: Theme.t2; font.pixelSize: 16; wrapMode: Text.Wrap; maximumLineCount: 2 }
                Rectangle {
                    objectName: "home-wide-go"
                    width: Math.max(190, go.implicitWidth + 72); height: 52; radius: 26; color: Theme.action
                    scale: goTap.pressed ? 0.97 : 1
                    Label { id: go; anchors.centerIn: parent; text: wide.shown.go || qsTr("打开"); color: Theme.actionInk; font.pixelSize: 17; font.weight: Font.DemiBold }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { id: goTap; onTapped: root.open(wide.shown) }
                }
            }
            Column {
                id: past
                x: root.edge
                width: root.room
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                spacing: 8
                HistoryTitle { }
                Flickable {
                    width: parent.width; height: root.history.length ? 112 : 0
                    contentWidth: cards.width + 12
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    Row {
                        id: cards
                        x: 6; y: 6
                        spacing: 16
                        Repeater {
                            model: root.history
                            Tile { required property var modelData; entry: modelData; width: Math.max(170, Math.floor((root.room - 12 - 4 * 16) / 5)); height: 100 }
                        }
                    }
                }
            }
        }
    }
}
