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
import QtWebEngine
import Morph.Ui 1.0

Dialog {
    id: mediaDialog
    objectName: "mediaAccessDialog"
    property url origin
    property int feature: WebEnginePermission.PermissionType.MediaAudioVideoCapture
    property bool __decisionMade: false
    property bool __shown: false
    modal: true

    signal accept()
    signal reject()

    function resolveAccept() {
        if (__decisionMade) {
            return;
        }
        __decisionMade = true;
        accept();
        PopupUtils.close(mediaDialog);
    }

    function resolveReject() {
        if (__decisionMade) {
            return;
        }
        __decisionMade = true;
        reject();
        PopupUtils.close(mediaDialog);
    }

    function permissionQuestion() {
        switch (feature) {
            case WebEnginePermission.PermissionType.MediaAudioVideoCapture:
                return i18n.tr("Allow this domain to access your camera and microphone?");
            case WebEnginePermission.PermissionType.MediaVideoCapture:
                return i18n.tr("Allow this domain to access your camera?");
            case WebEnginePermission.PermissionType.MediaAudioCapture:
                return i18n.tr("Allow this domain to access your microphone?");
            case WebEnginePermission.PermissionType.Notifications:
                return i18n.tr("Allow this domain to send notifications?");
            case WebEnginePermission.PermissionType.ClipboardReadWrite:
                return i18n.tr("Allow this domain to read from the clipboard?");
            case WebEnginePermission.PermissionType.LocalFontsAccess:
                return i18n.tr("Allow this domain to access your local fonts?");
            case WebEnginePermission.PermissionType.DesktopVideoCapture:
            case WebEnginePermission.PermissionType.DesktopAudioVideoCapture:
                return i18n.tr("Allow this domain to share your screen?");
            case WebEnginePermission.PermissionType.MouseLock:
                return i18n.tr("Allow this domain to capture your mouse pointer?");
            default:
                return i18n.tr("Allow this domain to access requested features?");
        }
    }

    onVisibleChanged: {
        if (visible) {
            __shown = true;
        } else if (__shown && !__decisionMade) {
            resolveReject();
        }
    }

    Component.onDestruction: {
        if (!__decisionMade) {
            __decisionMade = true;
            reject();
        }
    }

    Label {
        elide: Text.ElideRight
        textSize: Label.Large
        color: theme.palette.normal.overlayText
        text: i18n.tr("Permission")
    }

    Label {
        color: theme.palette.normal.baseText
        wrapMode: Text.Wrap
        text: mediaDialog.permissionQuestion()
    }

    Label {
        color: theme.palette.normal.baseText
        wrapMode: Text.Wrap
        text: origin
    }

    Item {
        height: units.gu(2)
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

    Row {
        height: units.gu(4)
        spacing: units.gu(2)
        layoutDirection: Qt.RightToLeft

        Button {
            objectName: "mediaAccessDialog.allowButton"
            text: i18n.tr("Yes")
            color: theme.palette.normal.positive
            width: units.gu(10)
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.onPressAction: mediaDialog.resolveAccept()
            onClicked: mediaDialog.resolveAccept()
        }

        Button {
            objectName: "mediaAccessDialog.denyButton"
            text: i18n.tr("No")
            width: units.gu(10)
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.onPressAction: mediaDialog.resolveReject()
            onClicked: mediaDialog.resolveReject()
        }
    }

    // adjust default dialog visuals to custom design requirements
    // (should not be needed when updated dialog implementation lands in UITK)
    Binding {
        target: __foreground
        property: "margins"
        value: units.gu(2)
    }
}
