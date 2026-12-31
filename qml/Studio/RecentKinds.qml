// What a recent source was, in one short word.
import QtQuick

QtObject {
    function of(entry) {
        switch (entry.kind || "") {
        case "screen": return entry.screenKind > 0 ? qsTr("屏幕") : qsTr("游戏")
        case "capture": return qsTr("采集卡")
        case "ps5": return "PS5"
        case "xbox": return "Xbox"
        case "moonlight": return "PC"
        case "network": return "Web"
        }
        if (entry.network === true) return "Web"
        return /\.(png|jpe?g|bmp|webp|tiff?)$/i.test(entry.path || entry.label || "") ? qsTr("图片") : qsTr("视频")
    }
}
