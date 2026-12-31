// 流畅度 in words: how even the motion is, whose doing it is and what helps.
import QtQuick

QtObject {
    readonly property var causes: ({
        gameRate: qsTr("游戏帧率下降"), gameHitch: qsTr("游戏自身卡顿"), gpuShared: qsTr("显卡被游戏和增强共同占满"),
        gpuOurs: qsTr("增强处理太重"), rebuild: qsTr("刚更改了设置"), engine: qsTr("处理过程中断"), display: qsTr("屏幕显示节奏")
    })
    readonly property var steps: ({
        priority: qsTr("让游戏优先使用显卡"), equal: qsTr("让游戏和增强平分显卡"),
        faster: qsTr("更快的补帧"), fewer: qsTr("降低补帧倍率")
    })
    function line(s) {
        return s.phase === "measuring" ? qsTr("正在测量") : s.phase === "smooth" ? qsTr("画面流畅")
             : s.phase === "off" || !s.phase ? qsTr("等待画面") : qsTr("每分钟 %1 次卡顿").arg(Math.round(s.perMinute))
    }
    function why(s) { return s.phase === "rough" || s.phase === "some" ? causes[s.cause] || "" : "" }
    // The rate a game that wavers can hold: the next usual one below its own.
    function steadyRate(s) {
        const list = [120, 90, 60, 48, 40, 30]
        const fps = Number(s.gameFps) || 0
        for (const v of list) if (v <= fps * 0.97) return v
        return 0
    }
    function advice(s, limited) {
        const out = []
        if (s.phase !== "rough" && s.phase !== "some") return out
        const c = s.cause, uneven = Number(s.uneven) > 8
        if (s.samePc && !limited && steadyRate(s) > 0 && ["gameRate", "gameHitch", "gpuShared"].indexOf(c) >= 0)
            out.push({ id: "limit", text: qsTr("把游戏限制在 %1 FPS：稳定的帧率比忽高忽低更流畅。").arg(steadyRate(s)), fps: steadyRate(s) })
        if (c === "gpuShared") out.push({ id: "game", text: qsTr("降低游戏的分辨率或阴影质量，给增强处理留出余量。") })
        if (c === "gpuShared" || c === "gpuOurs") out.push({ id: "quality", text: qsTr("选择更轻的预设，或减小 NR 尺寸。") })
        if (c === "gameRate" || c === "gameHitch") out.push({ id: "vsync", text: qsTr("在游戏里关闭垂直同步：它的窗口被遮住时，垂直同步会打乱节奏。") })
        if (c === "gameHitch" && !uneven) out.push({ id: "loading", text: qsTr("个别卡顿通常来自游戏加载，任何设置都无法完全消除。") })
        if (c === "display" && !s.vrr) out.push({ id: "vrr", text: qsTr("在 Windows 和显示器中开启 G-SYNC 或 FreeSync，或选择屏幕刷新率能整除的输出帧率。") })
        if (c === "engine" || Number(s.cpu) > 90) out.push({ id: "cpu", text: qsTr("关闭占用处理器的其他程序。") })
        if (Number(s.gpuOther) >= 15 && s.otherName) out.push({ id: "other", text: qsTr("%1 占用了 %2% 的显卡，请关闭它。").arg(s.otherName).arg(Math.round(s.gpuOther)) })
        if (s.thermalLimited) out.push({ id: "heat", text: qsTr("显卡因过热而降速，请检查散热。") })
        return out
    }
}
