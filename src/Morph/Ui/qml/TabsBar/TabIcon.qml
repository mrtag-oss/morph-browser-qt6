import QtQuick
import Morph.Ui 1.0

Item {
    id: tabIcon

    property string iconName: ""
    property alias iconSource: image.source
    property alias fallbackIcon: fallbackIcon.name

    implicitHeight: 16
    implicitWidth: 16

    Component.onCompleted: image.completed = true

    Image {
        id: image
        anchors.fill: parent
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        source: completed && tabIcon.iconName ? ("image://morph-icon/" + tabIcon.iconName) : ""
        sourceSize.height: Math.max(16, Math.round(tabIcon.height))
        sourceSize.width: Math.max(16, Math.round(tabIcon.width))
        property bool completed: false
    }

    Icon {
        id: fallbackIcon
        anchors.fill: parent
        asynchronous: true
        visible: (image.status !== Image.Ready) || !image.source.toString()
        color: theme.palette.normal.backgroundSecondaryText
    }
}
