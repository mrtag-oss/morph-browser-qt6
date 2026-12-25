import QtQuick

Base {
    id: stdItem
    property string text: ""
    property bool progression: false
    property Item control: null
    property string iconName: ""
    property url iconSource: ""

    height: 40

    onControlChanged: {
        if (control) {
            control.parent = ctrlHost;
            control.anchors.verticalCenter = ctrlHost.verticalCenter;
        }
    }

    Row {
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.right: ctrlHost.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Icon {
            visible: stdItem.iconName.length > 0 || stdItem.iconSource.toString().length > 0
            name: stdItem.iconName
            source: stdItem.iconName.length > 0 ? source : stdItem.iconSource
            width: 16
            height: 16
            anchors.verticalCenter: parent.verticalCenter
        }

        Label {
            text: stdItem.text
            textSize: Label.Small
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
            color: theme.palette.normal.backgroundText
        }
    }

    Item {
        id: ctrlHost
        anchors.right: progIcon.visible ? progIcon.left : parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: stdItem.control ? stdItem.control.width : 0
        height: parent.height
    }

    Icon {
        id: progIcon
        visible: stdItem.progression
        name: "next"
        width: 14
        height: 14
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        color: theme.palette.normal.backgroundSecondaryText
    }
}
