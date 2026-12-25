import QtQuick
import Morph.Ui 1.0

// Pure Qt 6 Fusion desktop tab item (replaces old Ubuntu/Lomiri shader contour)
Item {
    id: tab

    property color outsideColor
    property color backgroundColor: theme.palette.normal.background
    property color foregroundColor: theme.palette.normal.backgroundText
    property color contourColor: theme.palette.normal.base
    property color actionColor: theme.palette.normal.backgroundText
    property color highlightColor: theme.palette.selected.background
    property string title: ""
    property bool isFocused: false
    property bool isBeforeFocusedTab: false
    property bool isHovered: false
    property string iconName: ""
    property url iconSource: ""
    property string fallbackIcon: ""
    signal close()

    implicitHeight: 32
    implicitWidth: 210

    // Qt 6 Fusion tab background: clean top-rounded Fusion card for active tab, subtle hover fill for inactive
    Rectangle {
        id: tabBody
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: tab.isFocused ? 3 : 4
        anchors.bottom: parent.bottom
        anchors.bottomMargin: tab.isFocused ? -1 : 2
        radius: 5
        color: tab.isFocused
            ? tab.backgroundColor
            : (tab.isHovered ? (theme.dark ? "#383838" : "#E6E8EC") : "transparent")
        border.width: tab.isFocused ? 1 : 0
        border.color: tab.contourColor

        // Flatten bottom corners of active Fusion tab so it merges cleanly into toolbar below
        Rectangle {
            visible: tab.isFocused
            anchors.left: parent.left
            anchors.leftMargin: 1
            anchors.right: parent.right
            anchors.rightMargin: 1
            anchors.bottom: parent.bottom
            height: 6
            color: tab.backgroundColor
        }
    }

    Rectangle {
        id: tabSeparator
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 1
        height: 16
        color: tab.contourColor
        opacity: 0.65
        visible: !tab.isFocused && !tab.isBeforeFocusedTab
    }

    Loader {
        id: iconContainer
        active: iconName !== "" || iconSource.toString() !== "" || fallbackIcon !== ""
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        height: 16
        width: 16
        visible: status === Loader.Ready

        Component.onCompleted: {
            setSource(
                Qt.resolvedUrl("TabIcon.qml"),
                {
                    "iconName": Qt.binding(function() { return iconName; }),
                    "iconSource": Qt.binding(function() { return iconSource; }),
                    "fallbackIcon": Qt.binding(function() { return fallbackIcon; })
                }
            );
        }
        Component.onDestruction: source = "";
    }

    Label {
        textSize: Label.Small
        font.weight: tab.isFocused ? Font.Medium : Font.Normal
        anchors.left: iconContainer.visible ? iconContainer.right : parent.left
        anchors.leftMargin: iconContainer.visible ? 6 : 8
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: tabCloseButton.left
        anchors.rightMargin: 4
        elide: Text.ElideRight
        text: tab.title
        color: tab.foregroundColor
    }

    MouseArea {
        id: tabCloseButton
        objectName: "tabCloseButton"
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: 2
        width: 24
        hoverEnabled: true
        onClicked: tab.close()

        Rectangle {
            anchors.centerIn: parent
            width: 18
            height: 18
            radius: 3
            color: tabCloseButton.pressed
                ? theme.palette.selected.background
                : (tabCloseButton.containsMouse ? (theme.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.1)) : "transparent")
        }

        Icon {
            width: 10
            height: 10
            anchors.centerIn: parent
            asynchronous: true
            name: "close"
            color: tab.actionColor
        }
    }
}
