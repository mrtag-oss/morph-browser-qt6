import QtQuick
import QtQuick.Controls as QQC2

Item {
    id: selector

    property var model: []
    property int selectedIndex: 0
    property Component delegate: null
    property real itemHeight: 36
    property real containerHeight: Math.min(itemHeight * Math.max(1, _count), 180)
    property bool expanded: false
    property string text: ""
    property bool showDivider: false

    readonly property int _count: !model ? 0 : (model.count !== undefined ? model.count : (model.length !== undefined ? model.length : 0))

    signal delegateClicked(int index)

    width: parent ? parent.width : 240
    implicitHeight: (headerLbl.visible ? headerLbl.implicitHeight + 4 : 0) + listFrame.height
    height: implicitHeight

    Label {
        id: headerLbl
        visible: selector.text.length > 0
        text: selector.text
        textSize: Label.Small
        font.bold: true
        color: theme.palette.normal.backgroundSecondaryText
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
    }

    Rectangle {
        id: listFrame
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: headerLbl.visible ? headerLbl.bottom : parent.top
        anchors.topMargin: headerLbl.visible ? 4 : 0
        height: selector.expanded
            ? Math.max(selector.itemHeight, selector.containerHeight)
            : selector.itemHeight
        radius: 3
        clip: true
        color: theme.palette.normal.field
        border.width: 1
        border.color: theme.dark ? "#525252" : "#B8B8B8"

        ListView {
            id: optList
            anchors.fill: parent
            model: selector.model
            currentIndex: selector.selectedIndex
            interactive: selector.expanded
            clip: true

            delegate: Item {
                id: delWrap
                width: optList.width
                height: (selector.expanded || index === selector.selectedIndex) ? selector.itemHeight : 0
                visible: selector.expanded || index === selector.selectedIndex
                clip: true

                Rectangle {
                    anchors.fill: parent
                    color: (selector.expanded && index === selector.selectedIndex)
                        ? theme.palette.selected.background
                        : (delMouse.containsMouse ? (theme.dark ? Qt.rgba(1, 1, 1, 0.06) : "#EBF4FC") : "transparent")
                }

                Loader {
                    id: innerLoader
                    anchors.left: parent.left
                    anchors.right: chevronIcon.visible ? chevronIcon.left : parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    sourceComponent: selector.delegate
                    property var modelData: (typeof parent.ListView.view !== "undefined" && typeof model !== "undefined")
                        ? (model.modelData !== undefined ? model.modelData : model)
                        : null
                    property int modelIndex: index
                    onLoaded: {
                        if (item && item.hasOwnProperty("selected")) {
                            item.selected = Qt.binding(function() { return index === selector.selectedIndex; });
                        }
                    }
                }

                Icon {
                    id: chevronIcon
                    visible: !selector.expanded && index === selector.selectedIndex
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14
                    height: 14
                    name: "dropdown-menu"
                    color: theme.palette.normal.backgroundSecondaryText
                }

                Rectangle {
                    visible: selector.expanded && index < selector._count - 1
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: theme.dark ? "#444444" : "#E4E4E4"
                }

                MouseArea {
                    id: delMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (!selector.expanded) {
                            selector.expanded = true;
                        } else {
                            selector.selectedIndex = index;
                            selector.expanded = false;
                            selector.delegateClicked(index);
                        }
                    }
                }
            }
        }
    }
}
