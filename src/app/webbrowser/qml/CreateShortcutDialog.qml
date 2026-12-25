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
    objectName: "createShortcutDialog"
    title: i18n.tr("Create shortcut")
    contentWidth: units.gu(48)

    property url pageUrl: ""
    property string initialTitle: ""
    property url iconUrl: ""
    property bool allowNewTabOption: true
    property bool defaultAddToSystem: true
    property bool defaultAddToNewTab: true
    property bool defaultOpenAsWindow: false
    property string errorMessage: ""

    readonly property bool desktopDirAvailable: typeof BrowserUtils !== "undefined"
                                                && BrowserUtils
                                                && BrowserUtils.hasDesktopDirectory()
    readonly property bool alreadyOnNewTab: typeof SiteShortcutsModel !== "undefined"
                                            && SiteShortcutsModel
                                            && pageUrl.toString().length > 0
                                            && SiteShortcutsModel.containsUrl(pageUrl)
    readonly property bool canCreate: nameField.text.trim().length > 0
                                      && pageUrl.toString().trim().length > 0
                                      && (systemCheckBox.checked
                                          || (allowNewTabOption && newTabCheckBox.checked))

    signal shortcutCreated(string summaryMessage)
    signal cancelled()

    function suggestedTitle() {
        var t = (initialTitle || "").trim();
        if (t.length > 0) {
            return t;
        }
        var host = UrlUtils.extractHost(pageUrl);
        if (host && host.length > 0) {
            return host.indexOf("www.") === 0 ? host.substring(4) : host;
        }
        return pageUrl.toString();
    }

    function accentColorForUrl(u) {
        var palette = ["#0D7499", "#2563EB", "#4F46E5", "#059669", "#D97706", "#DC2626", "#9333EA", "#334155"];
        var s = (UrlUtils.extractHost(u) || u.toString() || "w").toLowerCase();
        var hash = 0;
        for (var i = 0; i < s.length; ++i) {
            hash = ((hash << 5) - hash + s.charCodeAt(i)) | 0;
        }
        return palette[Math.abs(hash) % palette.length];
    }

    function monogramLetter() {
        var src = (nameField.text || suggestedTitle() || "W").trim();
        for (var i = 0; i < src.length; ++i) {
            var ch = src.charAt(i);
            if (/[A-Za-z0-9А-Яа-яЁё]/.test(ch)) {
                return ch.toUpperCase();
            }
        }
        return "W";
    }

    function submit() {
        if (!canCreate) {
            return;
        }
        errorMessage = "";
        var cleanTitle = nameField.text.trim();
        var createdSystem = false;
        var createdNewTab = false;
        var resolvedIconUrl = iconUrl;

        if (systemCheckBox.checked) {
            if (typeof BrowserUtils === "undefined" || !BrowserUtils) {
                errorMessage = i18n.tr("Unable to create system shortcut");
                return;
            }
            var res = BrowserUtils.createSiteShortcut(
                pageUrl,
                cleanTitle,
                iconUrl,
                openAsWindowCheckBox.checked,
                desktopDirAvailable && desktopCheckBox.checked
            );
            if (!res || !res.ok) {
                errorMessage = (res && res.error) ? res.error : i18n.tr("Failed to create shortcut");
                return;
            }
            createdSystem = true;
            if (res.iconUrl && res.iconUrl.length > 0) {
                resolvedIconUrl = res.iconUrl;
            }
        }

        if (allowNewTabOption && newTabCheckBox.checked) {
            var ntIcon = resolvedIconUrl;
            var ntIconStr = ntIcon ? ntIcon.toString() : "";
            if ((!createdSystem) && typeof BrowserUtils !== "undefined" && BrowserUtils
                && ntIconStr.indexOf("image://favicon/") === 0) {
                var savedPath = BrowserUtils.saveShortcutIcon(pageUrl, cleanTitle, ntIcon, "");
                if (savedPath && savedPath.length > 0) {
                    ntIcon = "file://" + savedPath;
                }
            }
            var addedId = SiteShortcutsModel.add(pageUrl, cleanTitle, ntIcon);
            if (!addedId || addedId.length === 0) {
                if (!createdSystem) {
                    errorMessage = i18n.tr("Failed to add shortcut to New Tab page");
                    return;
                }
            } else {
                createdNewTab = true;
            }
        }

        var summary = "";
        if (createdSystem && createdNewTab) {
            summary = i18n.tr("Shortcut added to Applications menu and New Tab page");
        } else if (createdSystem) {
            summary = openAsWindowCheckBox.checked
                      ? i18n.tr("App window shortcut added to Applications menu")
                      : i18n.tr("Shortcut added to Applications menu");
        } else if (createdNewTab) {
            summary = i18n.tr("Shortcut added to New Tab page");
        }

        shortcutCreated(summary);
        PopupUtils.close(dialog);
    }

    Component.onCompleted: {
        nameField.text = suggestedTitle();
        nameField.forceActiveFocus();
        nameField.selectAll();
    }

    Keys.onEscapePressed: {
        cancelled();
        PopupUtils.close(dialog);
    }

    // Site preview header
    RowLayout {
        width: parent.width
        spacing: units.gu(1.5)

        Rectangle {
            Layout.preferredWidth: units.dp(42)
            Layout.preferredHeight: units.dp(42)
            radius: units.dp(10)
            color: previewFavicon.hasImage
                   ? (theme.dark ? "#2E3033" : "#F3F5F8")
                   : dialog.accentColorForUrl(dialog.pageUrl)
            border.width: previewFavicon.hasImage ? 1 : 0
            border.color: theme.dark ? "#464950" : "#D6DCE4"

            Image {
                id: previewFavicon
                anchors.centerIn: parent
                width: units.dp(26)
                height: units.dp(26)
                fillMode: Image.PreserveAspectFit
                smooth: true
                asynchronous: true
                readonly property bool hasImage: status === Image.Ready && source.toString().length > 0
                source: dialog.iconUrl
            }

            Label {
                anchors.centerIn: parent
                visible: !previewFavicon.hasImage
                text: dialog.monogramLetter()
                font.bold: true
                font.pixelSize: units.dp(18)
                color: "#FFFFFF"
            }
        }

        Column {
            Layout.fillWidth: true
            spacing: units.dp(2)

            Label {
                width: parent.width
                text: nameField.text.trim().length > 0 ? nameField.text.trim() : dialog.suggestedTitle()
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                color: theme.palette.normal.backgroundText
            }

            Label {
                width: parent.width
                text: dialog.pageUrl.toString()
                textSize: Label.XSmall
                elide: Text.ElideMiddle
                color: theme.palette.normal.backgroundSecondaryText
            }
        }
    }

    Label {
        width: parent.width
        text: i18n.tr("Name")
        textSize: Label.Small
        color: theme.palette.normal.backgroundSecondaryText
    }

    TextField {
        id: nameField
        objectName: "createShortcut.nameField"
        width: parent.width
        placeholderText: i18n.tr("Shortcut name")
        inputMethodHints: Qt.ImhNoPredictiveText
        onAccepted: dialog.submit()
    }

    CheckBox {
        id: systemCheckBox
        objectName: "createShortcut.systemCheckBox"
        width: parent.width
        checked: dialog.defaultAddToSystem
        text: i18n.tr("Add to Applications menu")
    }

    Column {
        width: parent.width
        leftPadding: units.gu(3)
        spacing: units.dp(4)
        visible: systemCheckBox.checked

        CheckBox {
            id: openAsWindowCheckBox
            objectName: "createShortcut.openAsWindowCheckBox"
            width: parent.width - parent.leftPadding
            checked: dialog.defaultOpenAsWindow
            text: i18n.tr("Open as standalone window")
        }

        Label {
            width: parent.width - parent.leftPadding
            leftPadding: units.gu(3)
            text: openAsWindowCheckBox.checked
                  ? i18n.tr("Opens the site in its own application window")
                  : i18n.tr("Opens the site in a Morph Browser tab")
            textSize: Label.XSmall
            wrapMode: Text.WordWrap
            color: theme.palette.normal.backgroundSecondaryText
        }

        CheckBox {
            id: desktopCheckBox
            objectName: "createShortcut.desktopCheckBox"
            width: parent.width - parent.leftPadding
            visible: dialog.desktopDirAvailable
            checked: false
            text: i18n.tr("Also place on Desktop")
        }
    }

    CheckBox {
        id: newTabCheckBox
        objectName: "createShortcut.newTabCheckBox"
        width: parent.width
        visible: dialog.allowNewTabOption
        checked: dialog.defaultAddToNewTab
        text: dialog.alreadyOnNewTab
              ? i18n.tr("Update on New Tab page")
              : i18n.tr("Add to New Tab page")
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
            objectName: "createShortcut.cancelButton"
            Layout.fillWidth: true
            text: i18n.tr("Cancel")
            onClicked: {
                dialog.cancelled();
                PopupUtils.close(dialog);
            }
        }

        Button {
            objectName: "createShortcut.createButton"
            Layout.fillWidth: true
            text: i18n.tr("Create")
            color: theme.palette.normal.positive
            enabled: dialog.canCreate
            onClicked: dialog.submit()
        }
    }
}
