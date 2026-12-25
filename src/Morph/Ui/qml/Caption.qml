import QtQuick

Item {
    id: capItem
    property string text: ""
    width: parent ? parent.width : 240
    height: capLabel.implicitHeight + 12

    Label {
        id: capLabel
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: capItem.text
        textSize: Label.Small
        wrapMode: Text.WordWrap
        color: theme.palette.normal.backgroundSecondaryText
    }
}
