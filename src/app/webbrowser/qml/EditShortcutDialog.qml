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
import QtQuick.Layouts
import Morph.Ui 1.0
import webbrowserapp.private 0.1
import webbrowsercommon.private 0.1
import ".." as Common

Common.ModalDialog {
    id: dialog
    objectName: "editShortcutDialog"
    title: editMode ? i18n.tr("Edit shortcut") : i18n.tr("Add shortcut")
    contentWidth: units.gu(44)

    property bool editMode: false
    property string shortcutId: ""
    property string initialTitle: ""
    property string initialUrl: ""
    property url initialIcon: ""
    property string errorMessage: ""

    signal saved(string id, string title, url url)
    signal cancelled()

    function normalizeInputUrl(raw) {
        var trimmed = (raw || "").trim();
        if (trimmed.length === 0) {
            return "";
        }
        if (typeof BrowserUtils !== "undefined" && BrowserUtils) {
            return BrowserUtils.normalizeShortcutUrl(trimmed);
        }
        if (trimmed.indexOf("://") === -1) {
            var lower = trimmed.toLowerCase();
            if (lower === "localhost" || lower.indexOf("localhost:") === 0 || lower.indexOf("127.0.0.1") === 0) {
                return "http://" + trimmed;
            }
            return "https://" + trimmed;
        }
        return trimmed;
    }

    function submit() {
        errorMessage = "";
        var normalized = normalizeInputUrl(urlField.text);
        if (!normalized || normalized.length === 0) {
            errorMessage = i18n.tr("Enter a valid web address");
            urlField.forceActiveFocus();
            return;
        }
        var cleanTitle = nameField.text.trim();
        var resultId = "";
        if (editMode && shortcutId.length > 0) {
            var ok = SiteShortcutsModel.update(shortcutId, normalized, cleanTitle, "");
            if (!ok) {
                errorMessage = i18n.tr("Unable to save shortcut");
                return;
            }
            resultId = shortcutId;
        } else {
            resultId = SiteShortcutsModel.add(normalized, cleanTitle, initialIcon);
            if (!resultId || resultId.length === 0) {
                errorMessage = i18n.tr("Unable to add shortcut");
                return;
            }
        }
        saved(resultId, cleanTitle, normalized);
        PopupUtils.close(dialog);
    }

    Component.onCompleted: {
        nameField.text = initialTitle || "";
        urlField.text = initialUrl || "";
        if (editMode) {
            nameField.forceActiveFocus();
            nameField.selectAll();
        } else {
            urlField.forceActiveFocus();
        }
    }

    Keys.onEscapePressed: {
        cancelled();
        PopupUtils.close(dialog);
    }

    Label {
        width: parent.width
        text: i18n.tr("Name")
        textSize: Label.Small
        color: theme.palette.normal.backgroundSecondaryText
    }

    TextField {
        id: nameField
        objectName: "editShortcut.nameField"
        width: parent.width
        placeholderText: i18n.tr("Optional display name")
        inputMethodHints: Qt.ImhNoPredictiveText
        onAccepted: urlField.forceActiveFocus()
    }

    Label {
        width: parent.width
        text: i18n.tr("URL")
        textSize: Label.Small
        color: theme.palette.normal.backgroundSecondaryText
    }

    TextField {
        id: urlField
        objectName: "editShortcut.urlField"
        width: parent.width
        placeholderText: "https://example.com"
        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        onTextChanged: dialog.errorMessage = ""
        onAccepted: dialog.submit()
    }

    Label {
        width: parent.width
        visible: dialog.errorMessage.length > 0
        text: dialog.errorMessage
        textSize: Label.Small
        wrapMode: Text.WordWrap
        color: theme.palette.normal.negative
    }

    RowLayout {
        width: parent.width
        spacing: units.gu(1)

        Button {
            objectName: "editShortcut.cancelButton"
            Layout.fillWidth: true
            text: i18n.tr("Cancel")
            onClicked: {
                dialog.cancelled();
                PopupUtils.close(dialog);
            }
        }

        Button {
            objectName: "editShortcut.saveButton"
            Layout.fillWidth: true
            text: dialog.editMode ? i18n.tr("Save") : i18n.tr("Add")
            color: theme.palette.normal.positive
            enabled: urlField.text.trim().length > 0
            onClicked: dialog.submit()
        }
    }
}
