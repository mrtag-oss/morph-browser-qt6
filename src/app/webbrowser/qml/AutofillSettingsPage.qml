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
import ".." as Common

Common.BrowserPage {
    id: autofillPage
    objectName: "autofillSettingsPage"

    property QtObject settingsObject
    property string searchQuery: ""
    property var credentialsList: []
    property var profilesList: []
    property var neverSaveList: []
    property var revealedSecrets: ({})
    property string statusNotice: ""

    title: i18n.tr("Passwords & autofill")
    onBack: autofillPage.destroy()

    function refreshLists() {
        credentialsList = AutofillStore.listCredentials(searchQuery, false);
        profilesList = AutofillStore.listProfiles();
        neverSaveList = AutofillStore.neverSaveOrigins;
    }

    function showNotice(msg) {
        statusNotice = msg || "";
        noticeTimer.restart();
    }

    function toggleReveal(credId) {
        var copy = Object.assign({}, revealedSecrets);
        if (copy[credId]) {
            delete copy[credId];
        } else {
            copy[credId] = AutofillStore.revealPassword(credId);
        }
        revealedSecrets = copy;
    }

    function openCredentialDialog(entry) {
        var isEdit = !!(entry && entry.id);
        var dlg = PopupUtils.open(credentialDialogComponent, autofillPage, {
            "editMode": isEdit,
            "entryId": isEdit ? entry.id : "",
            "initialOrigin": isEdit ? (entry.origin || "") : "",
            "initialUsername": isEdit ? (entry.username || "") : "",
            "initialPassword": isEdit ? AutofillStore.revealPassword(entry.id) : "",
            "initialTitle": isEdit ? (entry.title || "") : ""
        });
        dlg.saved.connect(function() {
            autofillPage.refreshLists();
            autofillPage.showNotice(isEdit ? i18n.tr("Password updated") : i18n.tr("Password saved"));
        });
    }

    function openProfileDialog(entry) {
        var isEdit = !!(entry && entry.id);
        var dlg = PopupUtils.open(profileDialogComponent, autofillPage, {
            "editMode": isEdit,
            "entryData": isEdit ? entry : ({})
        });
        dlg.saved.connect(function() {
            autofillPage.refreshLists();
            autofillPage.showNotice(i18n.tr("Autofill profile saved"));
        });
    }

    Component.onCompleted: {
        AutofillStore.syncNow();
        refreshLists();
    }

    Connections {
        target: AutofillStore
        function onVaultChanged() {
            autofillPage.refreshLists();
        }
    }

    Timer {
        id: noticeTimer
        interval: 2500
        repeat: false
        onTriggered: autofillPage.statusNotice = ""
    }

    Flickable {
        anchors.fill: parent
        contentHeight: mainCol.implicitHeight + units.gu(4)
        clip: true

        Column {
            id: mainCol
            width: parent.width

            ListItem {
                objectName: "autofillSettings.offerSavePasswords"
                height: offerSaveLayout.height + (divider.visible ? divider.height : 0)

                ListItemLayout {
                    id: offerSaveLayout
                    title.text: i18n.tr("Offer to save passwords")
                    subtitle.text: i18n.tr("Ask to save or update passwords when signing in to websites")
                    subtitle.wrapMode: Text.WordWrap
                    subtitle.maximumLineCount: 2

                    CheckBox {
                        id: offerSaveCheckbox
                        objectName: "autofillSettings.offerSavePasswordsCheckbox"
                        SlotsLayout.position: SlotsLayout.Trailing
                        onTriggered: if (settingsObject) settingsObject.offerSavePasswords = checked
                    }
                }

                Binding {
                    target: offerSaveCheckbox
                    property: "checked"
                    value: settingsObject ? settingsObject.offerSavePasswords : true
                }
            }

            ListItem {
                objectName: "autofillSettings.autofillPasswords"
                height: afPassLayout.height + (divider.visible ? divider.height : 0)

                ListItemLayout {
                    id: afPassLayout
                    title.text: i18n.tr("Autofill logins and passwords")
                    subtitle.text: i18n.tr("Show saved credential suggestions on matching sites")
                    subtitle.wrapMode: Text.WordWrap
                    subtitle.maximumLineCount: 2

                    CheckBox {
                        id: afPassCheckbox
                        objectName: "autofillSettings.autofillPasswordsCheckbox"
                        SlotsLayout.position: SlotsLayout.Trailing
                        onTriggered: if (settingsObject) settingsObject.autofillPasswordsEnabled = checked
                    }
                }

                Binding {
                    target: afPassCheckbox
                    property: "checked"
                    value: settingsObject ? settingsObject.autofillPasswordsEnabled : true
                }
            }

            ListItem {
                objectName: "autofillSettings.autofillForms"
                height: afFormsLayout.height + (divider.visible ? divider.height : 0)

                ListItemLayout {
                    id: afFormsLayout
                    title.text: i18n.tr("Autofill form data")
                    subtitle.text: i18n.tr("Suggest saved name, email, phone, and address in web forms")
                    subtitle.wrapMode: Text.WordWrap
                    subtitle.maximumLineCount: 2

                    CheckBox {
                        id: afFormsCheckbox
                        objectName: "autofillSettings.autofillFormsCheckbox"
                        SlotsLayout.position: SlotsLayout.Trailing
                        onTriggered: if (settingsObject) settingsObject.autofillFormsEnabled = checked
                    }
                }

                Binding {
                    target: afFormsCheckbox
                    property: "checked"
                    value: settingsObject ? settingsObject.autofillFormsEnabled : true
                }
            }

            ListItem {
                objectName: "autofillSettings.encryptionInfo"
                height: encLayout.height + (divider.visible ? divider.height : 0)

                ListItemLayout {
                    id: encLayout
                    title.text: i18n.tr("Vault encryption")
                    subtitle.text: AutofillStore.keyBackend === "secret-service"
                                   ? i18n.tr("ChaCha20-Poly1305 • System Keyring")
                                   : i18n.tr("ChaCha20-Poly1305 • Local protected key")
                }
            }

            // Saved passwords section header
            Item {
                width: parent.width
                height: units.gu(5.5)

                Label {
                    anchors {
                        left: parent.left
                        leftMargin: units.gu(2)
                        verticalCenter: parent.verticalCenter
                    }
                    text: i18n.tr("Saved passwords (%1)").arg(AutofillStore.credentialsCount)
                    textSize: Label.Small
                    font.weight: Font.DemiBold
                    color: theme.palette.normal.backgroundSecondaryText
                }

                Button {
                    objectName: "autofillSettings.addCredentialButton"
                    anchors {
                        right: parent.right
                        rightMargin: units.gu(2)
                        verticalCenter: parent.verticalCenter
                    }
                    text: i18n.tr("Add password")
                    color: theme.palette.normal.positive
                    onClicked: autofillPage.openCredentialDialog(null)
                }
            }

            Item {
                width: parent.width
                height: visible ? units.gu(5.5) : 0
                visible: AutofillStore.credentialsCount > 0 || autofillPage.searchQuery.length > 0

                TextField {
                    id: searchInput
                    objectName: "autofillSettings.searchField"
                    anchors {
                        left: parent.left
                        right: parent.right
                        leftMargin: units.gu(2)
                        rightMargin: units.gu(2)
                        verticalCenter: parent.verticalCenter
                    }
                    placeholderText: i18n.tr("Search saved sites or usernames…")
                    onTextChanged: {
                        autofillPage.searchQuery = text;
                        autofillPage.credentialsList = AutofillStore.listCredentials(text, false);
                    }
                }
            }

            ListItem {
                visible: autofillPage.credentialsList.length === 0
                ListItemLayout {
                    title.text: autofillPage.searchQuery.length > 0
                                ? i18n.tr("No matching passwords")
                                : i18n.tr("No saved passwords yet")
                    title.color: theme.palette.normal.backgroundSecondaryText
                }
            }

            Repeater {
                model: autofillPage.credentialsList

                delegate: ListItem {
                    id: credRow
                    objectName: "autofillSettings.credentialItem"
                    width: mainCol.width
                    height: credLayout.height + (divider.visible ? divider.height : 0)

                    readonly property var entry: modelData
                    readonly property string revealedPwd: (entry && autofillPage.revealedSecrets[entry.id])
                                                        ? autofillPage.revealedSecrets[entry.id]
                                                        : ""

                    ListItemLayout {
                        id: credLayout
                        title.text: credRow.entry ? (credRow.entry.host || credRow.entry.origin) : ""
                        subtitle.text: {
                            if (!credRow.entry) return "";
                            var userPart = (credRow.entry.username && credRow.entry.username.length > 0)
                                           ? credRow.entry.username
                                           : i18n.tr("(No username)");
                            var pwdPart = credRow.revealedPwd.length > 0 ? credRow.revealedPwd : "••••••••";
                            return userPart + " • " + pwdPart;
                        }
                        subtitle.elide: Text.ElideRight

                        Row {
                            SlotsLayout.position: SlotsLayout.Trailing
                            spacing: units.gu(0.5)
                            height: units.gu(4)

                            AbstractButton {
                                objectName: "autofillCredential.toggleReveal"
                                width: units.gu(4)
                                height: units.gu(4)
                                defaultBackground: false
                                Accessible.role: Accessible.Button
                                Accessible.name: credRow.revealedPwd.length > 0 ? i18n.tr("Hide") : i18n.tr("Show")
                                onClicked: if (credRow.entry) autofillPage.toggleReveal(credRow.entry.id)

                                Icon {
                                    anchors.centerIn: parent
                                    width: units.gu(2.1)
                                    height: width
                                    name: credRow.revealedPwd.length > 0 ? "view-off" : "view-on"
                                    color: theme.palette.normal.baseText
                                }
                            }

                            AbstractButton {
                                objectName: "autofillCredential.copyButton"
                                width: units.gu(4)
                                height: units.gu(4)
                                defaultBackground: false
                                Accessible.role: Accessible.Button
                                Accessible.name: i18n.tr("Copy password")
                                onClicked: {
                                    if (credRow.entry) {
                                        var sec = AutofillStore.revealPassword(credRow.entry.id);
                                        if (sec.length > 0) {
                                            AutofillStore.copySecretToClipboard(sec);
                                            autofillPage.showNotice(i18n.tr("Password copied"));
                                        }
                                    }
                                }

                                Icon {
                                    anchors.centerIn: parent
                                    width: units.gu(2.1)
                                    height: width
                                    name: "edit-copy"
                                    color: theme.palette.normal.baseText
                                }
                            }

                            AbstractButton {
                                objectName: "autofillCredential.editButton"
                                width: units.gu(4)
                                height: units.gu(4)
                                defaultBackground: false
                                Accessible.role: Accessible.Button
                                Accessible.name: i18n.tr("Edit")
                                onClicked: if (credRow.entry) autofillPage.openCredentialDialog(credRow.entry)

                                Icon {
                                    anchors.centerIn: parent
                                    width: units.gu(2.1)
                                    height: width
                                    name: "edit"
                                    color: theme.palette.normal.baseText
                                }
                            }

                            AbstractButton {
                                objectName: "autofillCredential.deleteButton"
                                width: units.gu(4)
                                height: units.gu(4)
                                defaultBackground: false
                                Accessible.role: Accessible.Button
                                Accessible.name: i18n.tr("Delete")
                                onClicked: {
                                    if (credRow.entry) {
                                        AutofillStore.removeCredential(credRow.entry.id);
                                    }
                                }

                                Icon {
                                    anchors.centerIn: parent
                                    width: units.gu(2.1)
                                    height: width
                                    name: "delete"
                                    color: theme.palette.normal.negative
                                }
                            }
                        }
                    }
                }
            }

            // Form autofill profiles section
            Item {
                width: parent.width
                height: units.gu(5.5)

                Label {
                    anchors {
                        left: parent.left
                        leftMargin: units.gu(2)
                        verticalCenter: parent.verticalCenter
                    }
                    text: i18n.tr("Form autofill profiles (%1)").arg(AutofillStore.profilesCount)
                    textSize: Label.Small
                    font.weight: Font.DemiBold
                    color: theme.palette.normal.backgroundSecondaryText
                }

                Button {
                    objectName: "autofillSettings.addProfileButton"
                    anchors {
                        right: parent.right
                        rightMargin: units.gu(2)
                        verticalCenter: parent.verticalCenter
                    }
                    text: i18n.tr("Add profile")
                    color: theme.palette.normal.positive
                    onClicked: autofillPage.openProfileDialog(null)
                }
            }

            ListItem {
                visible: autofillPage.profilesList.length === 0
                ListItemLayout {
                    title.text: i18n.tr("No form autofill profiles yet")
                    title.color: theme.palette.normal.backgroundSecondaryText
                }
            }

            Repeater {
                model: autofillPage.profilesList

                delegate: ListItem {
                    id: profRow
                    objectName: "autofillSettings.profileItem"
                    width: mainCol.width
                    height: profLayout.height + (divider.visible ? divider.height : 0)

                    readonly property var entry: modelData

                    ListItemLayout {
                        id: profLayout
                        title.text: profRow.entry ? (profRow.entry.label || profRow.entry.fullName || profRow.entry.email) : ""
                        subtitle.text: profRow.entry ? (profRow.entry.summary || "") : ""
                        subtitle.elide: Text.ElideRight

                        Row {
                            SlotsLayout.position: SlotsLayout.Trailing
                            spacing: units.gu(0.5)
                            height: units.gu(4)

                            AbstractButton {
                                objectName: "autofillProfile.editButton"
                                width: units.gu(4)
                                height: units.gu(4)
                                defaultBackground: false
                                Accessible.role: Accessible.Button
                                Accessible.name: i18n.tr("Edit")
                                onClicked: if (profRow.entry) autofillPage.openProfileDialog(profRow.entry)

                                Icon {
                                    anchors.centerIn: parent
                                    width: units.gu(2.1)
                                    height: width
                                    name: "edit"
                                    color: theme.palette.normal.baseText
                                }
                            }

                            AbstractButton {
                                objectName: "autofillProfile.deleteButton"
                                width: units.gu(4)
                                height: units.gu(4)
                                defaultBackground: false
                                Accessible.role: Accessible.Button
                                Accessible.name: i18n.tr("Delete")
                                onClicked: if (profRow.entry) AutofillStore.removeProfile(profRow.entry.id)

                                Icon {
                                    anchors.centerIn: parent
                                    width: units.gu(2.1)
                                    height: width
                                    name: "delete"
                                    color: theme.palette.normal.negative
                                }
                            }
                        }
                    }
                }
            }

            // Never-saved sites section
            Item {
                width: parent.width
                height: visible ? units.gu(4.5) : 0
                visible: autofillPage.neverSaveList.length > 0

                Label {
                    anchors {
                        left: parent.left
                        leftMargin: units.gu(2)
                        verticalCenter: parent.verticalCenter
                    }
                    text: i18n.tr("Never-saved sites")
                    textSize: Label.Small
                    font.weight: Font.DemiBold
                    color: theme.palette.normal.backgroundSecondaryText
                }
            }

            Repeater {
                model: autofillPage.neverSaveList

                delegate: ListItem {
                    objectName: "autofillSettings.neverSaveItem"
                    width: mainCol.width
                    readonly property string originStr: modelData

                    ListItemLayout {
                        title.text: originStr

                        AbstractButton {
                            objectName: "autofillNeverSave.removeButton"
                            SlotsLayout.position: SlotsLayout.Trailing
                            width: units.gu(4)
                            height: units.gu(4)
                            defaultBackground: false
                            Accessible.role: Accessible.Button
                            Accessible.name: i18n.tr("Remove")
                            onClicked: AutofillStore.removeNeverSaveOrigin(originStr)

                            Icon {
                                anchors.centerIn: parent
                                width: units.gu(2.1)
                                height: width
                                name: "delete"
                                color: theme.palette.normal.negative
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        visible: autofillPage.statusNotice.length > 0
        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: parent.bottom
            bottomMargin: units.gu(2)
        }
        width: noticeLbl.implicitWidth + units.gu(4)
        height: noticeLbl.implicitHeight + units.gu(1.6)
        radius: units.dp(8)
        color: theme.dark ? "#2E3440" : "#1E293B"
        z: 100

        Label {
            id: noticeLbl
            anchors.centerIn: parent
            text: autofillPage.statusNotice
            textSize: Label.Small
            color: "#FFFFFF"
        }
    }

    Component {
        id: credentialDialogComponent

        Dialog {
            id: credDlg
            objectName: "autofillCredentialDialog"

            property bool editMode: false
            property string entryId: ""
            property string initialOrigin: ""
            property string initialUsername: ""
            property string initialPassword: ""
            property string initialTitle: ""
            property bool showPwd: false
            property string errorText: ""

            signal saved()

            title: editMode ? i18n.tr("Edit saved password") : i18n.tr("Add saved password")

            Component.onCompleted: {
                originField.text = initialOrigin;
                userField.text = initialUsername;
                pwdField.text = initialPassword;
            }

            TextField {
                id: originField
                objectName: "autofillCredentialDialog.originField"
                width: parent.width
                placeholderText: i18n.tr("Website URL (e.g. https://example.com)")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
            }

            TextField {
                id: userField
                objectName: "autofillCredentialDialog.usernameField"
                width: parent.width
                placeholderText: i18n.tr("Username or email")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            }

            Row {
                width: parent.width
                spacing: units.gu(0.8)

                TextField {
                    id: pwdField
                    objectName: "autofillCredentialDialog.passwordField"
                    width: parent.width - dlgTogglePwd.width - parent.spacing
                    placeholderText: i18n.tr("Password")
                    echoMode: credDlg.showPwd ? TextInput.Normal : TextInput.Password
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                }

                Button {
                    id: dlgTogglePwd
                    anchors.verticalCenter: parent.verticalCenter
                    width: units.gu(8)
                    text: credDlg.showPwd ? i18n.tr("Hide") : i18n.tr("Show")
                    onClicked: credDlg.showPwd = !credDlg.showPwd
                }
            }

            Label {
                visible: credDlg.errorText.length > 0
                width: parent.width
                text: credDlg.errorText
                textSize: Label.Small
                color: theme.palette.normal.negative
                wrapMode: Text.WordWrap
            }

            Row {
                width: parent.width
                spacing: units.gu(1.5)

                Button {
                    objectName: "autofillCredentialDialog.cancelButton"
                    width: (parent.width - parent.spacing) / 2
                    text: i18n.tr("Cancel")
                    onClicked: PopupUtils.close(credDlg)
                }

                Button {
                    objectName: "autofillCredentialDialog.saveButton"
                    width: (parent.width - parent.spacing) / 2
                    text: i18n.tr("Save")
                    color: theme.palette.normal.positive
                    onClicked: {
                        var normOrigin = AutofillStore.normalizeOriginString(originField.text);
                        if (!normOrigin || normOrigin.length === 0) {
                            credDlg.errorText = i18n.tr("Enter a valid http:// or https:// website address.");
                            return;
                        }
                        if (pwdField.text.length === 0) {
                            credDlg.errorText = i18n.tr("Password cannot be empty.");
                            return;
                        }
                        var ok = false;
                        if (credDlg.editMode && credDlg.entryId.length > 0) {
                            ok = AutofillStore.updateCredential(credDlg.entryId, normOrigin, userField.text.trim(), pwdField.text, credDlg.initialTitle);
                        } else {
                            ok = AutofillStore.saveCredential(normOrigin, userField.text.trim(), pwdField.text, "").length > 0;
                        }
                        if (ok) {
                            credDlg.saved();
                            PopupUtils.close(credDlg);
                        } else {
                            credDlg.errorText = i18n.tr("Could not save password.");
                        }
                    }
                }
            }
        }
    }

    Component {
        id: profileDialogComponent

        Dialog {
            id: profDlg
            objectName: "autofillProfileDialog"

            property bool editMode: false
            property var entryData: ({})
            property string errorText: ""

            signal saved()

            title: editMode ? i18n.tr("Edit autofill profile") : i18n.tr("Add autofill profile")

            Component.onCompleted: {
                var d = entryData || ({});
                labelField.text = d.label || "";
                fullNameField.text = d.fullName || "";
                emailField.text = d.email || "";
                phoneField.text = d.phone || "";
                orgField.text = d.organization || "";
                streetField.text = d.streetAddress || "";
                cityField.text = d.city || "";
                postalField.text = d.postalCode || "";
                countryField.text = d.country || "";
            }

            TextField {
                id: labelField
                objectName: "autofillProfileDialog.labelField"
                width: parent.width
                placeholderText: i18n.tr("Profile label (e.g. Personal, Work)")
            }
            TextField {
                id: fullNameField
                objectName: "autofillProfileDialog.fullNameField"
                width: parent.width
                placeholderText: i18n.tr("Full name")
            }
            TextField {
                id: emailField
                objectName: "autofillProfileDialog.emailField"
                width: parent.width
                placeholderText: i18n.tr("Email")
                inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
            }
            TextField {
                id: phoneField
                objectName: "autofillProfileDialog.phoneField"
                width: parent.width
                placeholderText: i18n.tr("Phone")
                inputMethodHints: Qt.ImhDialableCharactersOnly
            }
            TextField {
                id: orgField
                objectName: "autofillProfileDialog.organizationField"
                width: parent.width
                placeholderText: i18n.tr("Organization")
            }
            TextField {
                id: streetField
                objectName: "autofillProfileDialog.streetAddressField"
                width: parent.width
                placeholderText: i18n.tr("Street address")
            }
            Row {
                width: parent.width
                spacing: units.gu(1)
                TextField {
                    id: cityField
                    objectName: "autofillProfileDialog.cityField"
                    width: (parent.width - parent.spacing) * 0.6
                    placeholderText: i18n.tr("City")
                }
                TextField {
                    id: postalField
                    objectName: "autofillProfileDialog.postalCodeField"
                    width: (parent.width - parent.spacing) * 0.4
                    placeholderText: i18n.tr("Postal code")
                }
            }
            TextField {
                id: countryField
                objectName: "autofillProfileDialog.countryField"
                width: parent.width
                placeholderText: i18n.tr("Country")
            }

            Label {
                visible: profDlg.errorText.length > 0
                width: parent.width
                text: profDlg.errorText
                textSize: Label.Small
                color: theme.palette.normal.negative
                wrapMode: Text.WordWrap
            }

            Row {
                width: parent.width
                spacing: units.gu(1.5)

                Button {
                    objectName: "autofillProfileDialog.cancelButton"
                    width: (parent.width - parent.spacing) / 2
                    text: i18n.tr("Cancel")
                    onClicked: PopupUtils.close(profDlg)
                }

                Button {
                    objectName: "autofillProfileDialog.saveButton"
                    width: (parent.width - parent.spacing) / 2
                    text: i18n.tr("Save")
                    color: theme.palette.normal.positive
                    onClicked: {
                        var payload = {
                            "id": (profDlg.editMode && profDlg.entryData && profDlg.entryData.id) ? profDlg.entryData.id : "",
                            "label": labelField.text.trim(),
                            "fullName": fullNameField.text.trim(),
                            "email": emailField.text.trim(),
                            "phone": phoneField.text.trim(),
                            "organization": orgField.text.trim(),
                            "streetAddress": streetField.text.trim(),
                            "city": cityField.text.trim(),
                            "postalCode": postalField.text.trim(),
                            "country": countryField.text.trim()
                        };
                        var savedId = AutofillStore.saveProfile(payload);
                        if (savedId && savedId.length > 0) {
                            profDlg.saved();
                            PopupUtils.close(profDlg);
                        } else {
                            profDlg.errorText = i18n.tr("Fill in at least one field.");
                        }
                    }
                }
            }
        }
    }
}
