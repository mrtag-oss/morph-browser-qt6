import QtQuick

Base {
    id: subItem
    property string text: ""
    property string subText: ""
    property bool progression: false
    property string iconName: ""
    property url iconSource: ""

    height: subText.length > 0 ? 52 : 40

    Column {
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Label {
            width: parent.width
            text: subItem.text
            textSize: Label.Medium
            elide: Text.ElideRight
            color: theme.palette.normal.backgroundText
        }

        Label {
            visible: subItem.subText.length > 0
            width: parent.width
            text: subItem.subText
            textSize: Label.XSmall
            elide: Text.ElideRight
            color: theme.palette.normal.backgroundSecondaryText
        }
    }
}
