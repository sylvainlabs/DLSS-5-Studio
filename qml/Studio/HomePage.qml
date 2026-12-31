// 首页: what to improve on the left (a game window first, the other sources under it), what
// was used last on the right. A narrow window stacks the two.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Recents.js" as Recents

VPage {
    id: root
    signal requestPage(string page)
    signal requestOnboarding()
    signal requestGuide()
    readonly property Item onboardingEntry: guideEntry
    readonly property alias sourceViewport: homeScroll
    readonly property bool compact: height < 500
    readonly property bool twoColumns: width >= 940
    // The tiles come up one after another when the application opens too, not only on the way
    // back from another page. They wait for the window to be drawing, and for the first-run
    // choice of a theme (waiting) that covers them.
    property bool waiting: false
    property bool opened: false
    property real pace: 1 // slower when the application opens than on the way back here
    readonly property bool holding: current && !opened && !Theme.reduced
    onEnter: { opened = true; if (consoleHome.item) consoleHome.item.enter() }
    FrameAnimation {
        property int seen: 0
        running: root.holding && !root.waiting && root.width > 0
        onTriggered: if (++seen >= 4) { root.pace = 3; root.enter(); root.pace = 1 }
    }
    component Rise: VRise { page: root; from: 34; small: 0.93; step: 65; hold: root.holding; pace: root.pace }
    function captureCard() {
        if (Theme.consoleHome) return consoleHome.item ? consoleHome.item.find("capture") : null
        for (let i = 0; i < sourceCards.count; ++i) {
            const slot = sourceCards.itemAt(i)
            if (slot && slot.modelData.act === "capture") return slot.card
        }
        return null
    }

    // The background of the three console-like palettes and of the rainbow one.
    Image {
        anchors.fill: parent
        readonly property bool shown: (Theme.consoleHome || Theme.rainbow) && !(studio.backgroundImage ?? "")
        visible: shown
        source: shown ? "home-" + (Theme.rainbow ? "rainbow" : Theme.paletteName) + ".jpg" : ""
        fillMode: Theme.duo ? Image.Stretch : Image.PreserveAspectCrop
        asynchronous: true
    }

    Flickable {
        id: homeScroll
        objectName: "source-card-scroll"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 48
        anchors.bottom: guideRow.top
        anchors.bottomMargin: 8
        contentWidth: width
        contentHeight: Math.max(height, (Theme.consoleHome ? (consoleHome.item ? consoleHome.item.implicitHeight : 0) : homeContent.implicitHeight) + 24)
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: VScrollBar { }
    }

    Loader {
        id: consoleHome
        parent: homeScroll.contentItem
        active: Theme.consoleHome
        width: homeScroll.width
        sourceComponent: ConsoleHome {
            viewport: homeScroll
            holding: root.holding
            pace: root.pace
            onActivated: act => root.activate(act)
            onClearRequested: clearRecentConfirm.open()
        }
    }
    function activate(act) {
        studio.logUi("ui-source", "home card act=" + act)
        switch (act) {
        case "file": studio.openFileDialog(); break
        case "capture": studio.openCaptureDialog(); break
        case "ps5": studio.openPs5Dialog(); break
        case "moonlight": studio.openMoonlightDialog(); break
        case "xbox": studio.openXboxDialog(); break
        case "screen": studio.openScreenCaptureDialog(); break
        case "network": studio.openNetworkDialog(); break
        case "playlist": studio.showPlaylist(); break
        case "settings": root.requestPage("set"); break
        case "resume": studio.resumeLastSource(); break
        }
    }

    GridLayout {
        id: homeContent
        visible: !Theme.consoleHome
        parent: homeScroll.contentItem
        width: Math.min(1120, homeScroll.width - 64)
        x: Math.round((homeScroll.width - width) / 2)
        y: Math.max(8, Math.round((homeScroll.height - implicitHeight) * 0.4))
        columns: root.twoColumns ? 2 : 1
        columnSpacing: 32
        rowSpacing: root.compact ? 12 : 24

        RowLayout {
            id: hello
            Layout.columnSpan: homeContent.columns
            spacing: 14
            Image {
                objectName: "home-logo"
                source: Theme.logoImage
                sourceSize: root.compact ? Qt.size(34, 34) : Qt.size(52, 52)
            }
            ColumnLayout {
                spacing: 0
                Text {
                    objectName: "home-title"
                    text: "DLSS 5 Studio"
                    color: Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: root.compact ? 18 : 28
                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                }
                Text {
                    text: qsTr("想增强什么？")
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: root.compact ? Theme.fsBody : 15
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: srcGrid.spacing
            Flow {
                id: srcGrid
                Layout.fillWidth: true
                spacing: root.compact ? 8 : 12
                readonly property int perRow: width >= 600 ? 3 : 2
                readonly property int cardWidth: Math.floor((width - (perRow - 1) * spacing) / perRow)
                readonly property int cardHeight: root.compact ? 58 : 76
                // Capture subtitles name the last device. Remote Play always names
                // both supported transports, including before a console is saved.
                // Only the subtitle follows the live state. The cards themselves are a fixed
                // list: when the whole array was one binding, every Xbox / PC state change
                // (polling after sign-in) destroyed and rebuilt all six cards, and a click
                // landing during the rebuild was lost (field report 2026-10-02).
                function cardSub(act) {
                    switch (act) {
                    case "file": return qsTr("MP4 · MKV · 图片")
                    case "capture": return studio.hasCaptureSession ? studio.captureSessionSummary.split(" · ")[0] : qsTr("HDMI 采集设备")
                    case "ps5": return qsTr("PSN 远程 / 局域网")
                    case "moonlight": return studio.moonlight && studio.moonlight.state.lastLabel ? studio.moonlight.state.lastLabel : qsTr("Sunshine 主机")
                    case "xbox": return studio.xbox && studio.xbox.state.lastLabel ? studio.xbox.state.lastLabel : qsTr("账号登录 · 实验")
                    default: return qsTr("窗口或显示器")
                    }
                }
                Repeater {
                    id: sourceCards
                    model: [
                        { glyph: "monitor", title: qsTr("增强游戏或窗口"), act: "screen" },
                        { glyph: "folder", title: qsTr("打开视频"), act: "file" },
                        { glyph: "video", title: qsTr("采集卡"), act: "capture" },
                        { glyph: "gamepad", title: qsTr("PS5 / PS4 串流"), act: "ps5" },
                        { glyph: "gamepad", title: qsTr("Xbox 串流"), act: "xbox" },
                        { glyph: "cast", title: qsTr("PC 串流"), act: "moonlight" }
                    ]
                    delegate: Item {
                        id: slot
                        required property var modelData
                        required property int index
                        readonly property alias card: srcCard
                        // The game window is what most people come for: it gets the full width.
                        readonly property bool lead: modelData.act === "screen"
                        width: lead ? srcGrid.width : srcGrid.cardWidth
                        height: lead ? (root.compact ? 72 : 132) : srcGrid.cardHeight
                        Rise { target: slot; d: 1 + slot.index }
                      Rectangle {
                        id: srcCard
                        objectName: "home-source-" + modelData.act
                        readonly property var modelData: slot.modelData
                        anchors.fill: parent
                        radius: Theme.rCard
                        // The rainbow palette: one colour of the flag per tile.
                        readonly property color hue: Theme.flag[slot.index % 6]
                        readonly property color ink: Theme.rainbow ? Theme.flagInk[slot.index % 6] : Theme.t1
                        color: Theme.rainbow ? (cardHover.hovered ? Qt.lighter(hue, 1.12) : hue) : cardHover.hovered ? Theme.card2 : Theme.card
                        border.width: activeFocus ? 2 : Theme.rainbow ? 0 : 1
                        border.color: activeFocus ? (Theme.rainbow ? "#FFFFFF" : Theme.accent) : cardHover.hovered ? Theme.stroke2 : Theme.stroke
                        Behavior on color { ColorAnimation { duration: Theme.d(Theme.durFast) } }
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: sourceTitle.text
                        Accessible.description: sourceSubtitle.text
                        Accessible.onPressAction: activate()
                        function activationKey(key) {
                            return key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Space
                        }
                        Keys.onShortcutOverride: event => {
                            if (activationKey(event.key)) event.accepted = true
                        }
                        Keys.onPressed: event => {
                            if (!activationKey(event.key)) return
                            event.accepted = true
                            if (!event.isAutoRepeat) activate()
                        }
                        onActiveFocusChanged: {
                            if (!activeFocus) return
                            const top = mapToItem(homeScroll.contentItem, 0, 0).y
                            const bottom = top + height
                            const offset = bottom > homeScroll.contentY + homeScroll.height
                                ? bottom - homeScroll.height : Math.min(top, homeScroll.contentY)
                            homeScroll.contentY = Math.max(0, Math.min(offset, homeScroll.contentHeight - homeScroll.height))
                        }
                        function activate() {
                            root.activate(modelData.act)
                        }
                        scale: cardTap.pressed ? 0.985 : 1.0
                        Behavior on scale { NumberAnimation { duration: Theme.d(180) } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: slot.lead && !root.compact ? 24 : 14
                            anchors.rightMargin: slot.lead && !root.compact ? 24 : 12
                            spacing: slot.lead ? 20 : 12
                            Rectangle {
                                implicitWidth: slot.lead && !root.compact ? 60 : 36
                                implicitHeight: implicitWidth
                                radius: Theme.rCtl
                                color: Theme.rainbow ? Qt.alpha(srcCard.ink, 0.16) : Theme.accentSoft
                                VIcon {
                                    anchors.centerIn: parent
                                    name: modelData.glyph
                                    size: slot.lead && !root.compact ? 28 : 17
                                    color: Theme.rainbow ? srcCard.ink : Theme.accent
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: slot.lead ? 4 : 2
                                Text {
                                    id: sourceTitle
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    elide: Text.ElideRight
                                    text: modelData.title
                                    color: srcCard.ink
                                    font.family: Theme.fontUi
                                    font.pixelSize: slot.lead ? (root.compact ? 15 : 19) : 13
                                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                                }
                                Text {
                                    id: sourceSubtitle
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    elide: Text.ElideRight
                                    maximumLineCount: slot.lead ? 2 : 1
                                    wrapMode: slot.lead ? Text.WordWrap : Text.NoWrap
                                    text: slot.lead ? qsTr("游戏保持运行，增强后的画面显示在它上面。") : srcGrid.cardSub(modelData.act)
                                    color: Theme.rainbow ? srcCard.ink : Theme.t2
                                    font.family: Theme.fontUi
                                    font.pixelSize: slot.lead ? 13 : Theme.fsSmall
                                }
                            }
                            // PS5 手柄控制 is switched on for the capture card.
                            VTag {
                                visible: modelData.act === "capture" && studio.ps5Control.enabled === true
                                text: qsTr("PS5 手柄")
                                kind: "acc"
                            }
                            // Drawn like a button; the whole card is the target.
                            Rectangle {
                                visible: slot.lead
                                implicitWidth: leadText.implicitWidth + 36
                                implicitHeight: 40
                                radius: Theme.rCtl
                                color: Theme.rainbow ? "#FFFFFF" : Theme.action
                                Text {
                                    id: leadText
                                    anchors.centerIn: parent
                                    text: qsTr("选择窗口")
                                    color: Theme.rainbow ? "#8E0F1B" : Theme.actionInk
                                    font.family: Theme.fontUi
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                                }
                            }
                        }
                        HoverHandler { id: cardHover; cursorShape: Qt.PointingHandCursor }
                        ToolTip.visible: cardHover.hovered && (sourceTitle.truncated || sourceSubtitle.truncated)
                        ToolTip.text: sourceTitle.text + " · " + sourceSubtitle.text
                        TapHandler {
                            id: cardTap
                            onTapped: srcCard.activate()
                        }
                      }
                    }
                }
            }
            Flow {
                id: links
                Layout.fillWidth: true
                spacing: 8
                VButton {
                    objectName: "home-network"
                    text: qsTr("播放地址…")
                    iconName: "cast"
                    onClicked: studio.openNetworkDialog()
                }
                VButton {
                    objectName: "home-playlist"
                    text: qsTr("播放列表 · 导入文件夹"); iconName: "list"
                    onClicked: studio.showPlaylist()
                }
            }
        }

        ColumnLayout {
            id: side
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: !root.twoColumns
            Layout.preferredWidth: root.twoColumns ? 340 : -1
            spacing: 12

            // The last live source: capture card, console or screen capture. Absent when none.
            Rectangle {
                id: resume
                objectName: "home-resume"
                readonly property var last: studio.lastSource
                RecentKinds { id: resumeKinds }
                visible: last.kind !== undefined
                Layout.fillWidth: true
                implicitHeight: 76
                radius: Theme.rCard
                color: Theme.card
                border.width: 1
                border.color: Theme.stroke
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: resumePicture.visible ? 9 : 14
                    anchors.rightMargin: 12
                    spacing: 12
                    VIcon {
                        name: resume.last.kind === "screen" ? "monitor"
                            : resume.last.kind === "capture" ? "video"
                            : resume.last.kind === "network" ? "cast"
                            : "gamepad"
                        color: Theme.accent
                        visible: !resumePicture.visible
                    }
                    SeenPicture { id: resumePicture; picture: resume.last.picture || ""; implicitWidth: 72; implicitHeight: 41 }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            objectName: "home-resume-title"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: qsTr("继续上次")
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: 13
                            font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: text.length > 0
                            // The kind has its word on the line below.
                            text: (["screen", "ps5", "xbox", "moonlight"].indexOf(resume.last.kind) >= 0 && resume.last.label) || resume.last.summary || ""
                            color: Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "home-resume-kind"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: Recents.line(resumeKinds.of(resume.last), Recents.when(resume.last.ended))
                            color: Theme.t3
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            elide: Text.ElideRight
                        }
                    }
                    VButton {
                        objectName: "home-resume-go"
                        tip: qsTr("开始")
                        iconName: "play"
                        onClicked: studio.resumeLastSource()
                    }
                }
            }

            RecentList {
                id: recentBlock
                Layout.fillWidth: true
                onClearRequested: clearRecentConfirm.open()
            }
        }
    }

    // Over a picture the line at the bottom needs a ground of its own.
    Rectangle {
        visible: Theme.rainbow || (studio.backgroundImage ?? "") !== ""
        anchors.fill: guideRow
        anchors.margins: -8
        radius: Theme.rCtl + 6
        color: Qt.alpha(Theme.bgOuter, 0.86)
    }
    Row {
        id: guideRow
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 16
        spacing: 4
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("第一次使用？")
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
        }
        VButton {
            id: guideEntry
            objectName: "home-onboarding"
            text: qsTr("查看新手引导")
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: text
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus ? Theme.accent : Theme.stroke2
            onClicked: {
                forceActiveFocus()
                root.requestOnboarding()
            }
        }
        VButton {
            objectName: "home-guide"
            ghost: true
            text: qsTr("画质与采集速查指南")
            onClicked: root.requestGuide()
        }
    }

    // Small and quiet, on the free end of the same line.
    VButton {
        id: supportLink
        objectName: "home-support"
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: guideRow.verticalCenter
        visible: root.width >= guideRow.width + width + 56
        ghost: true
        opacity: supportHover.hovered || activeFocus ? 1 : 0.6
        HoverHandler { id: supportHover }
        text: qsTr("在 Tipeee 上支持")
        onClicked: Qt.openUrlExternally("https://fr.tipeee.com/sylvainlabs/")
    }

    Rise { target: hello; d: 0 }
    Rise { target: links; d: 7 }
    Rise { target: side; d: 3 }

    // Clearing only drops the history (the files stay on disk) and keeps what is pinned.
    VConfirm {
        id: clearRecentConfirm
        objectName: "home-clear-recent-confirm"
        glyph: "film"
        title: qsTr("清空最近播放记录？")
        text: qsTr("只清空这个列表，不会删除文件。已固定的保留。")
        acceptText: qsTr("清空")
        rejectText: qsTr("取消")
        onAccepted: studio.clearRecentFiles()
    }
}
