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
import Morph.Ui 1.0
import webbrowsercommon.private 0.1

Item {
    id: banner
    objectName: "autofillSaveBanner"

    property bool active: false
    property string actionType: "save"
    property string origin: ""
    property string host: ""
    property string existingId: ""
    property string pageTitle: ""
    property bool showPassword: false

    signal saved(string origin, string username)

    visible: active
    z: 510

    readonly property real sideMargin: units.dp(12)
    readonly property real maxCardWidth: units.dp(360)
    width: parent
           ? Math.max(units.dp(220), Math.min(maxCardWidth, parent.width - sideMargin * 2))
           : maxCardWidth
    height: cardRect.height

    function openPrompt(payload) {
        if (!payload || !payload.origin || !payload.password) {
            return;
        }
        actionType = payload.action || "save";
        origin = payload.origin || "";
        host = payload.host || AutofillStore.normalizeOriginString(origin);
        existingId = payload.existingId || "";
        pageTitle = payload.title || "";
        usernameInput.text = payload.username || "";
        passwordInput.text = payload.password || "";
        showPassword = false;
        active = true;
    }

    function dismiss() {
        active = false;
        showPassword = false;
        usernameInput.text = "";
        passwordInput.text = "";
        origin = "";
        host = "";
        existingId = "";
        pageTitle = "";
    }

    // Subtle elevation shadows behind the floating card
    Rectangle {
        anchors.fill: cardRect
        anchors.margins: -units.dp(2)
        anchors.topMargin: units.dp(2)
        anchors.bottomMargin: -units.dp(6)
        radius: cardRect.radius + units.dp(2)
        color: theme.dark ? "#55000000" : "#1A000000"
    }

    Rectangle {
        anchors.fill: cardRect
        anchors.margins: -units.dp(1)
        anchors.topMargin: units.dp(1)
        anchors.bottomMargin: -units.dp(3)
        radius: cardRect.radius + units.dp(1)
        color: theme.dark ? "#44000000" : "#14000000"
    }

    Rectangle {
        id: cardRect
        width: parent.width
        height: contentCol.implicitHeight + units.dp(28)
        radius: units.dp(10)
        color: theme.palette.normal.overlay
        border.width: units.dp(1)
        border.color: theme.dark ? "#4A4A4A" : "#D4D4D4"

        MouseArea {
            anchors.fill: parent
            onPressed: function(mouse) { mouse.accepted = true; }
        }

        Column {
            id: contentCol
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                margins: units.dp(14)
            }
            spacing: units.dp(10)

            // Header row: key badge + title/host + close icon
            Row {
                width: parent.width
                spacing: units.dp(10)

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: units.dp(32)
                    height: units.dp(32)
                    radius: units.dp(16)
                    color: theme.dark ? "#2A3E52" : "#E6F2FA"

                    Icon {
                        anchors.centerIn: parent
                        width: units.dp(17)
                        height: width
                        name: "key"
                        color: theme.palette.normal.focus
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, parent.width - units.dp(32) - units.dp(28) - parent.spacing * 2)
                    spacing: units.dp(1)

                    Label {
                        width: parent.width
                        text: banner.actionType === "update"
                              ? i18n.tr("Update password?")
                              : i18n.tr("Save password?")
                        textSize: Label.Medium
                        font.weight: Font.DemiBold
                        color: theme.palette.normal.overlayText
                        elide: Text.ElideRight
                    }

                    Label {
                        width: parent.width
                        text: banner.host
                        textSize: Label.XSmall
                        color: theme.palette.normal.overlaySecondaryText
                        elide: Text.ElideRight
                    }
                }

                AbstractButton {
                    objectName: "autofillSaveBanner.closeButton"
                    anchors.verticalCenter: parent.verticalCenter
                    width: units.dp(28)
                    height: units.dp(28)
                    defaultBackground: false
                    Accessible.role: Accessible.Button
                    Accessible.name: i18n.tr("Close")
                    onClicked: banner.dismiss()

                    Icon {
                        anchors.centerIn: parent
                        width: units.dp(15)
                        height: width
                        name: "close"
                        color: theme.palette.normal.overlaySecondaryText
                    }
                }
            }

            // Username field
            TextField {
                id: usernameInput
                objectName: "autofillSaveBanner.usernameInput"
                width: parent.width
                placeholderText: i18n.tr("Username")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            }

            // Password field + compact inline eye toggle button
            Row {
                width: parent.width
                spacing: units.dp(6)

                TextField {
                    id: passwordInput
                    objectName: "autofillSaveBanner.passwordInput"
                    width: Math.max(0, parent.width - toggleEyeBtn.width - parent.spacing)
                    placeholderText: i18n.tr("Password")
                    echoMode: banner.showPassword ? TextInput.Normal : TextInput.Password
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                }

                Button {
                    id: toggleEyeBtn
                    objectName: "autofillSaveBanner.togglePasswordButton"
                    anchors.verticalCenter: parent.verticalCenter
                    width: units.dp(36)
                    height: passwordInput.height
                    leftPadding: 0
                    rightPadding: 0
                    iconName: banner.showPassword ? "view-off" : "view-on"
                    Accessible.name: banner.showPassword ? i18n.tr("Hide") : i18n.tr("Show")
                    onClicked: banner.showPassword = !banner.showPassword
                }
            }

            // Compact action buttons row
            Row {
                width: parent.width
                spacing: units.dp(8)

                readonly property real btnW: Math.floor((width - spacing * 2) / 3)

                Button {
                    objectName: "autofillSaveBanner.saveButton"
                    width: parent.width - parent.btnW * 2 - parent.spacing * 2
                    leftPadding: units.dp(8)
                    rightPadding: units.dp(8)
                    text: banner.actionType === "update" ? i18n.tr("Update") : i18n.tr("Save")
                    color: theme.palette.normal.positive
                    enabled: passwordInput.text.length > 0 && banner.origin.length > 0
                    onClicked: {
                        var savedOrigin = banner.origin;
                        var savedUser = usernameInput.text.trim();
                        AutofillStore.saveCredential(savedOrigin, savedUser, passwordInput.text, banner.pageTitle);
                        banner.dismiss();
                        banner.saved(savedOrigin, savedUser);
                    }
                }

                Button {
                    objectName: "autofillSaveBanner.dismissButton"
                    width: parent.btnW
                    leftPadding: units.dp(6)
                    rightPadding: units.dp(6)
                    text: i18n.tr("Not now")
                    onClicked: banner.dismiss()
                }

                Button {
                    objectName: "autofillSaveBanner.neverButton"
                    width: parent.btnW
                    leftPadding: units.dp(6)
                    rightPadding: units.dp(6)
                    text: i18n.tr("Never")
                    onClicked: {
                        if (banner.origin.length > 0) {
                            AutofillStore.addNeverSaveOrigin(banner.origin);
                        }
                        banner.dismiss();
                    }
                }
            }
        }
    }
}
