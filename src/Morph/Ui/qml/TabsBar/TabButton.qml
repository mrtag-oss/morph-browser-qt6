import QtQuick
import Morph.Ui 1.0

MouseArea {
    id: tabButton

    property alias iconName: icon.name
    property alias iconSource: icon.source
    property alias iconColor: icon.color
    property real iconSize: 15
    property real leftMargin: 0
    property real rightMargin: 0

    hoverEnabled: true
    anchors {
        top: parent.top
        bottom: parent.bottom
    }
    width: 28 + leftMargin + rightMargin

    Rectangle {
        anchors.centerIn: icon
        width: 24
        height: 24
        radius: 3
        color: tabButton.pressed
            ? theme.palette.selected.background
            : (tabButton.containsMouse ? (theme.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.08)) : "transparent")
    }

    Icon {
        id: icon
        width: tabButton.iconSize
        height: tabButton.iconSize
        anchors {
            centerIn: parent
            horizontalCenterOffset: (leftMargin - rightMargin) / 2.0
        }
        asynchronous: true
    }
}
