import QtQuick

Item {
    id: baseItem
    property bool selected: false
    property bool showDivider: true
    property bool activeFocusOnPress: false
    property real __height: 44
    property var action: null

    signal clicked()
    signal triggered()

    width: parent ? parent.width : 240
    height: __height

    Rectangle {
        anchors.fill: parent
        color: baseItem.selected
            ? theme.palette.selected.background
            : (baseMa.containsMouse ? (theme.dark ? Qt.rgba(1, 1, 1, 0.06) : "#EBF4FC") : "transparent")
    }

    MouseArea {
        id: baseMa
        anchors.fill: parent
        hoverEnabled: true
        onClicked: {
            if (baseItem.action && typeof baseItem.action.trigger === "function") {
                baseItem.action.trigger(baseItem);
            }
            baseItem.triggered();
            baseItem.clicked();
        }
    }

    ThinDivider {
        visible: baseItem.showDivider
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
    }
}
