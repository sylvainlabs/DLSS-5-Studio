// The design's [data-in] entrance (app.css .page.enter [data-in]):
//   animation: rise .6s var(--spring-soft) both; animation-delay: calc(var(--d) * 45ms)
//   @keyframes rise { from { opacity: 0; transform: translateY(16px) scale(.98) } }
// Declared in a VPage: `VRise { target: head; d: 1 }`, or inside a delegate with
// `page:` set. It plays on the page's enter(), which only an animated switch emits
// (core.js app.go(id, instant): not on the first show).
// "both": the item holds the from-state through its delay. The transforms are the
// VRise's own, so the item's own y, scale and hover motion are left alone.
import QtQuick

Item {
    id: rise
    // M31 / M32: a tab or a settings section redraws its cards one after
    // another - opacity 0 -> 1 and y +dy -> 0, each `delay` later than the last
    // (pages-pro.js 460 ms / i*30 / y10; pages-b.js 480 ms / i*40 / y12). Items
    // opt in with a `motionDy` property (VAccordion, VGroup). Created per item
    // by the page (Component { VRise.Stagger {} }) and destroyed when done.
    component Stagger: SequentialAnimation {
        id: st
        property Item target
        property int delay: 0
        property int span: 460
        property real dy: 10
        ScriptAction { script: { st.target.opacity = 0; st.target.motionDy = st.dy } }
        PauseAnimation { duration: st.delay }
        ParallelAnimation {
            NumberAnimation { target: st.target; property: "opacity"; to: 1; duration: st.span; easing.bezierCurve: Theme.springSoft }
            NumberAnimation { target: st.target; property: "motionDy"; to: 0; duration: st.span; easing.bezierCurve: Theme.spring }
        }
        onFinished: destroy()
    }
    required property Item target
    property int d: 0
    property Item page: parent
    // The travel, the starting size, and the time between two neighbours. `order`, a
    // function, replaces `d` where the place on the page decides (ConsoleHome).
    property real from: 16
    property real small: 0.98
    property int step: 45
    property real pace: 1 // 3: three times slower, read when it plays
    property int span: 600
    property var order: null
    // Keep the from-state until play(): the home page before the window is on screen.
    property bool hold: false
    onHoldChanged: if (ready) hold ? pose() : settle()
    property bool ready: false
    visible: false
    Connections { target: rise.page; function onEnter() { rise.play() } }

    // The item's resting opacity, captured once: some items rest below 1.
    property real rest: 1
    Component.onCompleted: {
        rest = target.opacity
        target.transform = [sc, tr]
        ready = true
        if (hold) pose()
    }

    Scale {
        id: sc
        origin.x: rise.target.width / 2
        origin.y: rise.target.height / 2
        xScale: 1
        yScale: 1
    }
    Translate { id: tr }

    // For the motion probe.
    readonly property real ty: tr.y

    function pose() { anim.stop(); target.opacity = 0; tr.y = from; sc.xScale = sc.yScale = small }
    function settle() { anim.stop(); target.opacity = rest; tr.y = 0; sc.xScale = sc.yScale = 1 }
    function play() {
        if (Theme.reduced) { settle(); return }
        pose()
        wait.duration = (order ? order() : d) * step * pace
        span = 600 * pace
        anim.start()
    }
    SequentialAnimation {
        id: anim
        PauseAnimation { id: wait }
        ParallelAnimation {
            NumberAnimation { target: rise.target; property: "opacity"; to: rise.rest; duration: rise.span; easing.bezierCurve: Theme.springSoft }
            NumberAnimation { target: tr; property: "y"; to: 0; duration: rise.span; easing.bezierCurve: Theme.springSoft }
            NumberAnimation { target: sc; properties: "xScale,yScale"; to: 1; duration: rise.span; easing.bezierCurve: Theme.springSoft }
        }
    }
}
