import QtQuick

Item {
    id: ab

    property var action: null
    property string styleName: ""
    property bool activeFocusOnPress: false
    property bool defaultBackground: true
    property string text: action ? action.text : ""
    property bool hovered: ma.containsMouse
    property bool pressed: ma.pressed
    property bool down: ma.pressed

    signal clicked()
    signal triggered(var value)
    signal pressAndHold()

    enabled: action ? action.enabled : true
    visible: action ? action.visible : true

    readonly property bool _isToolbarStyle: styleName === "ToolbarButtonStyle"

    implicitWidth: _isToolbarStyle ? Math.max(40, toolbarCol.implicitWidth + 12) : 32
    implicitHeight: _isToolbarStyle ? Math.max(40, toolbarCol.implicitHeight + 8) : 32

    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.ignored: !visible

    function trigger() {
        if (action && typeof action.trigger === "function") {
            action.trigger(ab);
        }
        ab.triggered(ab);
    }

    Rectangle {
        visible: ab.defaultBackground && (ab._isToolbarStyle || ab.hovered || ab.down)
        anchors.fill: parent
        radius: 4
        color: ab.down
            ? theme.palette.selected.background
            : (ab.hovered ? (theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: true
        onPressed: {
            if (ab.activeFocusOnPress) {
                ab.forceActiveFocus();
            }
        }
        onClicked: {
            if (ab.action && typeof ab.action.trigger === "function") {
                ab.action.trigger(ab);
            }
            ab.triggered(ab);
            ab.clicked();
        }
        onPressAndHold: ab.pressAndHold()
    }

    Column {
        id: toolbarCol
        visible: ab._isToolbarStyle && !!ab.action
        anchors.centerIn: parent
        spacing: 2

        Icon {
            visible: ab.action && ab.action.iconName && ab.action.iconName.length > 0
            name: (ab.action && ab.action.iconName) ? ab.action.iconName : ""
            width: 16
            height: 16
            anchors.horizontalCenter: parent.horizontalCenter
            color: ab.enabled ? theme.palette.normal.backgroundText : theme.palette.disabled.backgroundText
        }

        Text {
            visible: ab.action && ab.action.text && ab.action.text.length > 0
            text: (ab.action && ab.action.text) ? ab.action.text : ""
            font.pixelSize: 11
            anchors.horizontalCenter: parent.horizontalCenter
            color: ab.enabled ? theme.palette.normal.backgroundText : theme.palette.disabled.backgroundText
        }
    }
}
