// 首页 → 最近: the last sources, the one that ended last first. A pinned entry is never dropped.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Keyboard.js" as K
import "Recents.js" as Recents

Rectangle {
    id: root
    objectName: "home-recent"
    signal clearRequested()
    readonly property var entries: Recents.byEnd((studio.recentLive || []).map(s => ({ live: true, kind: s.kind, screenKind: s.screenKind, label: s.label, picture: s.picture || "", ended: s.ended || 0, exists: true })).concat(studio.recentFiles))
    readonly property RecentKinds kinds: RecentKinds { }
    readonly property bool clearable: entries.some(e => !e.pinned) || ((studio.lastSource || ({})).picture || "") !== ""
    implicitHeight: column.implicitHeight + 20
    radius: Theme.rCard
    color: Theme.card
    border.width: 1
    border.color: Theme.stroke

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.preferredHeight: Theme.ctlHeight
            Text {
                Layout.fillWidth: true
                text: qsTr("最近")
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: 13
                font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
            }
            VButton {
                objectName: "home-clear-recent"
                visible: root.clearable
                ghost: true
                text: qsTr("清空")
                tip: qsTr("只清空这个列表，不会删除文件。已固定的保留。")
                onClicked: root.clearRequested()
            }
        }
        Text {
            visible: root.entries.length === 0
            Layout.fillWidth: true
            Layout.margins: 4
            text: qsTr("最近打开的 5 个视频显示在这里。固定的不会被移除。")
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: root.entries
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property bool isImage: !modelData.live && !modelData.network && /\.(png|jpe?g|bmp|webp|tiff?)$/i.test(modelData.path)
                objectName: "home-recent-" + index
                Layout.fillWidth: true
                implicitHeight: 44
                radius: Theme.rCtl
                color: rowHover.hovered ? Theme.tint(0.06) : "transparent"
                border.width: activeFocus ? 2 : 0
                border.color: Theme.accent
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: modelData.label
                Accessible.description: root.kinds.of(modelData)
                Accessible.onPressAction: open()
                Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
                Keys.onPressed: event => K.activate(event, () => row.open())
                function open() {
                    if (modelData.live) studio.resumeRecentLive(modelData.kind, modelData.label)
                    else if (modelData.exists) studio.openPath(modelData.path)
                }
                HoverHandler { id: rowHover; cursorShape: row.modelData.exists ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler { onTapped: row.open() }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 4
                    spacing: 10
                    SeenPicture { id: seen; picture: row.modelData.picture || ""; implicitWidth: 60; implicitHeight: 34; opacity: row.modelData.exists ? 1 : 0.5 }
                    VIcon {
                        visible: !seen.visible
                        name: row.modelData.live ? "monitor" : row.modelData.network ? "cast" : row.isImage ? "image" : "film"
                        size: 16
                        color: Theme.t2
                        opacity: row.modelData.exists ? 1 : 0.5
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        opacity: row.modelData.exists ? 1 : 0.6
                        Text {
                            id: name
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.modelData.label
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsBody
                            elide: Text.ElideMiddle
                        }
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: text.length > 0
                            objectName: "home-recent-when-" + row.index
                            text: Recents.line(root.kinds.of(row.modelData), Recents.when(row.modelData.ended), row.modelData.exists ? row.modelData.folder : qsTr("文件已不存在"))
                            color: row.modelData.exists ? Theme.t3 : Theme.warn
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            elide: Text.ElideRight
                        }
                    }
                    Rectangle {
                        id: pin
                        visible: !row.modelData.live
                        readonly property bool on: row.modelData.pinned === true
                        objectName: "home-pin-" + row.index
                        implicitWidth: 32
                        implicitHeight: 32
                        radius: Theme.rCtl
                        color: on ? Theme.accentSoft : pinHover.hovered ? Theme.tint(0.08) : "transparent"
                        activeFocusOnTab: true
                        Accessible.role: Accessible.CheckBox
                        Accessible.checked: on
                        Accessible.name: tipText
                        Accessible.onPressAction: toggle()
                        readonly property string tipText: on ? qsTr("取消固定") : qsTr("固定，始终保留在列表里")
                        function toggle() { studio.setRecentPinned(row.modelData.path, !on) }
                        Keys.onShortcutOverride: event => event.accepted = K.isActivateKey(event)
                        Keys.onPressed: event => K.activate(event, () => pin.toggle())
                        VIcon { anchors.centerIn: parent; name: "pin"; size: 15; color: pin.on ? Theme.accent : Theme.t3 }
                        HoverHandler { id: pinHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: pin.toggle() }
                        ToolTip.visible: pinHover.hovered
                        ToolTip.delay: 400
                        ToolTip.text: tipText
                        VFocusRing {}
                    }
                }
                ToolTip.visible: rowHover.hovered && name.truncated && !pinHover.hovered
                ToolTip.delay: 600
                ToolTip.text: modelData.label
            }
        }
    }
}
