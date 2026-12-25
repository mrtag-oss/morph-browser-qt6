/*
 * Copyright 2014-2017 Canonical Ltd.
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
import QtQuick.Layouts
import "FileUtils.js" as FileUtils

ListItem {
    id: downloadDelegate
    property string icon
    property alias image: thumbimage.source
    property alias title: title.text
    property alias url: url.text
    property string errorMessage
    property bool incomplete: download ? !download.isFinished : true
    property string downloadId
    property var download
    readonly property int progress: (download && download.totalBytes > 0) ? Math.round(100 * (download.receivedBytes / download.totalBytes)) : -1
    property real speed: 0
    property bool paused: download ? download.isPaused : false
    property bool activeRemote: false
    property alias incognito: incognitoIcon.visible

    function triggerPauseResume() {
        if (!download || !incomplete || error.visible) {
            return
        }
        if (paused) {
            download.resume()
        } else {
            download.pause()
        }
    }

    function triggerCancel() {
        if (!incomplete || error.visible || (!download && !activeRemote)) {
            return
        }
        if (download && !download.isFinished) {
            download.cancel()
        }
        cancelled()
    }

    Accessible.role: Accessible.ListItem
    Accessible.name: title.text
                     + (errorMessage
                        ? " (" + errorMessage + ")"
                        : ((incomplete && !download && !activeRemote)
                           ? " (" + i18n.tr("Download failed") + ")"
                           : (incomplete && activeRemote
                              ? " (" + (paused ? i18n.tr("Paused") : i18n.tr("Downloading in another window")) + ")"
                              : "")))

    divider.visible: false
    swipeEnabled: !incomplete || error

    signal removed()
    signal cancelled()

    height: visible ? layout.height : 0
    
    Timer {
        id: speedTimer

        property real prevBytes: 0

        interval: 1000
        running: download && !paused? true : false
        repeat: true
        onTriggered: {
            if (download) {
                speed = download.receivedBytes - prevBytes
                prevBytes = download.receivedBytes
            }
        }
    }
    
    MimeData {
        id: linkMimeData
        
        text: model ? model.url : ""
    }

    SlotsLayout {
        id: layout

        ColumnLayout {
            SlotsLayout.position: SlotsLayout.Leading
            spacing: units.gu(1)

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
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
                    asynchronous: true
                    anchors.centerIn: parent
                    width: units.dp(18)
                    height: units.dp(18)
                    name: downloadDelegate.icon || "file"
                    color: theme.palette.normal.backgroundSecondaryText
                    visible: thumbimage.status !== Image.Ready
                }
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                visible: !progressBar.indeterminateProgress && incomplete
                horizontalAlignment: Text.AlignHCenter
                // TRANSLATORS: %1 is the percentage of the download completed so far
                text: i18n.tr("%1%").arg(progressBar.progress)
                opacity: paused ? 0.5 : 1
            }
        }

        mainSlot: Column {
            Label {
                id: title
                textSize: Label.Small
                color: theme.palette.normal.overlayText
                elide: Text.ElideRight
                anchors {
                    left: parent.left
                    right: parent.right
                }
            }

            Label {
                id: url
                textSize: Label.Small
                color: theme.palette.normal.overlayText
                elide: Text.ElideRight
                anchors {
                    left: parent.left
                    right: parent.right
                }
            }

            Item {
                height: error.visible ? units.gu(1) : units.gu(2)
                anchors {
                    left: parent.left
                    right: parent.right
                }
                visible: incomplete
            }

            Item {
                id: error
                visible: (incomplete && (download === undefined) && !activeRemote) || errorMessage
                height: units.gu(3)
                anchors {
                    left: parent.left
                    right: parent.right
                }

                Icon {
                    id: errorIcon
                    width: units.gu(2)
                    height: units.gu(2)
                    anchors.verticalCenter: parent.verticalCenter
                    name: "dialog-warning-symbolic"
                    color: theme.palette.normal.negative
                }

                Label {
                    anchors {
                        left: errorIcon.right
                        leftMargin: units.gu(1)
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                    }
                    textSize: Label.Small
                    color: theme.palette.normal.negative
                    text: errorMessage ||
                          ((incomplete && download === undefined && !activeRemote) ? i18n.tr("Download failed") : "")
                    elide: Text.ElideRight
                }
            }

            ColumnLayout {
                visible: incomplete && !error.visible
                anchors {
                    left: parent.left
                    right: parent.right
                }

                IndeterminateProgressBar {
                    id: progressBar
                    Layout.fillWidth: true
                    implicitHeight: units.gu(0.5)
                    progress: downloadDelegate.progress
                    // Work around UDM bug #1450144
                    indeterminateProgress: progress < 0 || progress > 100
                    opacity: paused ? 0.5 : 1
                }

                RowLayout {
                    Layout.fillWidth: true
                    implicitHeight: units.gu(4)

                    Label {
                        horizontalAlignment: Text.AlignHCenter
                        textSize: Label.Small
                        text: download ? FileUtils.formatBytes(download.receivedBytes) + " / " + FileUtils.formatBytes(download.totalBytes) : (paused ? i18n.tr("Paused") : i18n.tr("Downloading in another window"))
                        opacity: paused ? 0.5 : 1
                    }

                    Label {
                        visible: !!download
                        horizontalAlignment: Text.AlignHCenter
                        textSize: Label.Small
                        // TRANSLATORS: %1 is the number of bytes i.e. 2bytes, 5KB, 1MB
                        text: "(" + i18n.tr("%1/s").arg(FileUtils.formatBytes(downloadDelegate.speed)) + ")"
                        opacity: paused ? 0.5 : 1
                    }
                }
            }
        }
        Row {
            SlotsLayout.position: SlotsLayout.Trailing
            height: units.gu(4)
            spacing: units.gu(0.5)
            visible: incomplete && !error.visible && (!!download || activeRemote)

            AbstractButton {
                id: pauseResumeButton
                objectName: "downloadDelegate.pauseResumeButton"
                width: units.gu(4)
                height: units.gu(4)
                anchors.verticalCenter: parent.verticalCenter
                visible: incomplete && !error.visible && !!download
                Accessible.role: Accessible.Button
                Accessible.name: paused ? i18n.tr("Resume %1").arg(title.text) : i18n.tr("Pause %1").arg(title.text)
                Accessible.ignored: !visible
                Accessible.onPressAction: downloadDelegate.triggerPauseResume()
                onClicked: downloadDelegate.triggerPauseResume()

                Icon {
                    name: paused ? "media-preview-start" : "media-preview-pause"
                    width: units.gu(2.5)
                    height: width
                    anchors.centerIn: parent
                    color: theme.palette.normal.overlayText
                }
            }

            AbstractButton {
                id: cancelButton
                objectName: "downloadDelegate.cancelButton"
                width: units.gu(4)
                height: units.gu(4)
                anchors.verticalCenter: parent.verticalCenter
                visible: incomplete && !error.visible && (!!download || activeRemote)
                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Cancel %1").arg(title.text)
                Accessible.ignored: !visible
                Accessible.onPressAction: downloadDelegate.triggerCancel()
                onClicked: downloadDelegate.triggerCancel()

                Icon {
                    name: "cancel"
                    width: units.gu(2.5)
                    height: width
                    anchors.centerIn: parent
                    color: theme.palette.normal.negative
                }
            }
        }
    }

    Icon {
        id: incognitoIcon
        anchors {
            right: parent.right
            rightMargin: units.gu(2)
            bottom: parent.bottom
            bottomMargin: units.gu(1)
        }
        width: units.gu(2)
        height: units.gu(2)
        asynchronous: true
        name: "private-browsing"
    }

    leadingActions: deleteActionList
    trailingActions: trailingActionList

    ListItemActions {
        id: deleteActionList
        actions: [
            Action {
                objectName: "leadingAction.delete"
                iconName: "delete"
                enabled: error.visible || !incomplete
                visible: enabled
                text: i18n.tr("Delete File")
                onTriggered: {
                   removed()
                }
            },
            Action {
                objectName: "leadingAction.remove"
                iconName: "list-remove"
                enabled: !incomplete && !error.visible
                visible: enabled
                text: i18n.tr("Remove from History")
                onTriggered: {
                   removed()
                }
            },
            Action {
                objectName: "leadingAction.cancel"
                iconName: "cancel"
                enabled: incomplete && !error.visible && (!!download || activeRemote)
                visible: enabled
                text: i18n.tr("Cancel")
                onTriggered: downloadDelegate.triggerCancel()
            }
        ]
    }

    ListItemActions {
        id: trailingActionList
        actions: [
            Action {
                objectName: "trailingAction.CopyLink"
                iconName: "edit-copy"
                enabled: model.url != "" ? true : false
                visible: enabled
                text: i18n.tr("Copy Download Link")
                onTriggered: {
                   Clipboard.push(linkMimeData)
                }
            }
        ]
    }
}
