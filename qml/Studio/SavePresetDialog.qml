// save dialog: source/settings logic is owned by this component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DialogLayer {
    id: saveDialog
    objectName: "preset-save-dialog"
    key: "save"
    enterTriggersPrimary: true
    glyph: "plus"
    readonly property string kindLabel: studio.nodeMode === 1 ? qsTr("节点") : qsTr("列表")
    title: qsTr("另存为") + kindLabel + qsTr("预设")
    sub: kindLabel + qsTr("预设和") + (studio.nodeMode === 1 ? qsTr("列表") : qsTr("节点")) + qsTr("预设分开保存，互不影响；应用时只覆盖勾选的部分")
    dialogWidth: 580
    // presets.js currentItems: what the chain holds right now, one row per
    // node, with the parameters that matter.
    function nodeSummary(n) {
        switch (n.type) {
        case "sr": return studio.srTargetLabel + (studio.srQualityLabel(studio.videoSrQuality, true) ? " · " + studio.srQualityLabel(studio.videoSrQuality, true) : "")
        case "nr": { const l = studio.nrLayers.find(x => x.index === n.index); return l ? qsTr("强度 ") + l.intensity.toFixed(2) : "NR" }
        case "video-hdr": return qsTr("峰值 ") + (studio.videoHdrParams.peakNits || 1000) + " nits"
        case "protection": return studio.protectionRegions.length + qsTr(" / 4 个区域")
        case "color": return qsTr("调色参数")
        case "frame-generation": return studio.fgMultiplier + "X · " + (studio.fgBackendChoices.find(x => x.id === studio.fgBackendName) || {label: "FG"}).label
        }
        return ""
    }
    function nodeLabel(n) {
        if (n.type !== "nr") return n.label
        let k = 0
        for (const m of studio.chain) { if (m.type === "nr") ++k; if (m.index === n.index) break }
        return qsTr("NR 层 ") + k
    }
    readonly property var sameName: studio.presets.find(p => p.name === presetNameField.text.trim()) || null
    // Names are unique over both edit modes; only one of this mode can be replaced.
    readonly property bool replaceable: !!sameName && !sameName.builtin && sameName.nodeMode === (studio.nodeMode === 1)
    readonly property bool nameTaken: !!sameName && !replaceable
    function finish(name) {
        if (saveAsDefault.checked) {
            const saved = studio.presets.find(p => p.name === name && p.nodeMode === (studio.nodeMode === 1))
            if (saved) studio.setDefaultPreset(saved.index)
        }
        dialogHost.close()
    }
    function replace(name, mask) {
        const old = studio.presets.find(p => p.name === name)
        if (old && studio.overwritePreset(old.index, mask)) finish(name)
        else saveNote.text = qsTr("覆盖预设失败")
    }
    property var chosen: ({})
    property var parts: []
    function resetForOpen() {
        const current = studio.presetSaveParts
        const selected = {}
        for (const part of current) selected[part.id] = part.meaningful === true
        parts = current
        chosen = selected
        presetNameField.text = ""
        saveNote.text = ""
        saveAsDefault.checked = false
    }
    actions: [
        { label: qsTr("取消") },
        { label: qsTr("保存预设"), primary: true, icon: "check" }
    ]
    onActionTriggered: label => {
        if (label !== qsTr("保存预设")) { dialogHost.close(); return }
        const name = presetNameField.text.trim()
        if (name.length === 0) { saveNote.text = qsTr("预设需要一个名字"); return }
        let mask = 0
        const ids = ["chain", "color", "fg", "audio", "flow"]
        for (const part of parts) {
            const bit = ids.indexOf(part.id)
            if (bit >= 0 && chosen[part.id] === true) mask |= (1 << bit)
        }
        if (mask === 0) { saveNote.text = qsTr("至少选择一项内容"); return }
        if (replaceable) {
            dialogHost.confirm.ask(qsTr("覆盖预设「%1」？").arg(name), qsTr("预设里的内容会换成你现在的设置，无法撤销。"),
                                   qsTr("覆盖"), () => saveDialog.replace(name, mask))
            return
        }
        if (studio.savePresetAs(name, mask, studio.nodeMode === 1)) finish(name)
        else saveNote.text = qsTr("保存失败：名称可能已存在")
    }

    // .namebox: the name first, with a live note under it.
    ColumnLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 6
        Text { text: qsTr("预设名称"); color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: 12 }
        DialogTextField {
            id: presetNameField
            objectName: "preset-name"
            Layout.fillWidth: true
            placeholder: qsTr("例如：夜间游戏")
        }
        Text {
            objectName: "preset-name-hint"
            Layout.fillWidth: true
            text: saveDialog.nameTaken ? qsTr("已有同名预设，换一个名称才能保存")
                  : saveDialog.replaceable ? qsTr("已有同名预设，保存时会询问是否覆盖")
                  : presetNameField.text.trim().length > 0 ? qsTr("可以保存")
                  : qsTr("名称会显示在极简模式和导出页的预设菜单里")
            color: saveDialog.sameName ? Theme.warn : Theme.ok
            font.family: Theme.fontUi
            font.pixelSize: 11
        }
    }
    DialogSection { text: qsTr("将保存的内容 · 当前正在使用的") + saveDialog.kindLabel + qsTr("设置") }
    // .savelist: every node, a green dot when it runs; the list dims when
    // the effect chain itself is not part of the preset.
    ColumnLayout {
        objectName: "preset-save-list"
        Layout.fillWidth: true
        spacing: 4
        opacity: saveDialog.chosen["chain"] === true ? 1 : 0.45
        Behavior on opacity { NumberAnimation { duration: Theme.d(200) } }
        Repeater {
            model: saveDialog.shown ? studio.chain : []
            delegate: Rectangle {
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: 34
                radius: 8
                color: Theme.tint(0.03)
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10
                    Rectangle {
                        implicitWidth: 7; implicitHeight: 7; radius: 3.5
                        color: modelData.enabled ? Theme.ok : Theme.tint(0.25)
                    }
                    Text {
                        Layout.preferredWidth: 110
                        text: saveDialog.nodeLabel(modelData)
                        color: modelData.enabled ? Theme.t1 : Theme.t3
                        font.family: Theme.fontUi; font.pixelSize: 12
                        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        text: saveDialog.nodeSummary(modelData)
                        color: Theme.t3
                        font.family: Theme.fontUi; font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    VTag { visible: !modelData.enabled; text: qsTr("已关闭") }
                }
            }
        }
    }
    DialogSection { text: qsTr("选项") }
    DialogGroup {
        Repeater {
            model: saveDialog.shown ? saveDialog.parts : []
            delegate: VRow {
                required property var modelData
                label: qsTr("包含") + modelData.label
                hint: modelData.summary
                VSwitch {
                    objectName: "preset-part-" + modelData.id
                    // A part at its default is still offered, but starts off: a
                    // preset that stored nothing would be a surprise.
                    checked: saveDialog.chosen[modelData.id] === true
                    onToggled: checked => {
                        const c = Object.assign({}, saveDialog.chosen)
                        c[modelData.id] = checked
                        saveDialog.chosen = c
                    }
                }
            }
        }
        VRow {
            label: qsTr("保存后设为启动默认")
            hint: qsTr("下次启动软件时自动应用这个预设")
            VSwitch { id: saveAsDefault; objectName: "preset-save-default"; checked: false; onToggled: v => checked = v }
        }
    }
    Text {
        id: saveNote
        objectName: "preset-save-error"
        Layout.fillWidth: true
        Layout.topMargin: 6
        text: ""
        color: Theme.warn
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
        wrapMode: Text.WordWrap
    }
}
