import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls as QQC2

T.TextField {
    id: tf

    property Item primaryItem: null
    property Item secondaryItem: null
    property bool hasClearButton: true
    property bool highlighted: false
    property bool mobileSelectionMode: false
    property bool suppressDefaultPopover: false
    property bool mobileHandleDragging: false
    property url popover: ""
    property bool _clearing: false
    signal mobilePressAndHold(int pos, bool fromTouch)

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            Math.max(contentWidth, placeholderLabel.implicitWidth) + leftPadding + rightPadding)
    implicitHeight: Math.max(34, contentHeight + topPadding + bottomPadding)
    topPadding: 4
    bottomPadding: 4
    verticalAlignment: TextInput.AlignVCenter
    selectByMouse: !mobileSelectionMode
    color: theme.palette.normal.fieldText
    selectionColor: mobileSelectionMode ? (theme.dark ? "#2B579A" : "#A8C7FA") : theme.palette.normal.focus
    selectedTextColor: mobileSelectionMode ? (theme.dark ? "#FFFFFF" : theme.palette.normal.fieldText) : "#FFFFFF"
    placeholderTextColor: theme.palette.normal.backgroundTertiaryText
    Accessible.ignored: !visible

    // Custom right-click menu without window-level Action shortcuts (Qt 6.12 Fusion's
    // default TextEditingContextMenu attaches global StandardKey.Paste/Copy/Cut/SelectAll
    // actions that hijack Ctrl+V from web pages even when this TextField is unfocused).
    QQC2.ContextMenu.menu: QQC2.Menu {
        popupType: Qt.platform.pluginName !== "wayland" ? QQC2.Popup.Window : QQC2.Popup.Item

        QQC2.MenuItem {
            text: i18n.tr("Undo")
            enabled: !tf.readOnly && tf.canUndo
            onTriggered: tf.undo()
        }
        QQC2.MenuItem {
            text: i18n.tr("Redo")
            enabled: !tf.readOnly && tf.canRedo
            onTriggered: tf.redo()
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18n.tr("Cut")
            enabled: !tf.readOnly && tf.selectedText.length > 0 && tf.echoMode === TextInput.Normal
            onTriggered: tf.cut()
        }
        QQC2.MenuItem {
            text: i18n.tr("Copy")
            enabled: tf.selectedText.length > 0 && tf.echoMode === TextInput.Normal
            onTriggered: tf.copy()
        }
        QQC2.MenuItem {
            text: i18n.tr("Paste")
            enabled: !tf.readOnly && tf.canPaste
            onTriggered: tf.paste()
        }
        QQC2.MenuItem {
            text: i18n.tr("Delete")
            enabled: !tf.readOnly && tf.selectedText.length > 0
            onTriggered: tf.remove(tf.selectionStart, tf.selectionEnd)
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18n.tr("Select All")
            enabled: tf.length > 0 && tf.selectedText.length < tf.length
            onTriggered: tf.selectAll()
        }
    }

    Text {
        id: placeholderLabel
        x: tf.leftPadding
        y: tf.topPadding
        width: Math.max(0, tf.width - tf.leftPadding - tf.rightPadding)
        height: Math.max(0, tf.height - tf.topPadding - tf.bottomPadding)
        text: tf.placeholderText
        font: tf.font
        color: tf.placeholderTextColor
        verticalAlignment: tf.verticalAlignment
        horizontalAlignment: tf.effectiveHorizontalAlignment
        elide: Text.ElideRight
        visible: !tf.length && !tf.preeditText && (!tf.activeFocus || tf.horizontalAlignment !== Qt.AlignHCenter)
    }

    leftPadding: 10 + (primaryHost.width > 0 ? primaryHost.width + 6 : 0)
    rightPadding: 8 + (secondaryHost.width > 0 ? secondaryHost.width + 4 : 0) + (clearBtn.visible ? clearBtn.width + 4 : 0)

    onPrimaryItemChanged: {
        if (primaryItem) {
            primaryItem.parent = primaryHost;
            primaryItem.anchors.verticalCenter = primaryHost.verticalCenter;
        }
    }

    onSecondaryItemChanged: {
        if (secondaryItem) {
            secondaryItem.parent = secondaryHost;
            secondaryItem.anchors.verticalCenter = secondaryHost.verticalCenter;
        }
    }

    // Compatible input_handler so inputMethodHandler (double-click / long-press selection popover) works seamlessly
    Item {
        id: inputHandler
        objectName: "input_handler"
        visible: false
        readonly property Item main: tf
        readonly property Item input: tf
        readonly property Item flickable: null
        property var popover: null
        property string state: ""
        property bool suppressReleaseEvent: false

        function cursorPosition(x, y) {
            return tf.positionAt(x, y);
        }

        function pressAndHold(pos: int, fromTouch: bool) {
            if (popover) {
                PopupUtils.close(popover);
                popover = null;
            }
            if (tf.suppressDefaultPopover) {
                if (tf.mobileSelectionMode) {
                    state = "selection";
                    tf.mobilePressAndHold(pos, fromTouch);
                } else {
                    state = "";
                }
                return;
            }
            state = "selection";
            if (tf.popover && tf.popover.toString().length > 0) {
                popover = PopupUtils.open(tf.popover, tf, { "target": tf });
            } else {
                popover = PopupUtils.open(defaultInputPopoverComponent, tf, { "target": tf });
            }
        }
    }

    Component {
        id: defaultInputPopoverComponent
        Popover {
            id: inputPop
            property var target: tf
            objectName: "text_input_contextmenu"
            autoClose: true
            grabDismissAreaEvents: false
            contentWidth: popRow.implicitWidth + 12
            contentHeight: popRow.implicitHeight + 8

            Row {
                id: popRow
                anchors.centerIn: parent
                spacing: 2

                QQC2.ToolButton {
                    objectName: "selectAllAction_button"
                    text: i18n.tr("Select All")
                    visible: inputPop.target && inputPop.target.text.length > 0
                        && inputPop.target.selectedText !== inputPop.target.text
                    onClicked: {
                        inputPop.target.selectAll();
                    }
                }
                QQC2.ToolButton {
                    objectName: "cutAction_button"
                    text: i18n.tr("Cut")
                    visible: inputPop.target && !inputPop.target.readOnly && inputPop.target.selectedText.length > 0
                    onClicked: {
                        inputPop.target.cut();
                        PopupUtils.close(inputPop);
                    }
                }
                QQC2.ToolButton {
                    objectName: "copyAction_button"
                    text: i18n.tr("Copy")
                    visible: inputPop.target && inputPop.target.selectedText.length > 0
                    onClicked: {
                        inputPop.target.copy();
                        PopupUtils.close(inputPop);
                    }
                }
                QQC2.ToolButton {
                    objectName: "pasteAction_button"
                    text: i18n.tr("Paste")
                    visible: inputPop.target && !inputPop.target.readOnly && inputPop.target.canPaste
                    onClicked: {
                        inputPop.target.paste();
                        PopupUtils.close(inputPop);
                    }
                }
            }
        }
    }

    onSelectedTextChanged: {
        if (selectedText.length === 0 && inputHandler.popover) {
            PopupUtils.close(inputHandler.popover);
            inputHandler.popover = null;
            inputHandler.state = "";
        }
    }

    onActiveFocusChanged: {
        if (!activeFocus && inputHandler.popover) {
            PopupUtils.close(inputHandler.popover);
            inputHandler.popover = null;
            inputHandler.state = "";
        }
    }

    background: Rectangle {
        radius: 4
        color: theme.palette.normal.field
        border.width: tf.activeFocus ? 1.5 : 1
        border.color: tf.activeFocus
            ? theme.palette.normal.focus
            : (tf.hovered ? (theme.dark ? "#6E6E6E" : "#9AA0A8") : (theme.dark ? "#505050" : "#C2C6CC"))
    }

    Item {
        id: primaryHost
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: (tf.primaryItem && tf.primaryItem.visible) ? tf.primaryItem.width : 0
        height: parent.height
        z: 2
    }

    MouseArea {
        id: clearBtn
        objectName: "clear_button"
        visible: tf.hasClearButton && tf.activeFocus && !tf.readOnly && tf.text.length > 0
        anchors.right: secondaryHost.left
        anchors.rightMargin: secondaryHost.width > 0 ? 4 : 0
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? 22 : 0
        height: 22
        hoverEnabled: true
        z: 2

        Rectangle {
            anchors.centerIn: parent
            width: 18
            height: 18
            radius: 9
            color: clearBtn.containsMouse
                ? (theme.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.1))
                : "transparent"
        }

        Icon {
            anchors.centerIn: parent
            width: 12
            height: 12
            name: "close"
            color: theme.palette.normal.backgroundSecondaryText
        }

        onClicked: {
            tf.clear();
            tf.forceActiveFocus();
        }
    }

    Item {
        id: secondaryHost
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        width: (tf.secondaryItem && tf.secondaryItem.visible) ? tf.secondaryItem.width : 0
        height: parent.height
        z: 2
    }
}
