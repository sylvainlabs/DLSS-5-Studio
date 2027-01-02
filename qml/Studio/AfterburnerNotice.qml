// Shown wherever a frame rate is limited while RivaTuner is missing. MSI Afterburner's
// installer includes it; gone by itself once it is installed.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: notice
    objectName: "afterburner-notice"
    property var backend: studio
    visible: (backend.gameLimit || {}).rivaInstalled === false
    Layout.fillWidth: true
    Layout.topMargin: 4
    Layout.bottomMargin: 6
    implicitHeight: content.implicitHeight + 20
    radius: 8
    color: Qt.alpha(Theme.warn, 0.10)
    border.color: Qt.alpha(Theme.warn, 0.45)
    ColumnLayout {
        id: content
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
        spacing: 8
        Text {
            Layout.fillWidth: true
            text: qsTr("未安装 RivaTuner。要获得最流畅、最稳定的画面，它必不可少。它是免费的，包含在 MSI Afterburner 的安装程序中：安装时请保持勾选。")
            color: Theme.t1
            font.family: Theme.fontUi; font.pixelSize: Theme.fsSmall
            wrapMode: Text.WordWrap
        }
        VButton {
            objectName: "afterburner-get"
            primary: true
            text: qsTr("获取 MSI Afterburner")
            tip: "msi.com"
            onClicked: notice.backend.openRivaTuner()
        }
    }
}
