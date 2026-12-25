import QtQuick

Popover {
    id: asp

    property var actions: null
    property Component delegate: null

    readonly property var _actionArray: {
        var src = null;
        if (!actions) return [];
        if (actions.children !== undefined) src = actions.children;
        else if (actions.actions !== undefined) src = actions.actions;
        else if (actions.length !== undefined) src = actions;
        if (!src) return [];
        var out = [];
        for (var i = 0; i < src.length; ++i) {
            out.push(src[i]);
        }
        return out;
    }

    contentWidth: 220
    contentHeight: menuCol.implicitHeight + 8

    Column {
        id: menuCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 4

        Repeater {
            model: asp._actionArray
            Item {
                id: menuRow
                objectName: (modelData && modelData.objectName) ? (modelData.objectName + "_button") : ""
                width: menuCol.width
                height: (modelData && modelData.visible) ? 34 : 0
                visible: !modelData || modelData.visible
                enabled: !modelData || modelData.enabled

                Accessible.role: Accessible.MenuItem
                Accessible.name: (modelData && modelData.text) ? modelData.text : ""
                Accessible.onPressAction: {
                    if (modelData && modelData.enabled) {
                        PopupUtils.close(asp);
                        modelData.trigger(menuRow);
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: 4
                    anchors.rightMargin: 4
                    radius: 3
                    color: (rowMa.containsMouse && menuRow.enabled) ? theme.palette.selected.background : "transparent"
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 12
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Icon {
                        visible: modelData && modelData.iconName && modelData.iconName.length > 0
                        name: (modelData && modelData.iconName) ? modelData.iconName : ""
                        width: 15
                        height: 15
                        anchors.verticalCenter: parent.verticalCenter
                        color: menuRow.enabled ? theme.palette.normal.overlayText : theme.palette.disabled.backgroundText
                    }

                    Label {
                        text: (modelData && modelData.text) ? modelData.text : ""
                        textSize: Label.Small
                        elide: Text.ElideRight
                        anchors.verticalCenter: parent.verticalCenter
                        color: menuRow.enabled ? theme.palette.normal.overlayText : theme.palette.disabled.backgroundText
                    }
                }

                MouseArea {
                    id: rowMa
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (modelData && modelData.enabled) {
                            PopupUtils.close(asp);
                            modelData.trigger(menuRow);
                        }
                    }
                }
            }
        }
    }
}
