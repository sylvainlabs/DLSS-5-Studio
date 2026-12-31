// 设置 → 外观 → 界面配色: the palettes, each drawn as a small window in its own colours.
import QtQuick
import QtQuick.Layouts
import "Keyboard.js" as K

Flow {
    id: picker
    objectName: "set-palette"
    readonly property string current: Theme.night ? "console" : Theme.studio ? "studio" : Theme.tiles ? "tiles" : Theme.duo ? "duo" : Theme.wide ? "wide" : "light"
    spacing: 12
    padding: 12
    Repeater {
        model: [
            { id: "light", name: qsTr("浅色"), note: qsTr("清爽易读，适合入门"), bg: "#EDF1E6", card: "#FFFFFF", ink: "#10241E", accent: "#0C6B58", action: "#FF6A3D", r: 5 },
            { id: "console", name: qsTr("深色"), note: qsTr("深灰底，晚上看着更舒服"), bg: "#121519", card: "#252A30", ink: "#F1F4F6", accent: "#5FD0B0", action: "#FF6A3D", r: 5 },
            { id: "studio", name: qsTr("彩虹"), note: qsTr("LGBT 旗帜的六种颜色"), bg: "#110D18", card: "#D91C2B", ink: "#F7F3FC", accent: "#FFFFFF", action: "#FFDD00", r: 5 },
            { id: "tiles", name: qsTr("绿色磁贴") + " (Xbox)", note: qsTr("大磁贴铺满首页，像游戏机"), bg: "#101210", card: "#107C10", ink: "#FFFFFF", accent: "#FFFFFF", action: "#107C10", r: 3 },
            { id: "duo", name: qsTr("红蓝方块") + " (Switch)", note: qsTr("一排大方块，简单直接"), bg: "#EBEBEB", card: "#00A5D4", ink: "#2D2D2D", accent: "#FFFFFF", action: "#E60012", r: 3 },
            { id: "wide", name: qsTr("炭黑大屏") + " (PS5)", note: qsTr("整个窗口只突出一件事"), bg: "#0B0C17", card: "#383A44", ink: "#FFFFFF", accent: "#7DC1FF", action: "#FFFFFF", r: 7 }
        ]
        delegate: Item {
            id: tile
            required property var modelData
            readonly property string kind: ["tiles", "duo", "wide"].indexOf(modelData.id) >= 0 ? modelData.id : ""
            readonly property bool on: picker.current === modelData.id
            objectName: "set-palette-" + modelData.id
            width: Math.max(150, Math.min(230, Math.floor((picker.width - 2 * picker.padding - 2 * picker.spacing) / 3)))
            height: shot.height + 8 + words.implicitHeight
            activeFocusOnTab: true
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.name
            Accessible.description: modelData.note
            Accessible.checked: on
            Accessible.onPressAction: choose()
            Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
            Keys.onPressed: event => K.activate(event, () => tile.choose())
            function choose() { studio.setPreference("palette", modelData.id) }
            Rectangle {
                id: shot
                width: parent.width
                height: Math.round(width * 0.56)
                radius: 8
                color: tile.modelData.bg
                border.width: tile.on || tile.activeFocus ? 2 : 1
                border.color: tile.on || tile.activeFocus ? Theme.accent : hover.hovered ? Theme.stroke2 : Theme.stroke
                Rectangle { x: 10; y: 10; width: 34; height: 5; radius: 2; color: tile.modelData.ink }
                Row {
                    visible: tile.modelData.id === "studio"
                    x: 8; width: parent.width - 16
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 2
                    Repeater { model: Theme.flag; Rectangle { required property var modelData; width: parent.width / 6; height: 5; color: modelData } }
                }
                // The console-like palettes: their own home page in small.
                Item {
                    id: mini
                    visible: tile.kind !== ""
                    x: 10; y: 24; width: parent.width - 20; height: parent.height - 34
                    Repeater {
                        model: tile.kind === "tiles" ? 9 : 0
                        Rectangle {
                            required property int index
                            readonly property real u: (mini.width - 5 * 4) / 6
                            readonly property real v: (mini.height - 4) / 2
                            x: index === 0 ? 0 : (2 + (index - 1) % 4) * (u + 4); y: index > 4 ? v + 4 : 0
                            width: index === 0 ? 2 * u + 4 : u; height: index === 0 ? mini.height : v
                            radius: 2; color: index === 0 ? "#17351A" : tile.modelData.card
                        }
                    }
                    Repeater {
                        model: tile.kind === "duo" ? 9 : 0
                        Rectangle {
                            required property int index
                            readonly property bool big: index < 4
                            readonly property real u: (mini.width - 3 * 5) / 4
                            width: big ? u : 9; height: width; radius: big ? 2 : 5
                            x: big ? index * (u + 5) : mini.width / 2 + (index - 6) * 16 - 4
                            y: big ? 0 : Math.min(u + 7, mini.height - 9)
                            color: big ? ["#E60012", "#00A5D4", "#8A8A8A", "#B5B5B5"][index] : "#FFFFFF"
                            border.width: big ? 0 : 1; border.color: "#C0C0C0"
                        }
                    }
                    Repeater {
                        model: tile.kind === "wide" ? 6 : 0
                        Rectangle {
                            required property int index
                            width: index === 0 ? 17 : 12; height: width; radius: 4
                            x: index === 0 ? 0 : 5 + index * 16
                            color: index === 0 ? "#0070D1" : tile.modelData.card
                        }
                    }
                    Rectangle { visible: tile.kind === "wide"; y: mini.height - 28; width: mini.width * 0.62; height: 7; radius: 2; color: tile.modelData.ink }
                    Rectangle { visible: tile.kind === "wide"; y: mini.height - 14; width: 46; height: 14; radius: 7; color: tile.modelData.action }
                }
                Rectangle {
                    visible: tile.kind === ""
                    x: 10; y: 24; width: parent.width * 0.52; height: parent.height - 34
                    radius: tile.modelData.r; color: tile.modelData.card
                    Rectangle { x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 8; width: parent.width * 0.6; height: 4; radius: 2; color: tile.modelData.accent }
                }
                Column {
                    visible: tile.kind === ""
                    x: parent.width * 0.52 + 20; y: 24
                    width: parent.width - x - 10
                    spacing: 6
                    Repeater {
                        model: 3
                        Rectangle { required property int index; width: parent.width * (1 - 0.18 * index); height: 5; radius: 2; color: tile.modelData.ink; opacity: 0.35 }
                    }
                }
                Rectangle {
                    visible: tile.kind === ""
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 10
                    width: parent.width * 0.48 - 30; height: 14; radius: tile.modelData.r; color: tile.modelData.action
                }
            }
            Column {
                id: words
                anchors.top: shot.bottom
                anchors.topMargin: 8
                width: parent.width
                spacing: 2
                Text {
                    width: parent.width
                    text: tile.modelData.name
                    color: tile.on ? Theme.accent : Theme.t1
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsBody
                    font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap
                }
                Text {
                    width: parent.width
                    text: tile.modelData.note
                    color: Theme.t2
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.fsSmall
                    wrapMode: Text.WordWrap
                }
            }
            HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: tile.choose() }
        }
    }
}
