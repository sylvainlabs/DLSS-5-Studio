// Professional-view audioCol controls; settings remain in the shared bridge.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects

ColumnLayout {
    id: audioCol
    Layout.fillWidth: true
    spacing: 6
    VGroup {
        VRow {
            label: qsTr("音量")
            value: Math.round(studio.volume * 100) + "%"
            VSlider {
                implicitWidth: 150
                from: 0; to: studio.maximumVolume; value: studio.volume; inputScale: 100
                defaultValue: 1
                onMoved: value => studio.volume = value
            }
        }
        VRow {
            label: qsTr("静音")
            VSwitch {
                checked: studio.muted
                onToggled: checked => studio.muted = checked
            }
        }
        VRow {
            visible: studio.sourceKind === "capture"
            label: qsTr("本机音频监听")
            hint: qsTr("关闭后仍可录制和保存回放；本机不播放采集声音")
            VSwitch {
                objectName: "pro-capture-audio-monitor"
                checked: studio.preferences.captureAudioMonitor !== false
                onToggled: v => studio.setPreference("captureAudioMonitor", v)
            }
        }
        VRow {
            label: qsTr("声音同步")
            hint: studio.audioSyncMode === 0 ? (studio.audioSyncLive ? qsTr("软件估算补偿 ") + studio.audioCompensationMs.toFixed(0) + " ms" : qsTr("自动估算 · 采集卡 / PS5 实时输入时生效"))
                  : studio.audioSyncMode === 1 ? qsTr("手动偏移 · 实时输入时生效") : qsTr("关闭补偿")
            VSeg {
                options: [{ id: "0", label: qsTr("自动估算") }, { id: "1", label: qsTr("手动") }, { id: "2", label: qsTr("关闭", "off") }]
                current: String(studio.audioSyncMode)
                onPicked: id => studio.audioSyncMode = Number(id)
            }
        }
        VRow {
            label: qsTr("音频偏移")
            hint: qsTr("正值延后声音、负值提前声音（仅手动模式生效）")
            value: studio.audioOffsetMs + " ms"
            VSlider {
                implicitWidth: 150
                center: true
                from: -250; to: 250; value: studio.audioOffsetMs; enabledControl: studio.audioSyncMode === 1
                onMoved: value => studio.audioOffsetMs = Math.round(value)
            }
        }
        VRow {
            label: qsTr("输出设备与声道")
            hintInline: true
            hint: studio.audioOutputStatus || qsTr("选择播放设备、强制立体声下混或 HDMI 直通")
            VButton {
                objectName: "pro-audio-more"
                text: qsTr("更多音频设置…")
                ghost: true
                onClicked: studio.openAudioDialog()
            }
        }
    }
    VEyebrow { text: qsTr("音轨") }
    Text {
        visible: studio.audioTracks.length === 0
        text: qsTr("当前源没有可选音轨。")
        color: Theme.t3
        font.family: Theme.fontUi
        font.pixelSize: Theme.fsSmall
    }
    Repeater {
        model: studio.audioTracks
        delegate: Rectangle {
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: 44
            radius: 12
            color: Theme.card2
            border.width: 1
            border.color: studio.selectedAudioTrack === modelData.index ? Theme.accent : Theme.stroke
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 12
                VEqBars {
                    active: studio.selectedAudioTrack === modelData.index && studio.running && !studio.paused
                    opacity: studio.selectedAudioTrack === modelData.index ? 1 : 0.6
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: modelData.label
                        color: Theme.t1
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    Text {
                        text: modelData.channels > 0 ? modelData.channels + qsTr(" 声道") : ""
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: 11
                    }
                }
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: studio.selectedAudioTrack = modelData.index }
        }
    }
}
