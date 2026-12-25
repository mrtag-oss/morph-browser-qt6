/*
 * Copyright 2021 UBports Foundation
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
import Morph.Content 1.0
import QtQuick.Controls as QQC2

import webbrowsercommon.private 0.1

QQC2.Dialog {
    id: contentExportDialog

    objectName: "contentExportDialog"

    property alias path: exportPeerPicker.path
    property alias contentType: exportPeerPicker.contentType
    property string mimeType
    property string downloadUrl
    property string fileName

    property real maximumWidth: units.gu(90)
    property real preferredWidth: parent.width

    property real maximumHeight: units.gu(90)
    property real preferredHeight: parent.height

    signal preview(string url)

    width: preferredWidth > maximumWidth ? maximumWidth : preferredWidth
    height: preferredHeight > maximumHeight ? maximumHeight : preferredHeight
    x: (parent.width - width) / 2
    parent: QQC2.Overlay.overlay
    topPadding: units.gu(0.2)
    leftPadding: units.gu(0.2)
    rightPadding: units.gu(0.2)
    bottomPadding: units.gu(0.2)
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
    modal: true

    QQC2.Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, 0.42)
        Behavior on opacity { NumberAnimation { duration: 120 } }
    }

    function openDialog(_downloadPath, _contentType, _mimeType, _downloadURL, _fileName){
        path = _downloadPath
        contentType = _contentType
        mimeType = _mimeType
        downloadUrl = _downloadURL
        fileName = _fileName
        y = Qt.binding(function(){ return (parent.height - height) / 2 })
        open()
    }

    function openFileInBrowser() {
        contentExportDialog.close()
        var fileUrl = (contentExportDialog.path.indexOf("file://") === 0)
            ? contentExportDialog.path
            : ("file://" + contentExportDialog.path.replace(/%/g, "%25").replace(/#/g, "%23").replace(/\?/g, "%3F"))
        preview(fileUrl)
    }

    Item {
        anchors.fill: parent

        PageHeader {
            id: header

            title: i18n.tr("Open with")
            subtitle: i18n.tr("File name: %1").arg(contentExportDialog.fileName)

            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
            }

            leadingActionBar.actions: [
                Action {
                    iconName: "close"
                    text: i18n.tr("Close")
                    onTriggered: contentExportDialog.close()
                }
            ]

            trailingActionBar {
                actions: [
                    Action {
                        iconName: "external-link"
                        text: i18n.tr("Open link in browser")
                        visible: (contentExportDialog.downloadUrl !== "") && (contentExportDialog.contentType !== ContentType.Unknown)
                        onTriggered: {
                            contentExportDialog.close()
                            preview(contentExportDialog.downloadUrl);
                        }
                    },
                    Action {
                        iconName: "document-open"
                        text: i18n.tr("Open file in browser")
                        visible: (contentExportDialog.contentType !== ContentType.Unknown)
                        onTriggered: contentExportDialog.openFileInBrowser()
                    }
               ]
            }
        }

        Item {
            id: contentPickerItem

            anchors {
                top: header.bottom
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }

            ContentPeerPicker {
                id: exportPeerPicker

                property string path

                focus: visible
                handler: ContentHandler.Destination
                mimeType: contentExportDialog.mimeType
                showTitle: false

                onPeerSelected: {
                    if (peer && (peer.appId === "__morph_browser__"
                                 || peer.appId === "morph-browser"
                                 || peer.appId === "morph-browser-qt6")) {
                        contentExportDialog.openFileInBrowser()
                        return
                    }
                    var transfer = peer.request()
                    if (transfer.state === ContentTransfer.InProgress) {
                        transfer.items = [contentItemComponent.createObject(
                            contentExportDialog, {"url": `file://${path}`})]
                        transfer.state = ContentTransfer.Charged
                    }
                    contentExportDialog.close()
                }
                onCancelPressed: contentExportDialog.close()
                Keys.onEscapePressed: contentExportDialog.close()
            }
        }
    }

    Component {
        id: contentItemComponent
        ContentItem {}
    }
}
