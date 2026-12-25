import QtQuick

Item {
    id: optDel
    property string text: ""
    property string subText: ""
    property string iconName: ""
    property url iconSource: ""
    property bool selected: false
    property bool showSelectedTick: false

    Icon {
        id: optIcon
        visible: optDel.iconName.length > 0 || optDel.iconSource.toString().length > 0
        anchors.left: parent.left
        anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? 16 : 0
        height: 16
        name: optDel.iconName
        source: optDel.iconSource
        color: theme.palette.normal.fieldText
    }

    Column {
        anchors.left: optIcon.visible ? optIcon.right : parent.left
        anchors.leftMargin: optIcon.visible ? 8 : 10
        anchors.right: tickIcon.visible ? tickIcon.left : parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1

        Label {
            width: parent.width
            text: optDel.text
            textSize: Label.Small
            font.weight: optDel.selected ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            color: theme.palette.normal.fieldText
        }

        Label {
            visible: optDel.subText.length > 0
            width: parent.width
            text: optDel.subText
            textSize: Label.XSmall
            elide: Text.ElideRight
            color: theme.palette.normal.backgroundSecondaryText
        }
    }

    Icon {
        id: tickIcon
        visible: optDel.showSelectedTick && optDel.selected
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? 14 : 0
        height: 14
        name: "tick"
        color: theme.palette.normal.focus
    }
}
