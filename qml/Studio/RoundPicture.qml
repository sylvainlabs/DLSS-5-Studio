// A picture cropped to fill, with round corners, made by RoundPictureProvider.h at the size shown.
import QtQuick
import QtQuick.Window

Image {
    id: root
    property string picture: ""
    property real corner: 0
    property bool shade: false
    property string form: ""
    function shape() {
        const k = Screen.devicePixelRatio || 1
        return width > 0 && height > 0 ? Math.round(width * k) + "x" + Math.round(height * k) + "x" + Math.round(corner * k) + "x" + (shade ? 1 : 0) : ""
    }
    // A size that is still moving stretches the picture, and is asked for once it rests.
    readonly property string wanted: shape()
    onWantedChanged: if (form === "") form = wanted; else rest.restart()
    Component.onCompleted: form = wanted
    Timer { id: rest; interval: 120; onTriggered: root.form = root.wanted }
    source: picture !== "" && form !== ""
            ? "image://studio-round/" + form + "/" + Qt.btoa(encodeURIComponent(picture)).replace(/\+/g, "-").replace(/\//g, "_").replace(/=/g, "") : ""
    fillMode: Image.Stretch
    asynchronous: true
    retainWhileLoading: true
}
