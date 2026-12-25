import QtQuick
import QtQuick.Controls as QQC2

Item {
    id: listItem

    default property alias _contentChildren: contentItemHost.data
    readonly property alias contentItem: contentItemHost

    property color color: "transparent"
    property color highlightColor: theme.palette.selected.background
    property var leadingActions: null
    property var trailingActions: null
    readonly property var _viewItems: _ownerView ? QuickUtils.viewItems(_ownerView) : null
    property bool selectMode: _viewItems ? _viewItems.selectMode : false
    property bool _localSelected: false
    property bool selected: (_viewItems && _itemIndex >= 0 && selectMode)
        ? (_viewItems.selectedIndices.indexOf(_itemIndex) !== -1)
        : _localSelected
    property bool highlighted: false
    property bool expansion: false
    property bool swipeEnabled: true

    readonly property alias divider: dividerRect

    readonly property var _ownerView: {
        var p = listItem.parent;
        while (p) {
            if (p.hasOwnProperty("count") && p.hasOwnProperty("currentIndex")) {
                return p;
            }
            p = p.parent;
        }
        return null;
    }

    readonly property int _itemIndex: (typeof index === "number") ? index : -1

    onSelectedChanged: {
        if (_viewItems && _itemIndex >= 0 && selectMode) {
            _viewItems.setSelected(_itemIndex, selected);
        }
    }

    signal clicked()
    signal pressAndHold()

    implicitWidth: parent ? parent.width : 300
    width: parent ? parent.width : implicitWidth
    implicitHeight: Math.max(44, contentItemHost.childrenRect.height)
    height: implicitHeight

    Rectangle {
        id: bgRect
        anchors.fill: parent
        color: {
            if (listItem.selected || listItem.highlighted) {
                return listItem.highlightColor;
            }
            if (rowMouse.pressed) {
                return theme.palette.selected.background;
            }
            if (rowHover.hovered) {
                return theme.dark ? Qt.rgba(1, 1, 1, 0.05) : "#EBF4FC";
            }
            return listItem.color;
        }
    }

    // HoverHandler tracks pointer presence over the entire row without losing hover
    // when the pointer moves onto child buttons/ToolButtons (eliminating 60fps
    // hover show/hide oscillation loops).
    HoverHandler {
        id: rowHover
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: function(mouse) {
            if (mouse.button === Qt.RightButton) {
                if (listItem._allInlineActions().length > 0) {
                    inlineMenuLoader.active = true;
                    if (inlineMenuLoader.item) {
                        inlineMenuLoader.item.open();
                    }
                }
                return;
            }
            if (listItem.selectMode && listItem._viewItems && listItem._itemIndex >= 0) {
                listItem._viewItems.toggleSelected(listItem._itemIndex);
            }
            listItem.clicked();
        }
        onPressAndHold: listItem.pressAndHold()
    }

    Loader {
        id: selectCheckLoader
        active: listItem.selectMode
        visible: active
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        z: 3
        sourceComponent: QQC2.CheckBox {
            checked: listItem.selected
            onToggled: {
                if (listItem._viewItems && listItem._itemIndex >= 0) {
                    listItem._viewItems.setSelected(listItem._itemIndex, checked);
                } else {
                    listItem._localSelected = checked;
                }
            }
        }
    }

    Item {
        id: contentItemHost
        anchors.left: selectCheckLoader.visible ? selectCheckLoader.right : parent.left
        anchors.leftMargin: selectCheckLoader.visible ? 4 : 0
        anchors.right: inlineActionLoader.visible ? inlineActionLoader.left : parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        z: 1
    }

    function _collectVisibleActions(group) {
        var arr = [];
        if (group && group.actions) {
            for (var i = 0; i < group.actions.length; ++i) {
                var a = group.actions[i];
                if (a && a.visible && a.enabled) arr.push(a);
            }
        }
        return arr;
    }

    function _allInlineActions() {
        return _collectVisibleActions(leadingActions).concat(_collectVisibleActions(trailingActions));
    }

    readonly property var _visibleTrailingActions: _collectVisibleActions(trailingActions)
    readonly property var _visibleLeadingActions: _collectVisibleActions(leadingActions)
    readonly property bool _hasInlineActions:
        (_visibleLeadingActions.length > 0 || _visibleTrailingActions.length > 0)

    Loader {
        id: inlineActionLoader
        active: !listItem.selectMode && listItem.swipeEnabled && listItem._hasInlineActions && rowHover.hovered
        visible: active
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        z: 4

        sourceComponent: Item {
            id: inlineActionBox
            width: inlineActionRow.implicitWidth
            height: inlineActionRow.implicitHeight

            Row {
                id: inlineActionRow
                spacing: 2

                Repeater {
                    model: listItem._visibleTrailingActions
                    QQC2.ToolButton {
                        objectName: modelData && modelData.objectName ? modelData.objectName : ""
                        visible: modelData && modelData.visible && modelData.enabled
                        Accessible.ignored: !visible
                        implicitWidth: 28
                        implicitHeight: 28
                        QQC2.ToolTip.visible: hovered && modelData && modelData.text.length > 0
                        QQC2.ToolTip.text: (modelData && modelData.text) ? modelData.text : ""
                        contentItem: Icon {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            name: (modelData && modelData.iconName) ? modelData.iconName : ""
                            color: theme.palette.normal.backgroundSecondaryText
                        }
                        onClicked: if (modelData) modelData.trigger(listItem)
                    }
                }

                Repeater {
                    model: listItem._visibleLeadingActions
                    QQC2.ToolButton {
                        objectName: modelData && modelData.objectName ? modelData.objectName : ""
                        visible: modelData && modelData.visible && modelData.enabled
                        Accessible.ignored: !visible
                        implicitWidth: 28
                        implicitHeight: 28
                        QQC2.ToolTip.visible: hovered && modelData && modelData.text.length > 0
                        QQC2.ToolTip.text: (modelData && modelData.text) ? modelData.text : ""
                        contentItem: Icon {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            name: (modelData && modelData.iconName) ? modelData.iconName : ""
                            color: (modelData && (modelData.iconName === "delete" || modelData.iconName === "cancel"))
                                ? theme.palette.normal.negative
                                : theme.palette.normal.backgroundSecondaryText
                        }
                        onClicked: if (modelData) modelData.trigger(listItem)
                    }
                }
            }
        }
    }

    Loader {
        id: inlineMenuLoader
        active: false
        sourceComponent: QQC2.Menu {
            id: inlineMenu
            popupType: Qt.platform.pluginName !== "wayland" ? QQC2.Popup.Window : QQC2.Popup.Item
            onClosed: inlineMenuLoader.active = false
            Repeater {
                model: listItem._allInlineActions()
                QQC2.MenuItem {
                    text: modelData.text || modelData.iconName
                    onTriggered: modelData.trigger(listItem)
                }
            }
        }
    }

    Rectangle {
        id: dividerRect
        visible: true
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: theme.dark ? "#444444" : "#DCDCDC"
        z: 2
    }
}
