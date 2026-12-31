import QtQuick

// The filled part of a track. span / spanX / farEnd: kept for its callers.
Rectangle {
    property bool farEnd: false
    property real span: width
    property real spanX: 0
    color: Theme.accent
}
