/*
 * Copyright 2026 UBports Foundation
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

Dialog {
    id: desktopMediaDialog
    objectName: "desktopMediaDialog"
    title: i18n.tr("Share screen or window")
    text: i18n.tr("Select a screen or window to share with this website.")
    modal: true

    property var desktopMediaRequest: null
    property bool remoteMode: false
    property var remoteScreens: []
    property var remoteWindows: []
    property bool __decisionMade: false
    property bool __shown: false

    signal screenSelected(int screenIndex)
    signal windowSelected(int windowIndex)
    signal cancelled()

    function finishCancel() {
        if (__decisionMade) {
            return;
        }
        __decisionMade = true;
        if (remoteMode) {
            cancelled();
        } else if (desktopMediaRequest && typeof desktopMediaRequest.cancel === "function") {
            desktopMediaRequest.cancel();
        }
        PopupUtils.close(desktopMediaDialog);
    }

    onVisibleChanged: {
        if (visible) {
            __shown = true;
        } else if (__shown && !__decisionMade) {
            finishCancel();
        }
    }
    Component.onDestruction: {
        if (!__decisionMade) {
            __decisionMade = true;
            if (remoteMode) {
                cancelled();
            } else if (desktopMediaRequest && typeof desktopMediaRequest.cancel === "function") {
                desktopMediaRequest.cancel();
            }
        }
    }

    Label {
        visible: screensRepeater.count === 0 && windowsRepeater.count === 0
        text: i18n.tr("No screens or windows available to share.")
        wrapMode: Text.Wrap
        color: theme.palette.normal.backgroundSecondaryText
    }

    Label {
        visible: screensRepeater.count > 0
        text: i18n.tr("Screens")
        font.bold: true
        color: theme.palette.normal.baseText
    }

    Repeater {
        id: screensRepeater
        model: desktopMediaDialog.remoteMode
            ? desktopMediaDialog.remoteScreens
            : (desktopMediaRequest ? desktopMediaRequest.screensModel : null)
        delegate: Button {
            objectName: "desktopMediaDialog.screenButton." + index
            width: parent ? parent.width : units.gu(30)
            text: (desktopMediaDialog.remoteMode ? modelData : display) || i18n.tr("Screen %1").arg(index + 1)
            onClicked: {
                desktopMediaDialog.__decisionMade = true;
                if (desktopMediaDialog.remoteMode) {
                    desktopMediaDialog.screenSelected(index);
                } else {
                    desktopMediaRequest.selectScreen(desktopMediaRequest.screensModel.index(index, 0));
                }
                PopupUtils.close(desktopMediaDialog);
            }
        }
    }

    Label {
        visible: windowsRepeater.count > 0
        text: i18n.tr("Windows")
        font.bold: true
        color: theme.palette.normal.baseText
    }

    Repeater {
        id: windowsRepeater
        model: desktopMediaDialog.remoteMode
            ? desktopMediaDialog.remoteWindows
            : (desktopMediaRequest ? desktopMediaRequest.windowsModel : null)
        delegate: Button {
            objectName: "desktopMediaDialog.windowButton." + index
            width: parent ? parent.width : units.gu(30)
            text: (desktopMediaDialog.remoteMode ? modelData : display) || i18n.tr("Window %1").arg(index + 1)
            onClicked: {
                desktopMediaDialog.__decisionMade = true;
                if (desktopMediaDialog.remoteMode) {
                    desktopMediaDialog.windowSelected(index);
                } else {
                    desktopMediaRequest.selectWindow(desktopMediaRequest.windowsModel.index(index, 0));
                }
                PopupUtils.close(desktopMediaDialog);
            }
        }
    }

    Button {
        objectName: "desktopMediaDialog.cancelButton"
        text: i18n.tr("Cancel")
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: finishCancel()
        onClicked: finishCancel()
    }
}
