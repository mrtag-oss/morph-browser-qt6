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
import webbrowserapp.private 0.1

Dialog {
    id: searchEngineDialog
    objectName: "searchEngineDialog"

    contentWidth: searchEngineDialog.width > 0
                  ? Math.max(units.gu(34), Math.min(units.gu(54), searchEngineDialog.width - units.gu(4)))
                  : units.gu(48)

    property bool editMode: false
    property string targetFilename: ""
    property string initialName: ""
    property string initialUrlTemplate: ""
    property string initialSuggestionsUrlTemplate: ""
    property bool makeDefault: true
    property bool suggestedMode: false
    property string suggestedKey: ""
    property bool showValidationError: false

    readonly property string validationCode: validator.validateEngineInput(
        nameField.text,
        urlField.text,
        suggestionsField.text
    )
    readonly property string validationMessage: {
        switch (validationCode) {
        case "empty_name":
            return i18n.tr("Please enter a search engine name");
        case "invalid_url":
            return i18n.tr("Please enter a valid http:// or https:// search URL");
        case "missing_placeholder":
            return i18n.tr("Search URL must include {searchTerms} or %s");
        case "invalid_suggestions_url":
            return i18n.tr("Please enter a valid http:// or https:// suggestions URL");
        case "missing_suggestions_placeholder":
            return i18n.tr("Suggestions URL must include {searchTerms} or %s");
        default:
            return "";
        }
    }

    signal saved(string engineName, string urlTemplate, string suggestionsUrlTemplate, bool setAsDefault)
    signal dismissedSuggestion(string key)

    title: editMode ? i18n.tr("Edit search engine") : i18n.tr("Add search engine")

    Component.onCompleted: {
        nameField.text = initialName
        urlField.text = initialUrlTemplate
        suggestionsField.text = initialSuggestionsUrlTemplate
        makeDefaultCheckBox.checked = makeDefault
        nameField.cursorPosition = 0
        urlField.cursorPosition = 0
        suggestionsField.cursorPosition = 0
        Qt.callLater(function() {
            nameField.cursorPosition = 0
            urlField.cursorPosition = 0
            suggestionsField.cursorPosition = 0
            if (!suggestedMode && !editMode) {
                nameField.forceActiveFocus()
            }
        })
    }

    function dismissSuggestion() {
        dismissedSuggestion(suggestedKey)
        PopupUtils.close(searchEngineDialog)
    }

    function submitIfValid() {
        showValidationError = true
        if (validationCode === "") {
            saved(
                nameField.text.trim(),
                validator.normalizeTemplateUrl(urlField.text),
                validator.normalizeTemplateUrl(suggestionsField.text),
                editMode ? makeDefault : makeDefaultCheckBox.checked
            )
            PopupUtils.close(searchEngineDialog)
        }
    }

    SearchEngine {
        id: validator
    }

    Column {
        width: parent.width
        spacing: units.gu(0.6)

        Label {
            width: parent.width
            text: i18n.tr("Name")
            textSize: Label.Small
            font.weight: Font.DemiBold
            color: theme.palette.normal.foregroundText
        }

        TextField {
            id: nameField
            objectName: "searchEngineDialog.nameField"
            width: parent.width
            placeholderText: i18n.tr("e.g. Yandex, Kagi, MDN")
            inputMethodHints: Qt.ImhNoPredictiveText
            Accessible.name: i18n.tr("Search engine name")
            onTextChanged: searchEngineDialog.showValidationError = true
            onAccepted: urlField.forceActiveFocus()
        }

        // Extra bottom gap so Lomiri's floating TextCursor handle clears the next field label.
        Item {
            width: 1
            height: units.gu(0.6)
        }
    }

    Column {
        width: parent.width
        spacing: units.gu(0.6)

        Label {
            width: parent.width
            text: i18n.tr("Search URL")
            textSize: Label.Small
            font.weight: Font.DemiBold
            color: theme.palette.normal.foregroundText
        }

        TextField {
            id: urlField
            objectName: "searchEngineDialog.urlField"
            width: parent.width
            placeholderText: "https://example.com/search?q={searchTerms}"
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
            Accessible.name: i18n.tr("Search URL")
            onTextChanged: searchEngineDialog.showValidationError = true
            onAccepted: searchEngineDialog.submitIfValid()
        }

        Label {
            width: parent.width
            text: i18n.tr("Use {searchTerms} or %s for the search query")
            textSize: Label.XSmall
            wrapMode: Text.WordWrap
            color: theme.palette.normal.backgroundSecondaryText
        }

        Item {
            width: 1
            height: units.gu(0.4)
        }
    }

    Column {
        width: parent.width
        spacing: units.gu(0.6)

        Label {
            width: parent.width
            text: i18n.tr("Suggestions URL (optional)")
            textSize: Label.Small
            font.weight: Font.DemiBold
            color: theme.palette.normal.foregroundText
        }

        TextField {
            id: suggestionsField
            objectName: "searchEngineDialog.suggestionsField"
            width: parent.width
            placeholderText: "https://example.com/suggest?q={searchTerms}"
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
            Accessible.name: i18n.tr("Suggestions URL")
            onTextChanged: searchEngineDialog.showValidationError = true
            onAccepted: searchEngineDialog.submitIfValid()
        }
    }

    Row {
        width: parent.width
        spacing: units.gu(1)
        visible: !searchEngineDialog.editMode

        CheckBox {
            id: makeDefaultCheckBox
            objectName: "searchEngineDialog.makeDefaultCheckBox"
            anchors.verticalCenter: parent.verticalCenter
            checked: searchEngineDialog.makeDefault
            Accessible.role: Accessible.CheckBox
            Accessible.name: i18n.tr("Set as active search engine")
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - makeDefaultCheckBox.width - parent.spacing
            text: i18n.tr("Set as active search engine")
            wrapMode: Text.WordWrap
            color: theme.palette.normal.foregroundText

            MouseArea {
                anchors.fill: parent
                onClicked: makeDefaultCheckBox.checked = !makeDefaultCheckBox.checked
            }
        }
    }

    Label {
        id: errorLabel
        objectName: "searchEngineDialog.errorLabel"
        width: parent.width
        visible: searchEngineDialog.showValidationError && searchEngineDialog.validationMessage !== ""
        text: searchEngineDialog.validationMessage
        wrapMode: Text.WordWrap
        textSize: Label.Small
        color: theme.palette.normal.negative
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    Row {
        width: parent.width
        spacing: units.gu(1.5)

        Button {
            objectName: "searchEngineDialog.cancelButton"
            width: (parent.width - parent.spacing) / 2
            text: i18n.tr("Cancel")
            color: theme.palette.normal.base
            activeFocusOnPress: false
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.onPressAction: PopupUtils.close(searchEngineDialog)
            onClicked: PopupUtils.close(searchEngineDialog)
        }

        Button {
            id: saveButton
            objectName: "searchEngineDialog.saveButton"
            width: (parent.width - parent.spacing) / 2
            text: i18n.tr("Save")
            enabled: searchEngineDialog.validationCode === ""
            color: theme.palette.normal.positive
            activeFocusOnPress: false
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.onPressAction: searchEngineDialog.submitIfValid()
            onClicked: searchEngineDialog.submitIfValid()
        }
    }

    Button {
        id: dismissSuggestionButton
        objectName: "searchEngineDialog.dismissButton"
        visible: searchEngineDialog.suggestedMode
        height: visible ? implicitHeight : 0
        anchors {
            left: parent.left
            right: parent.right
        }
        text: i18n.tr("Don't suggest again")
        color: theme.palette.normal.background
        activeFocusOnPress: false
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.ignored: !visible
        Accessible.onPressAction: searchEngineDialog.dismissSuggestion()
        onClicked: searchEngineDialog.dismissSuggestion()
    }
}
