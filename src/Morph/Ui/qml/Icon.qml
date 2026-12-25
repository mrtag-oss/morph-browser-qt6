import QtQuick

Item {
    id: iconRoot

    property string name: ""
    property url source: ""
    property color color: theme.palette.normal.backgroundText
    property bool keyColor: false
    property alias asynchronous: img.asynchronous
    property alias fillMode: img.fillMode
    property alias status: img.status

    readonly property string _tintHex: {
        var r = Math.round(color.r * 255).toString(16).padStart(2, "0");
        var g = Math.round(color.g * 255).toString(16).padStart(2, "0");
        var b = Math.round(color.b * 255).toString(16).padStart(2, "0");
        return "#" + r + g + b;
    }

    implicitWidth: units.gu(2.5)
    implicitHeight: units.gu(2.5)

    Image {
        id: img
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        sourceSize: Qt.size(64, 64)
        source: {
            if (iconRoot.name.length > 0) {
                return "image://morph-icon/" + encodeURIComponent(iconRoot.name) + "?color=" + encodeURIComponent(iconRoot._tintHex);
            }
            var s = iconRoot.source ? iconRoot.source.toString() : "";
            if ((s.indexOf("image://morph-icon/") === 0 || s.indexOf("image://theme/") === 0) && s.indexOf("color=") === -1) {
                return s + (s.indexOf("?") === -1 ? "?" : "&") + "color=" + encodeURIComponent(iconRoot._tintHex);
            }
            return iconRoot.source;
        }
    }
}
