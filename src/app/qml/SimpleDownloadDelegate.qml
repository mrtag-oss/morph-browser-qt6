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
import QtWebEngine
import Morph.Ui 1.0

ListItem {
    id: simpleDownloadDelegate

    property var download
    property alias title: listItemlayout.title
    property alias subtitle: listItemlayout.subtitle
    property string icon
    property alias image: thumbimage.source

    readonly property bool incomplete: download ? !download.isFinished : false
    readonly property bool cancelled: download
        ? (download.state === WebEngineDownloadRequest.DownloadCancelled
           || download.interruptReason === WebEngineDownloadRequest.UserCanceled)
        : false
    readonly property bool error: download
        ? (cancelled
           || download.state === WebEngineDownloadRequest.DownloadInterrupted
           || download.interruptReason > WebEngineDownloadRequest.NoReason)
        : false
    readonly property bool paused: download ? download.isPaused : false
    readonly property int progress: (download && download.totalBytes > 0) ? Math.round(100 * (download.receivedBytes / download.totalBytes)) : 0
    
    signal cancel()
    signal remove()
    signal deleted()

    function triggerPauseResume() {
        if (!download || !incomplete || error || cancelled) {
            return
        }
        if (paused) {
            download.resume()
        } else {
            download.pause()
        }
    }

    function triggerCancel() {
        if (!download || !incomplete || error || cancelled) {
            return
        }
        download.cancel()
        cancel()
    }
    
    divider.visible: false
    height: units.dp(62)
    // Inline pause/cancel buttons are already rendered in the row while downloading;
    // keep hover inline actions for finished/error rows so active controls never jump
    // or duplicate the cancel icon (right-click still exposes all actions).
    swipeEnabled: !incomplete || error

    MimeData {
        id: linkMimeData
        
        text: download ? download.url : ""
    }
    
    ListItemLayout {
        id: listItemlayout
        height: parent.height
        padding.top: units.dp(8)
        padding.bottom: (incomplete && !error) ? units.dp(12) : units.dp(8)
        padding.leading: units.dp(10)
        padding.trailing: units.dp(10)

        title.textSize: Label.Small
        title.font.weight: Font.Medium
        title.Accessible.role: Accessible.StaticText
        title.Accessible.name: title.text
        subtitle.textSize: Label.XSmall
        subtitle.Accessible.role: Accessible.StaticText
        subtitle.Accessible.name: subtitle.text
        subtitle.opacity: paused && !cancelled && !error ? 0.65 : 1

        Rectangle {
            SlotsLayout.position: SlotsLayout.Leading
            implicitWidth: units.dp(34)
            implicitHeight: units.dp(34)
            radius: units.dp(6)
            color: theme.dark ? "#3B3E44" : "#EEF1F5"

            Image {
                id: thumbimage
                
                asynchronous: true
                anchors.fill: parent
                anchors.margins: units.dp(2)
                fillMode: Image.PreserveAspectFit
                sourceSize.width: width
                sourceSize.height: height
            }
            
            Icon {
                anchors.centerIn: parent
                width: units.dp(18)
                height: units.dp(18)
                asynchronous: true
                name: simpleDownloadDelegate.icon || "file"
                color: theme.palette.normal.backgroundSecondaryText
                visible: thumbimage.status !== Image.Ready
            }
        }
        
        Icon {
            id: iconError

            implicitWidth: units.dp(20)
            implicitHeight: implicitWidth
            SlotsLayout.position: SlotsLayout.Last
            asynchronous: true
            name: "dialog-warning-symbolic"
            visible: error && !cancelled
            color: theme.palette.normal.negative
        }

        Row {
            SlotsLayout.position: SlotsLayout.Trailing
            height: units.dp(30)
            spacing: units.dp(4)
            visible: incomplete && !error

            AbstractButton {
                id: pauseResumeButton
                objectName: "simpleDownloadDelegate.pauseResumeButton"
                width: units.dp(30)
                height: units.dp(30)
                anchors.verticalCenter: parent.verticalCenter
                visible: incomplete && !error
                Accessible.role: Accessible.Button
                Accessible.name: paused ? i18n.tr("Resume %1").arg(title.text) : i18n.tr("Pause %1").arg(title.text)
                Accessible.ignored: !visible
                Accessible.onPressAction: simpleDownloadDelegate.triggerPauseResume()
                onClicked: simpleDownloadDelegate.triggerPauseResume()

                Icon {
                    name: paused ? "media-preview-start" : "media-preview-pause"
                    width: units.dp(16)
                    height: width
                    anchors.centerIn: parent
                    color: theme.palette.normal.backgroundText
                }
            }

            AbstractButton {
                id: cancelButton
                objectName: "simpleDownloadDelegate.cancelButton"
                width: units.dp(30)
                height: units.dp(30)
                anchors.verticalCenter: parent.verticalCenter
                visible: incomplete && !error
                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Cancel %1").arg(title.text)
                Accessible.ignored: !visible
                Accessible.onPressAction: simpleDownloadDelegate.triggerCancel()
                onClicked: simpleDownloadDelegate.triggerCancel()

                Icon {
                    name: "cancel"
                    width: units.dp(16)
                    height: width
                    anchors.centerIn: parent
                    color: theme.palette.normal.negative
                }
            }
        }
    }

    IndeterminateProgressBar {
        id: downloadProgressBar
        visible: simpleDownloadDelegate.incomplete && !simpleDownloadDelegate.error
        anchors {
            left: parent.left
            leftMargin: units.dp(54)
            right: parent.right
            rightMargin: units.dp(84)
            bottom: parent.bottom
            bottomMargin: units.dp(6)
        }
        height: units.dp(3)
        radius: units.dp(1.5)
        progress: simpleDownloadDelegate.progress
        indeterminateProgress: !simpleDownloadDelegate.download || simpleDownloadDelegate.download.totalBytes <= 0
        opacity: simpleDownloadDelegate.paused ? 0.45 : 1.0
    }
    
    leadingActions: deleteActionList
    trailingActions: trailingActionList

    ListItemActions {
        id: deleteActionList
        actions: [
            Action {
                objectName: "leadingAction.delete"
                iconName: "delete"
                enabled: !cancelled && (error || !incomplete)
                visible: enabled
                text: i18n.tr("Delete File")
                onTriggered: {
                   deleted()
                   remove()
                }
            },
            Action {
                objectName: "leadingAction.remove"
                iconName: "list-remove"
                enabled: cancelled || (!incomplete && !error)
                visible: enabled
                text: i18n.tr("Remove from List")
                onTriggered: {
                    remove()
                }
            },
            Action {
                objectName: "leadingAction.cancel"
                iconName: "cancel"
                text: i18n.tr("Cancel")
                enabled: incomplete && !error
                visible: enabled
                onTriggered: simpleDownloadDelegate.triggerCancel()
            }
        ]
    }
    
    ListItemActions {
        id: trailingActionList
        actions: [
            Action {
                objectName: "trailingAction.CopyLink"
                iconName: "edit-copy"
                enabled: download.url != "" ? true : false
                visible: enabled
                text: i18n.tr("Copy Download Link")
                onTriggered: {
                   Clipboard.push(linkMimeData)
                }
            }
        ]
    }
}
