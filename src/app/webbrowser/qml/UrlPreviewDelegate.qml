/*
 * Copyright 2015-2016 Canonical Ltd.
 *
 * This file is part of morph-browser.
 *
 * morph-browser is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * morph-browser is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import QtQuick
import Morph.Ui 1.0
import webbrowserapp.private 0.1
import webbrowsercommon.private 0.1
import ".."

AbstractButton {
    id: preview

    property url icon
    property alias title: titleLabel.text
    property url url
    property bool showFavicon: true

    property alias previewHeight: previewShape.height
    property alias previewWidth: previewShape.width

    defaultBackground: false

    readonly property real cardPadX: Math.min(units.dp(10), Math.max(units.dp(4), (width - previewWidth) / 2 - units.dp(2)))
    readonly property real cardPadY: Math.min(units.dp(9), Math.max(units.dp(4), (height - contentColumn.implicitHeight) / 2 - units.dp(2)))

    signal setCurrent()
    signal removed()

    Accessible.role: Accessible.Button
    Accessible.name: preview.title
    Accessible.onPressAction: preview.clicked()

    onPressAndHold: previewShape.openContextMenu()

    Rectangle {
        id: cardFrame
        anchors.centerIn: parent
        width: previewShape.width + preview.cardPadX * 2
        height: contentColumn.implicitHeight + preview.cardPadY * 2
        radius: units.dp(8)
        color: preview.pressed
            ? theme.palette.selected.background
            : (preview.hovered
                ? (theme.dark ? Qt.rgba(1, 1, 1, 0.08) : "#EEF3F8")
                : "transparent")
        border.width: 1
        border.color: preview.hovered || preview.pressed
            ? (theme.dark ? "#545860" : "#C4D1E0")
            : "transparent"

        Behavior on color { ColorAnimation { duration: 100 } }
        Behavior on border.color { ColorAnimation { duration: 100 } }
    }

    Column {
        id: contentColumn
        anchors.centerIn: cardFrame
        width: previewShape.width
        spacing: units.dp(7)

        Item {
            width: parent.width
            height: Math.max(units.dp(18), titleLabel.implicitHeight)

            Loader {
                id: favicon
                width: active ? units.dp(16) : 0
                height: units.dp(16)
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                sourceComponent: Favicon {
                    source: preview.icon
                    anchors.fill: parent
                }
                active: preview.showFavicon
            }

            Label {
                id: titleLabel
                anchors.left: favicon.right
                anchors.leftMargin: showFavicon ? units.dp(7) : 0
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: preview.title
                elide: Text.ElideRight
                textSize: Label.Small
                font.weight: Font.Medium
                color: theme.palette.normal.backgroundText
            }
        }

        MorphShape {
            id: previewShape
            width: units.gu(26)
            height: units.gu(16)
            radius: units.dp(6)
            backgroundColor: previewShape.hasPreview
                ? theme.palette.normal.foreground
                : (theme.dark ? "#2E3033" : "#F3F5F8")

            property url previewUrl: Qt.resolvedUrl(PreviewManager.previewPathFromUrl(preview.url))
            readonly property bool hasPreview: FileOperations.exists(previewUrl)

            source: Image {
                id: previewImage
                source: previewShape.hasPreview ? previewShape.previewUrl : ""
                sourceSize.width: Math.max(256, Math.round(previewShape.width * 2))
                cache: false
                asynchronous: true
            }
            sourceFillMode: MorphShape.PreserveAspectCrop
            sourceHorizontalAlignment: MorphShape.AlignLeft
            sourceVerticalAlignment: MorphShape.AlignTop

            Connections {
                target: PreviewManager
                function onPreviewSaved(pageUrl, previewUrl) {
                    if (pageUrl != preview.url) return
                    previewImage.source = ""
                    previewImage.source = previewShape.previewUrl
                }
            }

            function openContextMenu() {
                preview.setCurrent()
                PopupUtils.open(contextMenuComponent, previewShape)
            }

            Icon {
                anchors.centerIn: parent
                width: units.dp(24)
                height: units.dp(24)
                name: "stock_website"
                visible: !previewShape.hasPreview
                color: theme.palette.normal.backgroundTertiaryText
                opacity: 0.48
                asynchronous: true
            }
        }
    }

    MouseArea {
        anchors.fill: cardFrame
        acceptedButtons: Qt.RightButton
        onClicked: previewShape.openContextMenu()
    }

    Component {
        id: contextMenuComponent
        ActionSelectionPopover {
            objectName: "urlPreviewDelegate.contextMenu"
            grabDismissAreaEvents: true
            actions: ActionList {
                Action {
                    objectName: "delete"
                    text: i18n.tr("Remove")
                    onTriggered: {
                        preview.removed()
                        preview.GridView.view.forceActiveFocus()
                    }
                }
            }
        }
    }
}
