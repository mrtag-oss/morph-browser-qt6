import QtQuick
import QtQuick.Controls as QQC2

QQC2.ToolBar {
    id: pageHeader

    property string title: ""
    property string subtitle: ""
    property Item contents: null
    property var flickable: null
    property bool exposed: true

    readonly property ActionBar leadingActionBar: ActionBar {
        id: leadingBarObj
        numberOfSlots: 1
    }

    readonly property ActionBar trailingActionBar: ActionBar {
        id: trailingBarObj
        numberOfSlots: 3
    }

    implicitHeight: subtitle.length > 0 ? 52 : 44
    height: implicitHeight
    padding: 0
    Accessible.ignored: !visible

    onContentsChanged: {
        if (contents) {
            contents.parent = customContentsHost;
            contents.anchors.fill = customContentsHost;
        }
    }

    background: Rectangle {
        color: theme.palette.normal.background
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: theme.palette.normal.base
        }
    }

    contentItem: Item {
        anchors.fill: parent

        Row {
            id: leadingRow
            anchors.left: parent.left
            anchors.leftMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Repeater {
                model: leadingBarObj.actions
                QQC2.ToolButton {
                    objectName: modelData && modelData.objectName ? (modelData.objectName + "_button") : ""
                    visible: !modelData || modelData.visible
                    enabled: !modelData || modelData.enabled
                    implicitWidth: 36
                    implicitHeight: 36
                    Accessible.role: Accessible.Button
                    Accessible.name: (modelData && modelData.text) ? modelData.text : ((modelData && modelData.objectName) ? modelData.objectName : "")
                    Accessible.ignored: !visible
                    Accessible.onPressAction: if (modelData) modelData.trigger(this)
                    contentItem: Icon {
                        anchors.centerIn: parent
                        width: 18
                        height: 18
                        name: (modelData && modelData.iconName) ? modelData.iconName : ""
                        color: parent.enabled ? theme.palette.normal.backgroundText : theme.palette.disabled.backgroundText
                    }
                    onClicked: if (modelData) modelData.trigger(this)
                }
            }
        }

        Item {
            id: centerHost
            anchors.left: leadingRow.right
            anchors.leftMargin: leadingRow.width > 0 ? 8 : 12
            anchors.right: trailingRow.left
            anchors.rightMargin: 8
            anchors.top: parent.top
            anchors.bottom: parent.bottom

            Item {
                id: customContentsHost
                anchors.fill: parent
                visible: pageHeader.contents !== null
            }

            Column {
                visible: pageHeader.contents === null
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1

                Text {
                    width: parent.width
                    text: pageHeader.title
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    color: theme.palette.normal.backgroundText
                }

                Text {
                    visible: pageHeader.subtitle.length > 0
                    width: parent.width
                    text: pageHeader.subtitle
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    color: theme.palette.normal.backgroundSecondaryText
                }
            }
        }

        Row {
            id: trailingRow
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Repeater {
                model: trailingBarObj.actions
                QQC2.ToolButton {
                    objectName: modelData && modelData.objectName ? (modelData.objectName + "_button") : ""
                    visible: !modelData || modelData.visible
                    enabled: !modelData || modelData.enabled
                    implicitWidth: 36
                    implicitHeight: 36
                    Accessible.role: Accessible.Button
                    Accessible.name: (modelData && modelData.text) ? modelData.text : ((modelData && modelData.objectName) ? modelData.objectName : "")
                    Accessible.ignored: !visible
                    Accessible.onPressAction: if (modelData) modelData.trigger(this)
                    contentItem: Icon {
                        anchors.centerIn: parent
                        width: 18
                        height: 18
                        name: (modelData && modelData.iconName) ? modelData.iconName : ""
                        color: parent.enabled ? theme.palette.normal.backgroundText : theme.palette.disabled.backgroundText
                    }
                    onClicked: if (modelData) modelData.trigger(this)
                }
            }
        }
    }
}
