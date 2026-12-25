import QtQuick
import QtQuick.Controls as QQC2

Item {
    id: sectionsRoot

    property list<Action> actions
    property var model: null
    property int selectedIndex: 0

    readonly property var _items: {
        var out = [];
        if (actions && actions.length > 0) {
            for (var i = 0; i < actions.length; ++i) {
                out.push(actions[i]);
            }
            return out;
        }
        if (model && model.length > 0) {
            for (var j = 0; j < model.length; ++j) {
                out.push(model[j]);
            }
            return out;
        }
        return out;
    }

    implicitHeight: 40
    height: implicitHeight
    implicitWidth: row.implicitWidth
    width: implicitWidth

    Row {
        id: row
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        spacing: 6

        Repeater {
            model: sectionsRoot._items

            Item {
                id: sectionBtn
                readonly property bool selected: index === sectionsRoot.selectedIndex
                readonly property string labelText: {
                    if (typeof modelData === "string") return modelData;
                    if (modelData && modelData.text !== undefined) return modelData.text;
                    return "";
                }
                objectName: "section_button_" + index
                height: sectionsRoot.height
                width: Math.max(84, secLbl.implicitWidth + 28)

                Accessible.role: Accessible.PageTab
                Accessible.name: labelText
                Accessible.onPressAction: {
                    sectionsRoot.selectedIndex = index;
                    if (modelData && typeof modelData.trigger === "function") {
                        modelData.trigger(sectionBtn);
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 5
                    anchors.bottomMargin: 5
                    radius: 4
                    color: secMouse.containsMouse && !sectionBtn.selected
                        ? (theme.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05))
                        : "transparent"
                }

                Label {
                    id: secLbl
                    anchors.centerIn: parent
                    text: sectionBtn.labelText
                    textSize: Label.Small
                    font.weight: sectionBtn.selected ? Font.DemiBold : Font.Normal
                    color: sectionBtn.selected
                        ? theme.palette.normal.focus
                        : (secMouse.containsMouse
                            ? theme.palette.normal.backgroundText
                            : theme.palette.normal.backgroundSecondaryText)
                }

                Rectangle {
                    visible: sectionBtn.selected
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.bottom: parent.bottom
                    height: 2
                    radius: 1
                    color: theme.palette.normal.focus
                }

                MouseArea {
                    id: secMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        sectionsRoot.selectedIndex = index;
                        if (modelData && typeof modelData.trigger === "function") {
                            modelData.trigger(sectionBtn);
                        }
                    }
                }
            }
        }
    }
}
