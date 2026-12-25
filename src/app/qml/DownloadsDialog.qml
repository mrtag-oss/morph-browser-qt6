/*
 * Copyright 2015-2016 Canonical Ltd.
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
import QtWebEngine
import Morph.Ui 1.0
import QtQuick.Layouts
import Morph.Content 1.0
import webbrowsercommon.private 0.1

import "MimeTypeMapper.js" as MimeTypeMapper
import "FileUtils.js" as FileUtils

Popover {
    id: downloadsDialog

    Accessible.role: Accessible.Dialog
    Accessible.name: titleLabel.text

    property var downloadsList: []
    property bool isEmpty: downloadsListView.count === 0
    readonly property real controlsHeight: headerRow.height + buttonsBar.height + units.dp(52)
    property real maximumWidth: units.dp(420)
    property real preferredWidth: browser.width - units.gu(6)
    
    property real maximumHeight: browser.height - units.gu(6)
    property real preferredHeight: downloadsDialogColumn.implicitHeight + units.dp(24)
    
    signal showDownloadsPage()

    contentHeight: preferredHeight > maximumHeight ? maximumHeight : preferredHeight
    contentWidth: preferredWidth > maximumWidth ? maximumWidth : preferredWidth
    
    grabDismissAreaEvents: true

    ColumnLayout {
        id: downloadsDialogColumn
        
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            margins: units.dp(12)
        }

        spacing: units.dp(10)

        RowLayout {
            id: headerRow
            Layout.fillWidth: true

            Label {
                id: titleLabel
                Layout.fillWidth: true
                textSize: Label.Medium
                font.weight: Font.DemiBold
                text: i18n.tr("Recent Downloads")
            }

            AbstractButton {
                id: closeButton
                Layout.preferredWidth: units.dp(28)
                Layout.preferredHeight: units.dp(28)
                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Close")
                onClicked: PopupUtils.close(downloadsDialog)

                Icon {
                    id: closeIcon
                    name: "close"
                    width: units.dp(14)
                    height: units.dp(14)
                    anchors.centerIn: parent
                    color: theme.palette.normal.backgroundSecondaryText
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: units.dp(1)
            color: theme.dark ? "#444444" : "#E2E5EA"
        }
        
        Rectangle {
            id: emptyLabel
            
            visible: isEmpty
            color: "transparent"

            Layout.preferredHeight: units.gu(9)
            Layout.minimumHeight: label.height
            Layout.fillWidth: true
            
            Label {
                id: label
                text: i18n.tr("No Recent Downloads")
                textSize: Label.Small
                color: theme.palette.normal.backgroundSecondaryText
                anchors.centerIn: parent
            }
        }

        ListView {
            id: downloadsListView
            
            visible: !isEmpty
            Layout.fillWidth: true
            Layout.preferredHeight: downloadsListView.count * units.dp(62)
            Layout.maximumHeight: Math.max(units.dp(62), browser.height - controlsHeight - units.gu(6))
            Layout.minimumHeight: units.dp(62)
            clip: true

            model: downloadsList

            property int selectedIndex: -1
            
            delegate: SimpleDownloadDelegate {
                download: modelData
                title.text: modelData.downloadFileName
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.downloadFileName + (cancelled ? " (" + i18n.tr("Cancelled") + ")" : "")
                subtitle.text: if (cancelled) {
                            i18n.tr("Cancelled")
                        } else {
                            // TRANSLATORS: %1 is the percentage of the download completed so far
                            (error
                                ? modelData.interruptReasonString
                                : (incomplete
                                    ? ((paused ? (i18n.tr("Paused") + " · ") : "") + i18n.tr("%1%").arg(progress))
                                    : i18n.tr("Completed")))
                            + " · " + FileUtils.formatBytes(download.receivedBytes)
                        }
                        
                image: !incomplete && thumbnailLoader.status == Loader.Ready 
                              && (modelData.mimeType.indexOf("image") === 0 
                                  || modelData.mimeType.indexOf("video") === 0)
                              ? `image://thumbnailer/file://${modelData.downloadDirectory}/${modelData.downloadFileName}` : ""
                icon: MimeDatabase.iconForMimetype(modelData.mimeType)
                
                onClicked: {
                    if (!incomplete && !error) {
                        contentExportLoader.item.openDialog(`${download.downloadDirectory}/${download.downloadFileName}`, MimeTypeMapper.mimeTypeToContentType(download.mimeType), download.mimeType, download.url, title.text)
                    } else if (incomplete && !error) {
                        triggerPauseResume()
                    }
                }
                
                onRemove: downloadsListView.removeItem(index)
                onCancel: {
                    if (download) {
                        DownloadsModel.cancelDownload(ActiveDownloadsSingleton.downloadIdPrefixOfCurrentSession.concat(download.id))
                    }
                }
                onDeleted: {
                    if (!incomplete && !cancelled) {
                        DownloadsModel.deleteDownload(`${download.downloadDirectory}/${download.downloadFileName}`)
                    }
                }
            }

            Keys.onDeletePressed: {
                currentItem.removeItem(currentItem.download)
            }
            
            function removeItem(index) {
                downloadsList.splice(index, 1);
                model = downloadsList
                forceLayout()
            }
            
            function clear() {
                downloadsList.splice(0, downloadsList.length);
                model = downloadsList
                forceLayout()
            }
        }
        
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: units.dp(1)
            color: theme.dark ? "#444444" : "#E2E5EA"
        }

        Item {
            id: buttonsBar

            Layout.fillWidth: true
            implicitHeight: Math.max(clearButton.implicitHeight, viewButton.implicitHeight)

            Button {
                id: clearButton
                visible: !isEmpty
                objectName: "downloadsDialog.clearButton"
                text: i18n.tr("Clear")
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.ignored: !visible
                Accessible.onPressAction: downloadsListView.clear()
                onClicked: {
                    downloadsListView.clear()
                }
            }

            Button {
                id: viewButton
                objectName: "downloadsDialog.viewButton"
                anchors.right: parent.right
                text: i18n.tr("View All")
                color: theme.palette.normal.activity
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.onPressAction: {
                    showDownloadsPage()
                    PopupUtils.close(downloadsDialog)
                }
                onClicked: {
                    showDownloadsPage()
                    PopupUtils.close(downloadsDialog)
                }
            }
        }
    }
    
    Loader {
        id: thumbnailLoader
        source: "Thumbnailer.qml"
    }
}
