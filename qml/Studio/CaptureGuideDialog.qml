import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: guide
    objectName: "capture-guide-dialog"
    parent: Overlay.overlay
    modal: true
    focus: true
    width: Math.min(760, Math.max(1, parent ? parent.width - 32 : 640))
    height: Math.min(680, Math.max(1, parent ? parent.height - 32 : 480))
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    padding: 18
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onOpened: {
        reader.contentY = 0
        reader.forceActiveFocus()
    }

    background: Rectangle {
        readonly property bool videoCover: guide.visible
        readonly property real coverRadius: 14
        color: Theme.bgOuter
        radius: coverRadius
        border.color: Theme.stroke
    }

    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("采集格式与补帧指南")
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsH2
                font.bold: true
                wrapMode: Text.Wrap
            }
            VButton {
                objectName: "capture-guide-close"
                text: qsTr("关闭")
                ghost: true
                onClicked: guide.close()
            }
        }

        Flickable {
            id: reader
            objectName: "capture-guide-scroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: article.height + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            ScrollBar.vertical: VScrollBar { wide: true }

            function scrollBy(delta) {
                contentY = Math.max(0, Math.min(contentHeight - height, contentY + delta))
            }
            Keys.onUpPressed: scrollBy(-38)
            Keys.onDownPressed: scrollBy(38)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
                    scrollBy((event.key === Qt.Key_PageUp ? -1 : 1) * height * 0.85)
                    event.accepted = true
                }
            }

            Text {
                id: article
                objectName: "capture-guide-article"
                width: Math.max(1, reader.width - 14)
                textFormat: Text.MarkdownText
                wrapMode: Text.Wrap
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: 14
                text: guide.visible ? [
                    "## " + qsTr("先选对采集格式"),
                    qsTr("SDR 游戏先试 **1440p60 · NV12 · SDR · 709**，1080p 屏先试 1080p60。基础画面稳定后，再开补帧和超分。"),
                    qsTr("**采集原生 HDR10 时，输入色彩选 HDR · PQ。** 主机开启 HDR，采集页「像素格式」选 **P010、Y210 或 P210**，「输入色彩（SDR / HDR）」选 **HDR · PQ**，然后重新连接。**NV12、YUY2 和 RGB 在这套指南里都用 SDR · 709。**"),
                    [
                        "- **NV12** · " + qsTr("8 位 4:2:0，最省带宽，适合高分辨率和高帧率。"),
                        "- **YUY2** · " + qsTr("8 位 4:2:2，保留更多纵向色彩细节。卡上没有合适的 NV12 档位，或细小彩色文字确实需要 4:2:2 时，可以试它。"),
                        "- **RGB** · " + qsTr("常见的是 RGB24，带宽更高。确实需要 RGB 或设备在该档只有 RGB 时再选。若自动去重一直报 60 帧，可以用 NV12 对照一下。"),
                        "- **P010** · " + qsTr("10 位 4:2:0。主机输出 HDR10 时配 **HDR · PQ**，输出 SDR 时仍按 SDR 读。4K60 HDR 带不动时先试 1440p60 HDR。")
                    ].join("\n"),
                    "## " + qsTr("30 帧游戏也采 60 帧"),
                    qsTr("为什么 30 帧游戏也采 60？60 帧采集约每 16.7 ms 取一次画面，30 帧约每 33.3 ms 取一次。新画面有机会更早被采到，实际延迟还看采集卡和驱动。"),
                    qsTr("举个例子。游戏原帧是 `ABCDEFG`，采到的可能是 `AABBCCDDEEFFGG`。相同的两张图之间补不出新的运动。在「补帧」里选 **60→30** 或 **自动去除**，让补帧从 `A→B→C` 这样的不同画面开始。锁 30 帧可先试 60→30，帧率经常变化就对照自动去除和实际内容帧率。"),
                    "## " + qsTr("补帧模型和档位怎么挑"),
                    qsTr("30 帧源先试 **VFG 中档 2X**，跑稳了再试高档。**RTX 40 系列直接用高档或低档**，避开中档的已知显存故障。没有 VFG 时，用其他可用后端的 2X。"),
                    qsTr("VFG 高档更流畅，但开销大得多。转几次镜头，看看耗时和帧节奏，再决定用哪一档。"),
                    "## " + qsTr("超分怎么选"),
                    qsTr("画面已经渲染好，DLSS SR 能发挥的空间有限。NVIDIA 显卡先试 **RTX 视频超分 · 标准 · 中**，开销不大。"),
                    "## " + qsTr("采集卡怎么挑"),
                    qsTr("同一张卡的 HDMI 直通规格和实际采集规格不同，购买前分开看。想要低延迟，选 **1440p60 NV12 再超分**。想要 HDR 观感，可在 SDR 采集后开 **RTX 视频 HDR**。"),
                    [
                        "- **5 Gbps USB** · " + "1440p60 SDR, 4K30 SDR. " + qsTr("例如") + " · MICHENSEN T800/T900, KUHAIMI 27P/26P, ACASIS 007 Pro/009 Pro, AVerMedia GC553 Pro/GC551G2, Elgato HD60 X.",
                        "- **10 Gbps USB** · " + "4K60 NV12, 1440p60 HDR, 4K30 HDR. " + qsTr("例如") + " · MICHENSEN T911, KUHAIMI G50, AVerMedia GC553G2, Elgato 4K X.",
                        "- **PCIe** · " + qsTr("想要 4K60 HDR，可以看这些卡") + " · AVerMedia GC573, Elgato 4K Pro."
                    ].join("\n")
                ].join("\n\n") : ""
            }
        }
    }
}
