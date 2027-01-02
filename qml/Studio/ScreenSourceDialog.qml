// screen dialog: source/settings logic is owned by this component.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DialogLayer {
    id: screenDialog
    objectName: "screen-dialog"
    key: "screen"
    glyph: "monitor"
    title: qsTr("屏幕捕获")
    sub: qsTr("把一个窗口或整块显示器作为片源")
    dialogWidth: 700
    actions: [
        { label: qsTr("取消") },
        { label: qsTr("开始捕获"), primary: true }
    ]
    onActionTriggered: label => {
        if (label !== qsTr("开始捕获")) { dialogHost.close(); return }
        if (studio.startScreenCapture()) { dialogHost.close(); dialogHost.startScreen() }
    }
    onOpened: { studio.refreshCaptureTargets(); if (shown) studio.setScreenPreview(true) }
    onShownChanged: if (!shown) studio.setScreenPreview(false)
    Component.onDestruction: if (shown) studio.setScreenPreview(false)
    readonly property var o: studio.screenOptions
    // The chosen window is on another Windows virtual desktop (Win+Ctrl+D).
    readonly property bool otherDesktopTarget: {
        const targets = studio.screenTargets, id = studio.screenTargetId
        for (let i = 0; i < targets.length; ++i)
            if (targets[i].id === id) return targets[i].otherDesktop === true
        return false
    }
    // The chosen target's display is connected to another GPU than the one DLSS 5 Studio
    // processes on, so Windows copies every frame between the two (issue #107).
    readonly property var otherGpuTarget: {
        const targets = studio.screenTargets, id = studio.screenTargetId
        for (let i = 0; i < targets.length; ++i)
            if (targets[i].id === id) return targets[i].otherGpu === true ? targets[i] : null
        return null
    }

    DialogSection { text: qsTr("目标") }
    DialogGroup {
        VRow {
            label: qsTr("类型")
            VSeg {
                objectName: "screen-kind"
                options: [{ id: "0", label: qsTr("窗口") }, { id: "1", label: qsTr("显示器") }]
                current: String(screenDialog.o.kind)
                onPicked: id => studio.setScreenOption("kind", Number(id))
            }
        }
        VRow {
            label: qsTr("捕获目标")
            hint: {
                if (studio.screenTargets.length === 0) return qsTr("未找到可捕获的窗口或显示器")
                const lines = []
                if (screenDialog.otherDesktopTarget) lines.push(qsTr("这个窗口在其他虚拟桌面上，不用切换桌面即可捕获；部分程序在所在桌面不显示时会暂停绘制"))
                const gpu = screenDialog.otherGpuTarget
                if (gpu) lines.push(qsTr("这个目标所在的显示器接在 %1 上，DLSS 5 Studio 在 %2 上处理：每帧画面都要由 Windows 在两块显卡之间复制，延迟更高。双显卡分工时，建议把显示器接到处理用的显卡上（笔记本可开独显直连）").arg(gpu.displayGpu).arg(gpu.processingGpu))
                return lines.join("\n")
            }
            RowLayout {
                spacing: 6
                VSelect {
                    objectName: "screen-target"
                    implicitWidth: 300
                    value: studio.screenTargetLabel
                    options: studio.screenTargets
                    onPicked: id => studio.screenTargetId = id
                }
                VButton { text: qsTr("刷新"); ghost: true; onClicked: studio.refreshCaptureTargets() }
            }
        }
    }
    // The chosen target as it would be captured: crop, window content and HDR choice applied.
    Rectangle {
        id: preview
        objectName: "screen-preview"
            Layout.topMargin: 10
        readonly property var now: studio.screenPreview || ({})
        readonly property bool live: now.state === "picture"
        visible: studio.screenTargets.length > 0
        Layout.fillWidth: true
        implicitWidth: 300
        implicitHeight: 250
        radius: Theme.rCard
        color: "#0C0D0F"
        Image {
            objectName: "screen-preview-image"
            anchors.fill: parent
            anchors.margins: 8
            anchors.bottomMargin: 30
            visible: preview.live
            source: preview.now.url || ""
            fillMode: Image.PreserveAspectFit
            retainWhileLoading: true
            cache: false
            mipmap: true
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 40
            visible: !preview.live
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: preview.now.state === "minimized" ? qsTr("窗口已最小化，还原后才能预览") : preview.now.state === "unavailable" ? qsTr("无法预览此目标") : qsTr("正在准备预览…")
            color: "#C8CCD2"; font.family: Theme.fontUi; font.pixelSize: 13
        }
        Text {
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.margins: 8
            visible: preview.live
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: qsTr("预览（未增强）") + " · " + (preview.now.width || 0) + " × " + (preview.now.height || 0)
            color: "#A8ADB5"; font.family: Theme.fontUi; font.pixelSize: 12
        }
    }
    DialogSection { text: qsTr("游戏") }
    DialogGroup {
        VRow {
            label: qsTr("游戏模式")
            hint: screenDialog.o.kind === 0 && screenDialog.otherDesktopTarget && screenDialog.o.passthrough === true
                  ? qsTr("游戏模式需要窗口和 DLSS 5 Studio 在同一个虚拟桌面：请把窗口移到当前桌面，或关闭游戏模式后直接捕获")
                  : screenDialog.o.kind === 1
                  ? qsTr("开始后 DLSS 5 Studio 在这块屏幕上全屏，键鼠和手柄直接操作屏幕上的程序；%1 调整画面，%2 退出").arg(studio.shortcuts.gamePanel).arg(studio.shortcuts.gameExit)
                  : qsTr("默认放大到屏幕并居中：键盘和手柄照常使用，指针可见时鼠标点击会被拦截以免错位。需要用鼠标点击时选择「贴合原窗口」。%1 调整画面，%2 退出；独占全屏请改为无边框窗口").arg(studio.shortcuts.gamePanel).arg(studio.shortcuts.gameExit)
            VSwitch {
                objectName: "screen-game-mode"
                checked: screenDialog.o.passthrough === true
                onToggled: checked => studio.setScreenOption("passthrough", checked)
            }
        }
    }
    // While a game is being captured the limit is that game's; the rows name it.
    DialogSection { visible: limitGroup.visible; text: qsTr("限制游戏帧率") }
    DialogGroup {
        id: limitGroup
        visible: screenDialog.o.kind === 0 && studio.screenTargetId.length > 0
        GameLimitRows { Layout.fillWidth: true }
    }
    DialogSection { text: qsTr("采集") }
    DialogGroup {
        VRow {
            label: qsTr("采集方式")
            hint: screenDialog.o.kind === 1 ? qsTr("DXGI 为显示器兼容方式，无鼠标指针；捕获显示器时不显示黄色边框，DLSS 5 Studio 自己也不会出现在截图和录屏里") : qsTr("窗口只能用 Windows Graphics Capture")
            VSeg {
                enabled: screenDialog.o.kind === 1
                opacity: enabled ? 1 : 0.5
                options: [{ id: "0", label: "WGC" }, { id: "1", label: "DXGI" }]
                current: String(screenDialog.o.method)
                onPicked: id => studio.setScreenOption("method", Number(id))
            }
        }
        VRow {
            label: qsTr("帧率上限")
            hint: qsTr("建议保持「跟随」，改用上方的「限制游戏帧率」（RivaTuner 或内置）：每一帧都会用上，画面更流畅。这里的上限会丢弃画面，只适合无法限制的游戏。")
            VSeg {
                options: [{ id: "0", label: qsTr("跟随") }, { id: "1", label: "30" }, { id: "2", label: "60" }, { id: "3", label: "120" }, { id: "4", label: "144" }, { id: "5", label: "240" }]
                current: String(screenDialog.o.fps)
                onPicked: id => studio.setScreenOption("fps", Number(id))
            }
        }
        // With a game window selected, the rows above already show it.
        Loader {
            active: !limitGroup.visible && (studio.gameLimit || {}).rivaInstalled === false
            visible: active
            Layout.fillWidth: true
            sourceComponent: AfterburnerNotice {}
        }
        VRow {
            label: qsTr("显示鼠标指针")
            hint: screenDialog.o.passthrough === true ? qsTr("游戏模式用真实指针，画面里不再画一个") : ""
            VSwitch {
                enabled: screenDialog.o.method === 0 && screenDialog.o.passthrough !== true
                opacity: enabled ? 1 : 0.5
                checked: screenDialog.o.cursor === true && screenDialog.o.passthrough !== true
                onToggled: checked => studio.setScreenOption("cursor", checked)
            }
        }
        VRow {
            visible: screenDialog.o.kind === 0
            label: qsTr("只采集窗口内容")
            hint: qsTr("去掉标题栏、边框和圆角，画面与游戏像素一一对应")
            VSwitch {
                objectName: "screen-client-area"
                checked: screenDialog.o.client === true
                onToggled: checked => studio.setScreenOption("client", checked)
            }
        }
        VRow {
            visible: screenDialog.o.kind === 0
            label: qsTr("无边框窗口")
            hint: qsTr("采集期间自动去掉目标窗口的标题栏和边框，停止采集后恢复；拒绝更改的程序仍按窗口内容裁剪")
            VSwitch {
                objectName: "screen-no-frame"
                checked: screenDialog.o.noframe === true
                onToggled: checked => studio.setScreenOption("noframe", checked)
            }
        }
        VRow {
            visible: screenDialog.o.kind === 0
            label: qsTr("游戏输出 HDR")
            hint: screenDialog.o.range === "sdr" ? qsTr("这个窗口所在的显示器没有开启 HDR，无需打开")
                : screenDialog.o.range === "hdr" ? qsTr("已检测到这个窗口输出 HDR")
                : qsTr("检测到窗口输出 HDR 时自动打开；很暗的画面可能检测不到。你的手动选择会按程序记住，误开会让画面发白")
            hintColor: screenDialog.o.hdrwin === true && screenDialog.o.range !== "hdr" ? Theme.warn : Theme.t3
            VSwitch {
                objectName: "screen-hdr-window"
                checked: screenDialog.o.hdrwin === true
                onToggled: checked => studio.setScreenOption("hdrwin", checked)
            }
        }
        VRow {
            visible: screenDialog.o.kind === 1 && (screenDialog.o.range === "hdr" || screenDialog.o.range === "sdr")
            label: "HDR"
            hint: qsTr("根据所选显示器自动设置")
            Text {
                objectName: "screen-hdr-monitor"
                text: screenDialog.o.range === "hdr" ? qsTr("已开启") : qsTr("已关闭")
                color: Theme.t2; font.family: Theme.fontUi; font.pixelSize: 13
            }
        }
        VRow {
            label: qsTr("裁剪（像素）")
            hint: screenDialog.o.passthrough === true ? qsTr("游戏模式不裁剪；贴合原窗口时画面与鼠标位置一一对应") : qsTr("左 / 上 / 右 / 下，按源像素")
            RowLayout {
                spacing: 4
                enabled: screenDialog.o.passthrough !== true
                opacity: enabled ? 1 : 0.5
                Repeater {
                    model: ["left", "top", "right", "bottom"]
                    delegate: DialogTextField {
                        required property string modelData
                        implicitWidth: 58
                        text: String(screenDialog.o[modelData])
                        onEdited: text => studio.setScreenOption(modelData, Number(text))
                    }
                }
            }
        }
        VRow {
            label: qsTr("可视化裁剪")
            VButton {
                objectName: "screen-crop-preview"
                text: qsTr("预览并拖拽")
                enabled: screenDialog.o.passthrough !== true && studio.screenTargetId.length > 0
                onClicked: {
                    if (!studio.startScreenCapture(true)) return
                    dialogHost.close()
                    dialogHost.startScreenCrop()
                }
            }
        }
        VRow {
            label: qsTr("画面")
            hint: screenDialog.o.passthrough === true ? qsTr("适应屏幕：尽可能放大并居中，不变形。贴合原窗口：保持游戏大小，鼠标点击准确。填满屏幕：裁掉超出部分") : ""
            VSeg {
                objectName: "screen-picture-fit"
                readonly property bool game: screenDialog.o.passthrough === true
                // Aligning only means something over a window, in game mode.
                options: game && screenDialog.o.kind === 0
                         ? [{ id: "fit", label: qsTr("适应屏幕") }, { id: "align", label: qsTr("贴合原窗口") }, { id: "fill", label: qsTr("填满屏幕") }]
                         : [{ id: "fit", label: game ? qsTr("适应屏幕") : qsTr("适应窗口") }, { id: "fill", label: game ? qsTr("填满屏幕") : qsTr("填满窗口") }]
                current: screenDialog.o.fill ? "fill" : screenDialog.o.align && options.length === 3 ? "align" : "fit"
                onPicked: id => { studio.setScreenOption("fill", id === "fill"); studio.setScreenOption("align", id === "align") }
            }
        }
    }
}
