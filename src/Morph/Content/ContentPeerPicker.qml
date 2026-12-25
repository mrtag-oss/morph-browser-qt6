import QtQuick
import Morph.Ui 1.0
import Morph.Content 1.0
import "."

Item {
    id: root
    objectName: "contentPeerPicker"
    anchors.fill: parent

    property int handler: ContentHandler.Source
    property int contentType: ContentType.Unknown
    property string mimeType: ""
    property alias showTitle: header.visible
    property var peer: null
    property var customPeerModelLoader: null
    property string headerText: ""
    property var activeTransfer: null

    readonly property var peersModel: (customPeerModelLoader && customPeerModelLoader.item)
        ? customPeerModelLoader.item.peers
        : defaultPeerModel.peers

    signal peerSelected()
    signal cancelPressed()

    ContentPeerModel {
        id: defaultPeerModel
        handler: root.handler
        contentType: root.contentType
        mimeType: root.mimeType
    }

    Rectangle {
        id: background
        anchors.fill: parent
        color: theme.palette.normal.background
    }

    Column {
        id: header
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }

        Rectangle {
            id: titleRect
            height: units.gu(7)
            anchors {
                left: parent.left
                right: parent.right
            }
            color: theme.palette.normal.background

            AbstractButton {
                id: cancelButton
                objectName: "cancelButton"
                width: height
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    left: parent.left
                }

                onTriggered: {
                    if (root.activeTransfer) {
                        root.activeTransfer.state = ContentTransfer.Aborted
                    }
                    root.cancelPressed()
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: units.gu(1)
                    radius: units.dp(4)
                    color: theme.palette.normal.base
                    visible: parent.pressed
                }

                Icon {
                    name: "close"
                    anchors.centerIn: parent
                    width: units.gu(2.5)
                    height: width
                    color: theme.palette.normal.foregroundText
                }
            }

            Label {
                anchors {
                    left: cancelButton.right
                    leftMargin: units.gu(1)
                    right: parent.right
                    rightMargin: units.gu(2)
                    verticalCenter: parent.verticalCenter
                }
                text: root.headerText ? root.headerText :
                      (root.handler === ContentHandler.Source) ? i18n.tr("Choose from") :
                      (root.handler === ContentHandler.Destination ? i18n.tr("Open with") : i18n.tr("Share to"))
                fontSize: "x-large"
                font.weight: Font.Normal
                elide: Text.ElideRight
                color: theme.palette.normal.foregroundText
            }
        }

        Rectangle {
            id: headerDivider
            anchors {
                left: parent.left
                right: parent.right
            }
            height: units.dp(1)
            color: theme.palette.normal.base
        }
    }

    Rectangle {
        id: appTitle
        anchors {
            top: header.visible ? header.bottom : parent.top
            left: parent.left
            right: parent.right
        }
        height: units.gu(4)
        color: theme.palette.normal.background

        Label {
            anchors {
                left: parent.left
                leftMargin: units.gu(2)
                verticalCenter: parent.verticalCenter
            }
            text: i18n.tr("Apps")
            fontSize: "small"
            color: theme.palette.normal.backgroundSecondaryText
        }

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            height: units.dp(1)
            color: theme.palette.normal.base
        }
    }

    Item {
        id: appsContainer
        anchors {
            top: appTitle.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }

        Component {
            id: peerDelegate
            Item {
                width: units.gu(13.5)
                height: units.gu(15)

                AbstractButton {
                    id: peerButton
                    objectName: "peerDelegate_" + (modelData ? modelData.appId : "")
                    anchors.fill: parent

                    HoverHandler {
                        id: hoverHandler
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: units.gu(0.5)
                        radius: units.dp(6)
                        color: theme.palette.normal.base
                        opacity: peerButton.pressed ? 0.35 : (hoverHandler.hovered ? 0.15 : 0.0)
                    }

                    MorphShape {
                        id: iconShape
                        anchors {
                            top: parent.top
                            topMargin: units.gu(1)
                            horizontalCenter: parent.horizontalCenter
                        }
                        radius: units.dp(12)
                        width: units.gu(8)
                        height: units.gu(8)
                        aspect: MorphShape.Flat
                        backgroundColor: theme.dark ? "#2E2E2E" : "#EFEFEF"
                        sourceFillMode: MorphShape.PreserveAspectFit
                        image: Image {
                            id: peerImage
                            objectName: "image"
                            sourceSize {
                                width: iconShape.width * 2
                                height: iconShape.height * 2
                            }
                            asynchronous: false
                            cache: false
                            fillMode: Image.PreserveAspectFit
                            source: modelData && modelData.appId ? ("image://morph-content/" + modelData.appId) : ""
                        }
                    }

                    Label {
                        id: peerLabel
                        objectName: "label"
                        anchors {
                            top: iconShape.bottom
                            topMargin: units.gu(1)
                            left: parent.left
                            right: parent.right
                            leftMargin: units.gu(0.75)
                            rightMargin: units.gu(0.75)
                        }
                        opacity: 0.9
                        fontSize: "small"
                        horizontalAlignment: Text.AlignHCenter
                        color: theme.palette.normal.foregroundText
                        text: modelData ? (modelData.name || modelData.appId) : ""
                        wrapMode: Text.Wrap
                        elide: Text.ElideRight
                        maximumLineCount: 2
                    }

                    onClicked: {
                        root.peer = modelData
                        root.peerSelected()
                    }
                }
            }
        }

        ResponsiveGridView {
            id: appPeers
            objectName: "peerGrid"
            anchors.fill: parent
            anchors.margins: units.gu(1)
            delegateWidth: units.gu(13.5)
            delegateHeight: units.gu(15)
            maximumNumberOfColumns: 6
            visible: root.peersModel && root.peersModel.length > 0
            model: root.peersModel
            delegate: peerDelegate
        }

        Label {
            id: emptyLabel
            objectName: "emptyPeerPickerLabel"
            visible: !root.peersModel || root.peersModel.length === 0
            anchors {
                top: parent.top
                topMargin: units.gu(4)
                horizontalCenter: parent.horizontalCenter
            }
            width: Math.min(parent.width - units.gu(6), units.gu(60))
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            color: theme.palette.normal.backgroundSecondaryText
            text: root.handler === ContentHandler.Source ?
                  i18n.tr("Sorry, there aren't currently any apps installed that can provide this type of content.") :
                  i18n.tr("Sorry, there aren't currently any apps installed that can handle this type of content.")
        }
    }

    Keys.onEscapePressed: {
        if (root.activeTransfer) {
            root.activeTransfer.state = ContentTransfer.Aborted
        }
        root.cancelPressed()
    }
}
