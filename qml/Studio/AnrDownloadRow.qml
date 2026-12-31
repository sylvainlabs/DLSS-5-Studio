import QtQuick
import QtQuick.Layouts

ColumnLayout {
    Layout.fillWidth: true
    spacing: 4
    readonly property var anr: studio.anrDownload || ({})
    readonly property var rife: studio.rifeDownload || ({})
    visible: !!anr.active || !!rife.active

    VRow {
        visible: !!parent.anr.active
        label: "ANR FG"
        hintInline: true
        hint: parent.anr.status || ""
        value: visible ? parent.anr.percent + "%" : ""
        VButton {
            text: qsTr("取消")
            onClicked: studio.cancelAnrDownload()
        }
    }
    VRow {
        visible: !!parent.rife.active
        label: "RIFE"
        hintInline: true
        hint: parent.rife.status || ""
        value: visible ? parent.rife.percent + "%" : ""
        VButton {
            text: qsTr("取消")
            onClicked: studio.cancelRifeDownload()
        }
    }
}
