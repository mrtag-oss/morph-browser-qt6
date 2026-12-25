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
import QtQuick.Controls
import QtCore
import Morph.Ui 1.0
import QtWebEngine
import Morph.Web 0.1
import webbrowserapp.private 0.1
import webbrowsercommon.private 0.1
import ".." as Common

FocusScope {
    id: settingsItem

    property QtObject settingsObject

    signal clearCache()
    signal clearAllCookies()
    signal done()

    function openAutofillPage() {
        autofillSettingsComponent.createObject(subpageContainer);
    }

    SearchEngines {
        id: searchEngines
        searchPaths: searchEnginesSearchPaths
    }

    Common.BrowserPage {
        title: i18n.tr("Settings")

        anchors.fill: parent
        visible: !subpageContainer.visible
        focus: true

        onBack: settingsItem.done()

        Flickable {
            anchors.fill: parent
            contentHeight: settingsCol.height

            Column {
                id: settingsCol

                width: parent.width

                ListItem {
                    id: searchEngineListItem
                    objectName: "searchengine"
                    readonly property string currentSearchEngineDisplayName: currentSearchEngine.name

                    Accessible.role: Accessible.ListItem
                    Accessible.name: searchEngineRowLayout.title.text
                    Accessible.description: searchEngineRowLayout.subtitle.text
                    Accessible.ignored: !visible || subpageContainer.visible
                    Accessible.onPressAction: searchEngineComponent.createObject(subpageContainer)

                    SearchEngine {
                        id: currentSearchEngine
                        searchPaths: searchEngines.searchPaths
                        filename: settingsObject.searchEngine
                    }

                    ListItemLayout {
                        id: searchEngineRowLayout
                        title.text: i18n.tr("Search engine")
                        title.Accessible.role: Accessible.StaticText
                        title.Accessible.name: title.text
                        subtitle.text: searchEngineListItem.currentSearchEngineDisplayName
                        subtitle.Accessible.role: Accessible.StaticText
                        subtitle.Accessible.name: subtitle.text
                        ProgressionSlot {}
                    }

                    visible: searchEngines.engines.count > 0 || searchEngines.customSearchPath.length > 0
                    onClicked: searchEngineComponent.createObject(subpageContainer)
                }

                ListItem {
                    id: homepageListItem
                    objectName: "homepage"
                    readonly property url currentHomepage: settingsObject.homepage
                    readonly property url defaultHomepage: "https://start.duckduckgo.com"

                    ListItemLayout {
                        title.text: i18n.tr("Homepage")
                        subtitle.text: (homepageListItem.currentHomepage.toString() === "") ? i18n.tr("New Tab Page") : homepageListItem.currentHomepage
                        Icon {
                            id: resetHomepage
                            SlotsLayout.position: SlotsLayout.Trailing
                            name: "reset"

                            height: units.gu(2)
                            width: height
                            opacity: (settingsObject.homepage.toString() === "") ? 0.3 : 1

                            MouseArea {
                               anchors.fill: parent
                               onClicked: settingsObject.homepage = ""
                            }
                        }
                    }

                    onClicked: PopupUtils.open(homepageDialog)
                }

                ListItem {
                    objectName: "restoreSession"

                    ListItemLayout {
                        title.text: i18n.tr("Restore previous session at startup")
                        subtitle.text: settingsObject.incognitoOnStart ? i18n.tr("not available because of startup in private mode") : ""
                        CheckBox {
                            id: restoreSessionCheckbox
                            SlotsLayout.position: SlotsLayout.Trailing
                            onTriggered: settingsObject.restoreSession = checked
                            enabled: ! settingsObject.incognitoOnStart
                        }
                    }

                    Binding {
                        target: restoreSessionCheckbox
                        property: "checked"
                        value: settingsObject.restoreSession
                    }
                }

                ListItem {
                    id: defaultBrowserListItem
                    objectName: "defaultBrowser"

                    Accessible.role: Accessible.ListItem
                    Accessible.name: defaultBrowserLayout.title.text
                    Accessible.description: defaultBrowserLayout.subtitle.text
                    Accessible.ignored: !visible || !settingsItem.visible

                    property bool isDefaultBrowser: false
                    property string currentDefaultBrowserName: ""
                    property bool setFailed: false

                    function syncFromBackend() {
                        if (typeof BrowserUtils === "undefined" || !BrowserUtils) {
                            return;
                        }
                        isDefaultBrowser = BrowserUtils.isDefaultBrowser;
                        currentDefaultBrowserName = BrowserUtils.defaultBrowserName;
                    }

                    function refreshStatus() {
                        if (typeof BrowserUtils === "undefined" || !BrowserUtils) {
                            return;
                        }
                        BrowserUtils.refreshDefaultBrowserState();
                        syncFromBackend();
                    }

                    function applyAsDefaultBrowser() {
                        if (typeof BrowserUtils === "undefined" || !BrowserUtils || isDefaultBrowser) {
                            return;
                        }
                        setFailed = !BrowserUtils.setAsDefaultBrowser();
                        syncFromBackend();
                    }

                    Component.onCompleted: refreshStatus()

                    Connections {
                        target: settingsItem
                        function onVisibleChanged() {
                            if (settingsItem.visible) {
                                defaultBrowserListItem.setFailed = false;
                                defaultBrowserListItem.refreshStatus();
                            }
                        }
                    }

                    Connections {
                        target: Qt.application
                        function onStateChanged() {
                            if (settingsItem.visible && Qt.application.state === Qt.ApplicationActive) {
                                defaultBrowserListItem.refreshStatus();
                            }
                        }
                    }

                    Connections {
                        target: typeof BrowserUtils !== "undefined" ? BrowserUtils : null
                        function onDefaultBrowserChanged() {
                            defaultBrowserListItem.syncFromBackend();
                        }
                    }

                    ListItemLayout {
                        id: defaultBrowserLayout
                        title.text: i18n.tr("Default browser")
                        title.Accessible.role: Accessible.StaticText
                        title.Accessible.name: title.text
                        subtitle.text: {
                            if (defaultBrowserListItem.setFailed) {
                                return i18n.tr("Unable to change the system default browser");
                            }
                            if (defaultBrowserListItem.isDefaultBrowser) {
                                return i18n.tr("Morph Browser is your default browser");
                            }
                            if (defaultBrowserListItem.currentDefaultBrowserName.length > 0) {
                                return i18n.tr("Currently: %1").arg(defaultBrowserListItem.currentDefaultBrowserName);
                            }
                            return i18n.tr("Set Morph Browser as the default web browser");
                        }
                        subtitle.Accessible.role: Accessible.StaticText
                        subtitle.Accessible.name: subtitle.text
                        subtitle.wrapMode: Text.WordWrap
                        subtitle.maximumLineCount: 2

                        Item {
                            SlotsLayout.position: SlotsLayout.Trailing
                            width: defaultBrowserListItem.isDefaultBrowser
                                   ? defaultBrowserActiveIcon.width
                                   : makeDefaultBrowserButton.width
                            height: defaultBrowserListItem.isDefaultBrowser
                                    ? defaultBrowserActiveIcon.height
                                    : makeDefaultBrowserButton.height

                            Button {
                                id: makeDefaultBrowserButton
                                objectName: "defaultBrowser.button"
                                anchors.centerIn: parent
                                visible: !defaultBrowserListItem.isDefaultBrowser
                                enabled: visible
                                text: i18n.tr("Make default")
                                color: theme.palette.normal.positive
                                Accessible.role: Accessible.Button
                                Accessible.name: text
                                Accessible.ignored: !visible || !settingsItem.visible
                                Accessible.onPressAction: defaultBrowserListItem.applyAsDefaultBrowser()
                                onClicked: defaultBrowserListItem.applyAsDefaultBrowser()
                            }

                            Icon {
                                id: defaultBrowserActiveIcon
                                objectName: "defaultBrowser.activeIcon"
                                anchors.centerIn: parent
                                visible: defaultBrowserListItem.isDefaultBrowser
                                name: "tick"
                                height: units.gu(2.5)
                                width: height
                                color: theme.palette.normal.positive
                            }
                        }
                    }

                    onClicked: {
                        if (!isDefaultBrowser) {
                            applyAsDefaultBrowser();
                        }
                    }
                }

                ListItem {
                    id: siteShortcutsListItem
                    objectName: "siteShortcuts"
                    visible: typeof BrowserUtils !== "undefined" && !!BrowserUtils

                    property int shortcutsCount: 0

                    function refreshCount() {
                        if (typeof BrowserUtils === "undefined" || !BrowserUtils) {
                            shortcutsCount = 0;
                            return;
                        }
                        shortcutsCount = BrowserUtils.listSystemSiteShortcuts().length;
                    }

                    Component.onCompleted: refreshCount()

                    Connections {
                        target: settingsItem
                        function onVisibleChanged() {
                            if (settingsItem.visible) {
                                siteShortcutsListItem.refreshCount();
                            }
                        }
                    }

                    Connections {
                        target: typeof BrowserUtils !== "undefined" ? BrowserUtils : null
                        function onSystemSiteShortcutsChanged() {
                            siteShortcutsListItem.refreshCount();
                        }
                    }

                    ListItemLayout {
                        title.text: i18n.tr("Site shortcuts")
                        subtitle.text: siteShortcutsListItem.shortcutsCount > 0
                                       ? i18n.tr("%1 installed in Applications menu").arg(siteShortcutsListItem.shortcutsCount)
                                       : i18n.tr("Manage website shortcuts in Applications menu")
                        ProgressionSlot {}
                    }

                    onClicked: siteShortcutsComponent.createObject(subpageContainer)
                }

                ListItem {
                    id: autofillListItem
                    objectName: "autofillSettings"

                    ListItemLayout {
                        title.text: i18n.tr("Passwords & autofill")
                        subtitle.text: {
                            var pwCount = AutofillStore.credentialsCount;
                            var profCount = AutofillStore.profilesCount;
                            if (pwCount > 0 || profCount > 0) {
                                return i18n.tr("%1 passwords • %2 profiles").arg(pwCount).arg(profCount);
                            }
                            return i18n.tr("Manage saved logins, passwords, and form profiles");
                        }
                        ProgressionSlot {}
                    }

                    onClicked: settingsItem.openAutofillPage()
                }

                ListItem {
                    id: browserModeListItem
                    objectName: "setDesktopMode"
                    height: browserModeColumn.implicitHeight + units.gu(2.5) + (divider.visible ? divider.height : 0)

                    readonly property string currentMode: settingsObject.setDesktopMode
                        ? (settingsObject.tabletMode ? "tablet" : "desktop")
                        : "mobile"
                    readonly property int currentModeIndex: currentMode === "mobile" ? 0
                        : (currentMode === "tablet" ? 1 : 2)

                    function applyBrowserMode(mode) {
                        if (settingsObject.desktopModeUserChosen !== undefined) {
                            settingsObject.desktopModeUserChosen = true;
                        }
                        if (mode === "mobile") {
                            if (settingsObject.tabletMode !== undefined) {
                                settingsObject.tabletMode = false;
                            }
                            settingsObject.setDesktopMode = false;
                            if (settingsObject.zoomFactor < 1.0) {
                                settingsObject.zoomFactor = 1.0;
                            }
                        } else if (mode === "tablet") {
                            if (settingsObject.tabletMode !== undefined) {
                                settingsObject.tabletMode = true;
                            }
                            settingsObject.setDesktopMode = true;
                        } else {
                            if (settingsObject.tabletMode !== undefined) {
                                settingsObject.tabletMode = false;
                            }
                            settingsObject.setDesktopMode = true;
                        }
                    }

                    Column {
                        id: browserModeColumn
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            leftMargin: units.gu(2)
                            rightMargin: units.gu(2)
                            topMargin: units.gu(1.25)
                        }
                        spacing: units.gu(1)

                        Column {
                            width: parent.width
                            spacing: units.dp(2)

                            Label {
                                width: parent.width
                                text: i18n.tr("Device mode")
                                color: theme.palette.normal.backgroundText
                                elide: Text.ElideRight
                            }

                            Label {
                                width: parent.width
                                textSize: Label.Small
                                color: theme.palette.normal.backgroundSecondaryText
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                text: browserModeListItem.currentMode === "tablet"
                                      ? i18n.tr("Desktop mode with mobile text selection")
                                      : ((typeof BrowserUtils !== "undefined" && BrowserUtils)
                                         ? (BrowserUtils.defaultDesktopMode
                                            ? i18n.tr("Default on this device: Desktop")
                                            : i18n.tr("Default on this device: Mobile"))
                                         : "")
                            }
                        }

                        OptionSelector {
                            id: browserModeSelector
                            objectName: "browserModeSelector"
                            width: parent.width
                            itemHeight: units.dp(40)
                            containerHeight: itemHeight * 3

                            model: [
                                { mode: "mobile",  label: i18n.tr("Mobile"),  icon: "phone",    sub: "" },
                                { mode: "tablet",  label: i18n.tr("Tablet"),  icon: "tablet",   sub: i18n.tr("Desktop mode with mobile text selection") },
                                { mode: "desktop", label: i18n.tr("Desktop"), icon: "computer", sub: "" }
                            ]

                            delegate: OptionSelectorDelegate {
                                objectName: "browserModeOption_" + (modelData ? modelData.mode : "")
                                text: modelData ? modelData.label : ""
                                subText: (browserModeSelector.expanded && modelData) ? modelData.sub : ""
                                iconName: modelData ? modelData.icon : ""
                                showSelectedTick: browserModeSelector.expanded
                            }

                            onDelegateClicked: function(index) {
                                if (index >= 0 && index < model.length) {
                                    browserModeListItem.applyBrowserMode(model[index].mode);
                                }
                            }
                        }

                        Binding {
                            target: browserModeSelector
                            property: "selectedIndex"
                            value: browserModeListItem.currentModeIndex
                        }
                    }
                }

                ListItem {
                    objectName: "autoFitToWidthEnabled"
                    enabled: settingsObject.setDesktopMode
                    opacity: enabled ? 1.0 : 0.5

                    ListItemLayout {
                        title.text: i18n.tr("Automatic fit to width")
                        subtitle.text: i18n.tr("Adjusts the width of the website to the window")
                        CheckBox {
                            id: autoFitToWidthEnabledCheckbox
                            enabled: settingsObject.setDesktopMode
                            SlotsLayout.position: SlotsLayout.Trailing
                            onTriggered: settingsObject.autoFitToWidthEnabled = checked
                        }
                    }

                    Binding {
                        target: autoFitToWidthEnabledCheckbox
                        property: "checked"
                        value: settingsObject.autoFitToWidthEnabled
                    }
                }

                ListItem {
                    objectName: "bottomToolbarInMobileMode"
                    height: bottomToolbarLayout.height + (divider.visible ? divider.height : 0)

                    Accessible.role: Accessible.ListItem
                    Accessible.name: bottomToolbarLayout.title.text
                    Accessible.description: bottomToolbarLayout.subtitle.text
                    Accessible.ignored: !visible || !settingsItem.visible

                    ListItemLayout {
                        id: bottomToolbarLayout
                        title.text: i18n.tr("Bottom toolbar in mobile mode")
                        subtitle.text: i18n.tr("Move address bar to the bottom and tabs bar to the top in narrow view")
                        subtitle.wrapMode: Text.WordWrap
                        subtitle.maximumLineCount: 2
                        CheckBox {
                            id: bottomToolbarInMobileModeCheckbox
                            objectName: "bottomToolbarInMobileModeCheckbox"
                            SlotsLayout.position: SlotsLayout.Trailing
                            onTriggered: {
                                settingsObject.bottomToolbarInMobileMode = checked
                                settingsObject.mobileToolbarPositionChosen = true
                            }
                        }
                    }

                    Binding {
                        target: bottomToolbarInMobileModeCheckbox
                        property: "checked"
                        value: settingsObject.bottomToolbarInMobileMode
                    }

                    onClicked: {
                        settingsObject.bottomToolbarInMobileMode = !settingsObject.bottomToolbarInMobileMode
                        settingsObject.mobileToolbarPositionChosen = true
                    }
                }

                ListItem {
                    objectName: "defaultZoomFactor"

                    ListItemLayout {
                        title.text: i18n.tr("Default Zoom")
                        SpinBox {
                          id: defaultZoomFactorSelector
                          value: Math.round(settingsObject.zoomFactor * 100 * stepSize) / stepSize
                          from: (!settingsObject.setDesktopMode) ? 100 : 25
                          to: (!settingsObject.setDesktopMode) ? 300 : 500
                          stepSize: 5
                          textFromValue: function(value, locale) {
                            return value + "%";
                          }
                          onValueModified: {
                            settingsObject.zoomFactor = (Math.round(value / stepSize) * stepSize) / 100
                          }
                        }
                        Icon {
                            id: resetZoom
                            SlotsLayout.position: SlotsLayout.Trailing
                            name: "reset"

                            height: units.gu(2)
                            width: height
                            opacity: (settingsObject.zoomFactor === 1.0) ? 0.3 : 1

                            MouseArea {
                               anchors.fill: parent
                               onClicked: settingsObject.zoomFactor = 1.0
                            }
                        }
                   }
                }
                
                ListItem {
                    objectName: "loadImages"

                    ListItemLayout {
                        title.text: i18n.tr("Load Images")
                        subtitle.text: i18n.tr("Automatically load images on web pages")
                        CheckBox {
                            id: loadImagesCheckbox
                            SlotsLayout.position: SlotsLayout.Trailing
                            onTriggered: settingsObject.loadImages = checked
                        }
                    }

                    Binding {
                        target: loadImagesCheckbox
                        property: "checked"
                        value: settingsObject.loadImages
                    }
                }

                ListItem {
                    objectName: "plugins"

                    ListItemLayout {
                        title.text: i18n.tr("Plugins")
                        subtitle.text: i18n.tr("Widevine")
                        ProgressionSlot {}
                    }

                    onClicked: pluginsComponent.createObject(subpageContainer)
                }

                ListItem {
                    objectName: "privacy"

                    Accessible.role: Accessible.ListItem
                    Accessible.name: i18n.tr("Privacy & permissions")
                    Accessible.onPressAction: privacyComponent.createObject(subpageContainer)

                    ListItemLayout {
                        title.text: i18n.tr("Privacy & permissions")
                        ProgressionSlot {}
                    }

                    onClicked: privacyComponent.createObject(subpageContainer)
                }

                ListItem {
                    objectName: "reset"

                    ListItemLayout {
                        title.text: i18n.tr("Reset browser settings")
                    }

                    onClicked: {
                        settingsObject.restoreDefaults();
                        settingsObject.resetDomainPermissions();
                        settingsObject.resetDomainSettings();
                    }
                }
            }
        }
    }

    Item {
        id: subpageContainer

        visible: children.length > 0
        anchors.fill: parent

        Component {
            id: searchEngineComponent

            Common.BrowserPage {
                id: searchEngineItem
                objectName: "searchEnginePage"
                anchors.fill: parent

                leadingActions: []
                onBack: searchEngineItem.destroy()
                title: i18n.tr("Search engine")

                trailingActions: [
                    Action {
                        id: addSearchEngineAction
                        objectName: "searchEngine.addAction"
                        text: i18n.tr("Add search engine")
                        iconName: "add"
                        enabled: searchEngines.customSearchPath.length > 0
                        onTriggered: searchEngineItem.openAddDialog()
                    }
                ]

                SearchEngine {
                    id: searchEngineHelper
                    searchPaths: searchEngines.searchPaths
                    watchSuggestions: true
                }

                function selectFallbackEngineIfNeeded(removedFilename, wasBuiltIn) {
                    if (wasBuiltIn || settingsObject.searchEngine !== removedFilename) {
                        return;
                    }
                    var fallback = "";
                    for (var i = 0; i < searchEngines.engines.count; ++i) {
                        var candidate = searchEngines.engines.get(i).filename;
                        if (candidate === "duckduckgo") {
                            fallback = candidate;
                            break;
                        }
                        if (fallback === "") {
                            fallback = candidate;
                        }
                    }
                    if (fallback !== "") {
                        settingsObject.searchEngine = fallback;
                    } else if (settingsObject.restoreDefault_searchEngine) {
                        settingsObject.restoreDefault_searchEngine();
                    }
                }

                function openAddDialog(prefillCandidate) {
                    var props = {
                        "editMode": false,
                        "makeDefault": true
                    };
                    if (prefillCandidate) {
                        props.initialName = prefillCandidate.name;
                        props.initialUrlTemplate = prefillCandidate.urlTemplate;
                        props.initialSuggestionsUrlTemplate = prefillCandidate.suggestionsUrlTemplate || "";
                        props.suggestedMode = true;
                        props.suggestedKey = prefillCandidate.key;
                    }
                    var dialog = PopupUtils.open(Qt.resolvedUrl("SearchEngineDialog.qml"), searchEngineItem, props);
                    dialog.saved.connect(function(engineName, urlTemplate, suggestionsUrlTemplate, setAsDefault) {
                        var newFilename = "";
                        if (prefillCandidate) {
                            newFilename = searchEngineHelper.installSuggestedEngine(
                                prefillCandidate.key, engineName, urlTemplate, suggestionsUrlTemplate, "");
                        } else {
                            var generated = searchEngineHelper.generateUniqueFilename(engineName);
                            if (generated !== "" && searchEngineHelper.saveCustomEngine(generated, engineName, urlTemplate, suggestionsUrlTemplate)) {
                                newFilename = generated;
                            }
                        }
                        if (newFilename !== "") {
                            searchEngines.refresh();
                            if (setAsDefault) {
                                settingsObject.searchEngine = newFilename;
                            }
                            currentSearchEngine.reload();
                        }
                    });
                    if (prefillCandidate) {
                        dialog.dismissedSuggestion.connect(function(key) {
                            searchEngineHelper.dismissSuggestedEngine(key);
                        });
                    }
                }

                function openEditDialog(entry) {
                    var targetFilename = entry.filename;
                    var dialog = PopupUtils.open(Qt.resolvedUrl("SearchEngineDialog.qml"), searchEngineItem, {
                        "editMode": true,
                        "targetFilename": targetFilename,
                        "initialName": entry.name,
                        "initialUrlTemplate": entry.urlTemplate,
                        "initialSuggestionsUrlTemplate": entry.suggestionsUrlTemplate
                    });
                    dialog.saved.connect(function(engineName, urlTemplate, suggestionsUrlTemplate, setAsDefault) {
                        if (searchEngineHelper.saveCustomEngine(targetFilename, engineName, urlTemplate, suggestionsUrlTemplate)) {
                            searchEngines.refresh();
                            currentSearchEngine.reload();
                        }
                    });
                }

                // Keep confirmation signal handling on searchEngineItem rather than the ListView delegate:
                // asynchronous model refreshes destroy delegates while the dialog is open.
                function openConfirmDeleteDialog(entry) {
                    var targetFile = entry.filename;
                    var targetBuiltIn = entry.builtIn;
                    var dialog = PopupUtils.open(
                        searchEngineConfirmDialogComponent,
                        searchEngineItem,
                        {
                            "title": targetBuiltIn
                                     ? i18n.tr("Reset %1?").arg(entry.name)
                                     : i18n.tr("Delete %1?").arg(entry.name),
                            "confirmText": targetBuiltIn ? i18n.tr("Reset") : i18n.tr("Delete")
                        }
                    );
                    dialog.confirmed.connect(function() {
                        if (searchEngineHelper.removeCustomEngine(targetFile)) {
                            searchEngines.refresh();
                            searchEngineItem.selectFallbackEngineIfNeeded(targetFile, targetBuiltIn);
                            currentSearchEngine.reload();
                        }
                    });
                }

                Component {
                    id: addCustomBannerComponent

                    Column {
                        width: searchEngineItem.width

                        ListItem {
                            objectName: "searchEngine.addBanner"
                            width: parent.width
                            Accessible.role: Accessible.Button
                            Accessible.name: i18n.tr("Add custom search engine")
                            Accessible.onPressAction: searchEngineItem.openAddDialog(null)
                            enabled: searchEngines.customSearchPath.length > 0

                            ListItemLayout {
                                title.text: i18n.tr("Add custom search engine")
                                subtitle.text: i18n.tr("Specify a custom search URL and suggestions endpoint")

                                Icon {
                                    SlotsLayout.position: SlotsLayout.Trailing
                                    name: "add"
                                    width: units.gu(2.5)
                                    height: width
                                    color: theme.palette.normal.positive
                                }
                            }

                            onClicked: searchEngineItem.openAddDialog(null)
                        }

                        Column {
                            id: suggestedEnginesSection
                            objectName: "searchEngine.suggestedSection"
                            width: parent.width
                            visible: searchEngineHelper.suggestedEngines.length > 0

                            Item {
                                width: parent.width
                                height: visible ? units.gu(4.5) : 0
                                visible: suggestedEnginesSection.visible

                                Label {
                                    anchors {
                                        left: parent.left
                                        leftMargin: units.gu(2)
                                        right: parent.right
                                        rightMargin: units.gu(2)
                                        verticalCenter: parent.verticalCenter
                                    }
                                    text: i18n.tr("Suggested search engines")
                                    textSize: Label.Small
                                    font.weight: Font.DemiBold
                                    color: theme.palette.normal.backgroundSecondaryText
                                    Accessible.role: Accessible.Heading
                                    Accessible.name: text
                                }
                            }

                            Repeater {
                                model: searchEngineHelper.suggestedEngines

                                delegate: ListItem {
                                    id: suggestedDelegate
                                    objectName: "searchEngine.suggestedItem"
                                    width: suggestedEnginesSection.width
                                    Accessible.role: Accessible.ListItem
                                    Accessible.name: modelData.name
                                    Accessible.onPressAction: searchEngineItem.openAddDialog(modelData)
                                    onClicked: searchEngineItem.openAddDialog(modelData)

                                    ListItemLayout {
                                        title.text: modelData.name
                                        title.Accessible.role: Accessible.StaticText
                                        title.Accessible.name: title.text
                                        subtitle.text: i18n.tr("Frequently used · %1").arg(modelData.urlTemplate)
                                        subtitle.Accessible.role: Accessible.StaticText
                                        subtitle.Accessible.name: subtitle.text
                                        subtitle.elide: Text.ElideMiddle
                                        subtitle.maximumLineCount: 1

                                        Row {
                                            SlotsLayout.position: SlotsLayout.Trailing
                                            height: units.gu(4)
                                            spacing: units.gu(1)

                                            AbstractButton {
                                                objectName: "searchEngine.acceptSuggestionButton"
                                                width: units.gu(4)
                                                height: units.gu(4)
                                                anchors.verticalCenter: parent.verticalCenter
                                                Accessible.role: Accessible.Button
                                                Accessible.name: i18n.tr("Add %1").arg(modelData.name)
                                                Accessible.onPressAction: searchEngineItem.openAddDialog(modelData)
                                                onClicked: searchEngineItem.openAddDialog(modelData)

                                                Icon {
                                                    name: "add"
                                                    width: units.gu(2.2)
                                                    height: width
                                                    anchors.centerIn: parent
                                                    color: theme.palette.normal.positive
                                                }
                                            }

                                            AbstractButton {
                                                objectName: "searchEngine.dismissSuggestionButton"
                                                width: units.gu(4)
                                                height: units.gu(4)
                                                anchors.verticalCenter: parent.verticalCenter
                                                Accessible.role: Accessible.Button
                                                Accessible.name: i18n.tr("Dismiss %1").arg(modelData.name)
                                                Accessible.onPressAction: searchEngineHelper.dismissSuggestedEngine(modelData.key)
                                                onClicked: searchEngineHelper.dismissSuggestedEngine(modelData.key)

                                                Icon {
                                                    name: "close"
                                                    width: units.gu(2.2)
                                                    height: width
                                                    anchors.centerIn: parent
                                                    color: theme.palette.normal.baseText
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        ListItem {
                            objectName: "searchEngine.restoreDismissedItem"
                            width: parent.width
                            visible: searchEngineHelper.dismissedSuggestionsCount > 0
                            height: visible ? implicitHeight : 0
                            Accessible.role: Accessible.Button
                            Accessible.name: i18n.tr("Show hidden suggestions (%1)").arg(searchEngineHelper.dismissedSuggestionsCount)
                            Accessible.ignored: !visible
                            Accessible.onPressAction: searchEngineHelper.restoreDismissedSuggestions()
                            onClicked: searchEngineHelper.restoreDismissedSuggestions()

                            ListItemLayout {
                                title.text: i18n.tr("Show hidden suggestions (%1)").arg(searchEngineHelper.dismissedSuggestionsCount)
                                subtitle.text: i18n.tr("Restore previously dismissed search engines")

                                Icon {
                                    SlotsLayout.position: SlotsLayout.Trailing
                                    name: "reset"
                                    width: units.gu(2.2)
                                    height: width
                                    color: theme.palette.normal.baseText
                                }
                            }
                        }
                    }
                }

                Component {
                    id: searchEngineConfirmDialogComponent

                    Dialog {
                        id: searchEngineConfirmDialog
                        objectName: "searchEngineConfirmDialog"
                        property string confirmText: i18n.tr("Delete")
                        signal confirmed()

                        Row {
                            spacing: units.gu(2)
                            anchors {
                                left: parent.left
                                right: parent.right
                            }

                            Button {
                                objectName: "searchEngineConfirmDialog.cancelButton"
                                width: (parent.width - parent.spacing) / 2
                                text: i18n.tr("Cancel")
                                Accessible.role: Accessible.Button
                                Accessible.name: text
                                Accessible.onPressAction: PopupUtils.close(searchEngineConfirmDialog)
                                onClicked: PopupUtils.close(searchEngineConfirmDialog)
                            }

                            Button {
                                objectName: "searchEngineConfirmDialog.confirmButton"
                                width: (parent.width - parent.spacing) / 2
                                text: searchEngineConfirmDialog.confirmText
                                color: theme.palette.normal.negative
                                Accessible.role: Accessible.Button
                                Accessible.name: text
                                Accessible.onPressAction: {
                                    confirmed();
                                    PopupUtils.close(searchEngineConfirmDialog);
                                }
                                onClicked: {
                                    confirmed();
                                    PopupUtils.close(searchEngineConfirmDialog);
                                }
                            }
                        }
                    }
                }

                ListView {
                    id: searchEngineListView
                    anchors.fill: parent
                    clip: true

                    property bool stickToTop: true
                    onContentYChanged: {
                        if (movingVertically || dragging || flicking) {
                            stickToTop = atYBeginning
                        }
                    }
                    onOriginYChanged: {
                        if (stickToTop) {
                            Qt.callLater(searchEngineListView.positionViewAtBeginning)
                        }
                    }
                    Component.onCompleted: Qt.callLater(searchEngineListView.positionViewAtBeginning)

                    Connections {
                        target: searchEngines
                        function onCatalogUpdated() {
                            Qt.callLater(searchEngineListView.forceLayout)
                        }
                    }

                    header: addCustomBannerComponent
                    model: searchEngines.engines

                    delegate: ListItem {
                        id: searchEngineDelegate
                        objectName: "searchEngineDelegate"
                        readonly property string engineFilename: model.filename
                        readonly property string displayName: model.name
                        readonly property string engineUrlTemplate: model.urlTemplate
                        readonly property string engineSuggestionsUrlTemplate: model.suggestionsUrlTemplate
                        readonly property bool isUserDefined: model.userDefined
                        readonly property bool isBuiltIn: model.builtIn

                        function activateEngine() {
                            settingsObject.searchEngine = engineFilename
                        }

                        Accessible.role: Accessible.ListItem
                        Accessible.name: displayName
                        Accessible.onPressAction: activateEngine()

                        onClicked: activateEngine()

                        ListItemLayout {
                            title.text: searchEngineDelegate.displayName
                            title.Accessible.role: Accessible.StaticText
                            title.Accessible.name: title.text
                            subtitle.text: {
                                if (searchEngineDelegate.isUserDefined && !searchEngineDelegate.isBuiltIn) {
                                    return i18n.tr("Custom · %1").arg(searchEngineDelegate.engineUrlTemplate);
                                }
                                if (searchEngineDelegate.isUserDefined && searchEngineDelegate.isBuiltIn) {
                                    return i18n.tr("Customized · %1").arg(searchEngineDelegate.engineUrlTemplate);
                                }
                                return searchEngineDelegate.engineUrlTemplate;
                            }
                            subtitle.Accessible.role: Accessible.StaticText
                            subtitle.Accessible.name: subtitle.text
                            subtitle.elide: Text.ElideMiddle
                            subtitle.maximumLineCount: 1

                            Row {
                                SlotsLayout.position: SlotsLayout.Trailing
                                height: units.gu(4)
                                spacing: units.gu(1)

                                AbstractButton {
                                    objectName: "searchEngine.editButton"
                                    width: units.gu(4)
                                    height: units.gu(4)
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.role: Accessible.Button
                                    Accessible.name: i18n.tr("Edit %1").arg(searchEngineDelegate.displayName)
                                    Accessible.onPressAction: clicked()
                                    onClicked: {
                                        searchEngineItem.openEditDialog({
                                            "filename": searchEngineDelegate.engineFilename,
                                            "name": searchEngineDelegate.displayName,
                                            "urlTemplate": searchEngineDelegate.engineUrlTemplate,
                                            "suggestionsUrlTemplate": searchEngineDelegate.engineSuggestionsUrlTemplate
                                        });
                                    }

                                    Icon {
                                        name: "edit"
                                        width: units.gu(2.2)
                                        height: width
                                        anchors.centerIn: parent
                                        color: theme.palette.normal.baseText
                                    }
                                }

                                AbstractButton {
                                    objectName: searchEngineDelegate.isBuiltIn
                                                ? "searchEngine.resetButton"
                                                : "searchEngine.deleteButton"
                                    visible: searchEngineDelegate.isUserDefined
                                    width: visible ? units.gu(4) : 0
                                    height: units.gu(4)
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.role: Accessible.Button
                                    Accessible.name: searchEngineDelegate.isBuiltIn
                                                     ? i18n.tr("Reset %1").arg(searchEngineDelegate.displayName)
                                                     : i18n.tr("Delete %1").arg(searchEngineDelegate.displayName)
                                    Accessible.ignored: !visible
                                    Accessible.onPressAction: clicked()
                                    onClicked: {
                                        searchEngineItem.openConfirmDeleteDialog({
                                            "filename": searchEngineDelegate.engineFilename,
                                            "name": searchEngineDelegate.displayName,
                                            "builtIn": searchEngineDelegate.isBuiltIn
                                        });
                                    }

                                    Icon {
                                        name: searchEngineDelegate.isBuiltIn ? "reset" : "delete"
                                        width: units.gu(2.2)
                                        height: width
                                        anchors.centerIn: parent
                                        color: searchEngineDelegate.isBuiltIn
                                               ? theme.palette.normal.baseText
                                               : theme.palette.normal.negative
                                    }
                                }

                                CheckBox {
                                    id: selectCheckBox
                                    objectName: "searchEngine.selectCheckBox"
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.role: Accessible.CheckBox
                                    Accessible.name: i18n.tr("Select %1").arg(searchEngineDelegate.displayName)
                                    Accessible.onPressAction: searchEngineDelegate.activateEngine()
                                    onTriggered: searchEngineDelegate.activateEngine()

                                    Binding {
                                        target: selectCheckBox
                                        property: "checked"
                                        value: settingsObject.searchEngine === searchEngineDelegate.engineFilename
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Component {
            id: pluginsComponent

            SettingsPluginsPage {
                id: pluginsItem
                objectName: "pluginsSettings"
                anchors.fill: parent
                onBack: pluginsItem.destroy()
            }
        }

        Component {
            id: privacyComponent

            Common.BrowserPage {
                id: privacyItem
                objectName: "privacySettings"

                anchors.fill: parent

                onBack: privacyItem.destroy()
                title: i18n.tr("Privacy & permissions")

                Flickable {
                    anchors.fill: parent
                    contentHeight: privacyCol.height

                    Column {
                        id: privacyCol
                        width: parent.width

                        ListItem {
                            objectName: "startInPrivateMode"

                            ListItemLayout {
                                title.text: i18n.tr("Start in private mode")
                                CheckBox {
                                    id: startInPrivateModeCheckbox
                                    SlotsLayout.position: SlotsLayout.Trailing
                                    onTriggered: {
                                        settingsObject.incognitoOnStart = checked;
                                        if (checked) {
                                            settingsObject.restoreSession = false;
                                        }
                                    }
                                }
                            }

                            Binding {
                                target: startInPrivateModeCheckbox
                                property: "checked"
                                value: settingsObject.incognitoOnStart
                            }
                        }

                        ListItem {
                            objectName: "setDomainWhiteListMode"

                            ListItemLayout {
                                title.text: i18n.tr("Only allow browsing to whitelisted websites")
                                CheckBox {
                                    id: setDomainWhiteListModeCheckbox
                                    SlotsLayout.position: SlotsLayout.Trailing
                                    onTriggered: settingsObject.domainWhiteListMode = checked
                                }
                            }

                            Binding {
                                target: setDomainWhiteListModeCheckbox
                                property: "checked"
                                value: settingsObject.domainWhiteListMode
                            }
                        }

                        ListItem {
                            objectName: "DomainPermissions"

                            ListItemLayout {
                               title.text: "Domain blacklist/whitelist"
                               ProgressionSlot {}
                           }

                           onClicked: domainPermissionsViewLoader.active = true
                        }

                        ListItem {
                            objectName: "DomainSettings"

                            ListItemLayout {
                               title.text: "Domain specific settings"
                               ProgressionSlot {}
                           }

                           onClicked: domainSettingsViewLoader.active = true
                        }

                        ListItem {
                            objectName: "privacy.mediaAccess"
                            Accessible.role: Accessible.ListItem
                            Accessible.name: i18n.tr("Camera & microphone")
                            Accessible.onPressAction: mediaAccessComponent.createObject(subpageContainer)
                            ListItemLayout {
                                title.text: i18n.tr("Camera & microphone")
                                ProgressionSlot {}
                            }
                            onClicked: mediaAccessComponent.createObject(subpageContainer)
                        }

                        ListItem {
                            objectName: "privacy.clearHistory"
                            ListItemLayout {
                                title.text: i18n.tr("Clear browsing history")
                            }
                            enabled: HistoryModel.count > 0 || BrowserUtils.hasClosedTabs
                            onClicked: {
                                var dialog = PopupUtils.open(privacyConfirmDialogComponent, privacyItem, {"title": i18n.tr("Clear browsing history?")})
                                dialog.confirmed.connect(function() {
                                    HistoryModel.clearAll()
                                    BrowserUtils.clearClosedTabs()
                                })
                            }
                        }

                        ListItem {
                            objectName: "privacy.clearCache"
                            ListItemLayout {
                                title.text: i18n.tr("Clear cache")
                            }
                            onClicked: {
                                var dialog = PopupUtils.open(privacyConfirmDialogComponent, privacyItem, {"title": i18n.tr("Clear cache?")});
                                dialog.confirmed.connect(clearCache);
                            }
                        }

                        ListItem {
                            objectName: "privacy.clearAllCookies"
                            ListItemLayout {
                                title.text: i18n.tr("Clear all cookies")
                            }
                            onClicked: {
                                var dialog = PopupUtils.open(privacyConfirmDialogComponent, privacyItem, {"title": i18n.tr("Clear all Cookies?")});
                                dialog.confirmed.connect(clearAllCookies);
                            }
                        }

                        ListItem {
                            objectName: "privacy.clearAutofill"
                            ListItemLayout {
                                title.text: i18n.tr("Clear saved passwords & autofill data")
                            }
                            enabled: AutofillStore.credentialsCount > 0 || AutofillStore.profilesCount > 0 || AutofillStore.neverSaveOrigins.length > 0
                            onClicked: {
                                var dialog = PopupUtils.open(privacyConfirmDialogComponent, privacyItem, {"title": i18n.tr("Clear all saved passwords and autofill profiles?")});
                                dialog.confirmed.connect(function() {
                                    AutofillStore.clearAllData();
                                });
                            }
                        }
                    }
                }

                Component {
                    id: privacyConfirmDialogComponent

                    Dialog {
                        id: privacyConfirmDialog
                        objectName: "privacyConfirmDialog"
                        signal confirmed()

                        Row {
                            spacing: units.gu(2)
                            anchors {
                                left: parent.left
                                right: parent.right
                            }

                            Button {
                                objectName: "privacyConfirmDialog.cancelButton"
                                width: (parent.width - parent.spacing) / 2
                                text: i18n.tr("Cancel")
                                onClicked: PopupUtils.close(privacyConfirmDialog)
                            }

                            Button {
                                objectName: "privacyConfirmDialog.confirmButton"
                                width: (parent.width - parent.spacing) / 2
                                text: i18n.tr("Clear")
                                color: theme.palette.normal.positive
                                onClicked: {
                                    confirmed()
                                    PopupUtils.close(privacyConfirmDialog)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: homepageDialog

        Dialog {
            id: dialogue
            objectName: "homepageDialog"

            title: i18n.tr("Homepage")

            Component.onCompleted: {
                if (settingsObject.homepage.toString() === "") {
                    newTabPageOption.checked = true;
                }
                else if (settingsObject.homepage === homepageListItem.defaultHomepage) {
                    defaultHomePageOption.checked = true;
                }
                else {
                    customHomepageOption.checked = true;
                }
            }

            Column {

            Common.CustomizedRadioButton {
                id: newTabPageOption
                text: i18n.tr("New Tab Page")
                color: theme.palette.normal.foregroundText
            }

            Common.CustomizedRadioButton {
                id: defaultHomePageOption
                text: "start.duckduckgo.com"
                color: theme.palette.normal.foregroundText
            }

            Common.CustomizedRadioButton {
                id: customHomepageOption
                text: i18n.tr("Custom homepage")
                color: theme.palette.normal.foregroundText
                onCheckedChanged: {
                if (checked) {
                    homepageTextField.forceActiveFocus()
                    homepageTextField.cursorPosition = homepageTextField.text.length
                }

                }
            }

            TextField {
                id: homepageTextField
                width: parent.width
                objectName: "homepageDialog.text"
                text: settingsObject.homepage
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                enabled: customHomepageOption.checked
                onAccepted: {
                    if (saveButton.enabled) {
                        saveButton.clicked();
                    }
                }
            }

            }

            Button {
                id: saveButton
                objectName: "homepageDialog.saveButton"
                anchors {
                    left: parent.left
                    right: parent.right
                }
                text: i18n.tr("Save")
                enabled: UrlUtils.looksLikeAUrl(homepageTextField.text.trim()) || ! customHomepageOption.checked
                color: theme.palette.normal.positive
                onClicked: {
                    if (newTabPageOption.checked) {
                        settingsObject.homepage = "";
                    }
                    else if (defaultHomePageOption.checked) {
                        settingsObject.homepage = homepageListItem.defaultHomepage;
                    }
                    else if (customHomepageOption.checked) {
                        settingsObject.homepage = UrlUtils.fixUrl(homepageTextField.text);
                    }

                    PopupUtils.close(dialogue);
                }
            }
            
            Button {
                objectName: "homepageDialog.cancelButton"
                anchors {
                    left: parent.left
                    right: parent.right
                }
                text: i18n.tr("Cancel")
                onClicked: PopupUtils.close(dialogue)
            }
        }
    }

    Component {
        id: mediaAccessComponent

        Common.BrowserPage {
            id: mediaAccessItem
            objectName: "mediaAccessSettings"
            anchors.fill: parent

            property var sitePermissionsList: []

            function permissionTypeLabel(permissionType) {
                switch (permissionType) {
                    case WebEnginePermission.PermissionType.MediaAudioCapture:
                        return i18n.tr("Microphone");
                    case WebEnginePermission.PermissionType.MediaVideoCapture:
                        return i18n.tr("Camera");
                    case WebEnginePermission.PermissionType.MediaAudioVideoCapture:
                        return i18n.tr("Camera & microphone");
                    case WebEnginePermission.PermissionType.Geolocation:
                        return i18n.tr("Location");
                    case WebEnginePermission.PermissionType.Notifications:
                        return i18n.tr("Notifications");
                    case WebEnginePermission.PermissionType.ClipboardReadWrite:
                        return i18n.tr("Clipboard");
                    case WebEnginePermission.PermissionType.LocalFontsAccess:
                        return i18n.tr("Local fonts");
                    case WebEnginePermission.PermissionType.DesktopVideoCapture:
                    case WebEnginePermission.PermissionType.DesktopAudioVideoCapture:
                        return i18n.tr("Screen sharing");
                    case WebEnginePermission.PermissionType.MouseLock:
                        return i18n.tr("Mouse pointer");
                    default:
                        return i18n.tr("Permission");
                }
            }

            function reloadPermissions() {
                if (TabHostClient.enabled) {
                    var remote = TabHostClient.listAllPermissions();
                    var remoteItems = [];
                    for (var r = 0; r < remote.length; ++r) {
                        var rp = remote[r];
                        if (rp && rp.origin && rp.state !== WebEnginePermission.State.Ask && rp.state !== WebEnginePermission.State.Invalid) {
                            remoteItems.push({
                                origin: rp.origin,
                                originUrl: rp.origin,
                                permissionType: rp.permissionType,
                                granted: rp.state === WebEnginePermission.State.Granted
                            });
                        }
                    }
                    sitePermissionsList = remoteItems;
                    return;
                }
                if (!SharedWebContext.sharedContext || typeof SharedWebContext.sharedContext.listAllPermissions !== "function") {
                    sitePermissionsList = [];
                    return;
                }
                var all = SharedWebContext.sharedContext.listAllPermissions();
                var items = [];
                for (var i = 0; i < all.length; ++i) {
                    var p = all[i];
                    if (p && p.isValid && p.state !== WebEnginePermission.State.Ask && p.state !== WebEnginePermission.State.Invalid) {
                        items.push({
                            origin: p.origin.toString(),
                            originUrl: p.origin,
                            permissionType: p.permissionType,
                            granted: p.state === WebEnginePermission.State.Granted
                        });
                    }
                }
                sitePermissionsList = items;
            }

            function resetSitePermission(entry) {
                if (TabHostClient.enabled) {
                    TabHostClient.resetSitePermission(entry.origin, entry.permissionType);
                    mediaAccessItem.reloadPermissions();
                    return;
                }
                if (!SharedWebContext.sharedContext || typeof SharedWebContext.sharedContext.queryPermission !== "function") {
                    return;
                }
                var perm = SharedWebContext.sharedContext.queryPermission(entry.originUrl, entry.permissionType);
                if (perm && perm.isValid) {
                    perm.reset();
                }
                mediaAccessItem.reloadPermissions();
            }

            Component.onCompleted: {
                audioDeviceSelector.refresh();
                videoDeviceSelector.refresh();
                reloadPermissions();
            }

            onBack: mediaAccessItem.destroy()
            title: i18n.tr("Camera & microphone")

            Flickable {
                anchors.fill: parent
                contentHeight: mediaAccessCol.height

                Column {
                    id: mediaAccessCol
                    width: parent.width

                    ListItem {
                        ListItemLayout {
                            title.text: i18n.tr("Microphone")
                        }
                    }

                    SettingsDeviceSelector {
                        id: audioDeviceSelector
                        anchors.left: parent.left
                        anchors.right: parent.right

                        isAudio: true
                        visible: devicesCount > 0
                        enabled: devicesCount > 1

                        defaultDevice: settingsObject.defaultAudioDevice
                        onDeviceSelected: function(id) {
                            BrowserUtils.setDefaultAudioCaptureDevice(id)
                            settingsObject.defaultAudioDevice = id
                            if (TabHostClient.enabled) {
                                TabHostClient.setGlobalConfig({ "defaultAudioDevice": id || "" })
                            }
                        }
                    }

                    ListItem {
                        visible: audioDeviceSelector.devicesCount === 0
                        ListItemLayout {
                            title.text: i18n.tr("No microphone detected")
                            title.color: theme.palette.normal.backgroundSecondaryText
                        }
                    }

                    ListItem {
                        ListItemLayout {
                            title.text: i18n.tr("Camera")
                        }
                    }

                    SettingsDeviceSelector {
                        id: videoDeviceSelector
                        anchors.left: parent.left
                        anchors.right: parent.right

                        isAudio: false
                        visible: devicesCount > 0
                        enabled: devicesCount > 1

                        defaultDevice: settingsObject.defaultVideoDevice
                        onDeviceSelected: function(id) {
                            BrowserUtils.setDefaultVideoCaptureDevice(id)
                            settingsObject.defaultVideoDevice = id
                            if (TabHostClient.enabled) {
                                TabHostClient.setGlobalConfig({ "defaultVideoDevice": id || "" })
                            }
                        }
                    }

                    ListItem {
                        visible: videoDeviceSelector.devicesCount === 0
                        ListItemLayout {
                            title.text: i18n.tr("No camera detected")
                            title.color: theme.palette.normal.backgroundSecondaryText
                        }
                    }

                    ListItem {
                        ListItemLayout {
                            title.text: i18n.tr("Site permissions")
                        }
                    }

                    Repeater {
                        model: mediaAccessItem.sitePermissionsList
                        delegate: ListItem {
                            objectName: "sitePermissionItem"
                            Accessible.role: Accessible.ListItem
                            Accessible.name: "%1 — %2".arg(modelData.origin)
                                                       .arg(mediaAccessItem.permissionTypeLabel(modelData.permissionType))
                            leadingActions: ListItemActions {
                                actions: Action {
                                    iconName: "delete"
                                    text: i18n.tr("Reset")
                                    onTriggered: mediaAccessItem.resetSitePermission(modelData)
                                }
                            }
                            ListItemLayout {
                                title.text: modelData.origin
                                subtitle.text: "%1 — %2".arg(mediaAccessItem.permissionTypeLabel(modelData.permissionType))
                                                        .arg(modelData.granted ? i18n.tr("Allowed") : i18n.tr("Blocked"))
                                Icon {
                                    SlotsLayout.position: SlotsLayout.Trailing
                                    name: "delete"
                                    width: units.gu(2.2)
                                    height: width
                                    color: theme.palette.normal.negative
                                    Accessible.role: Accessible.Button
                                    Accessible.name: i18n.tr("Reset")
                                    Accessible.onPressAction: mediaAccessItem.resetSitePermission(modelData)
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: mediaAccessItem.resetSitePermission(modelData)
                                    }
                                }
                            }
                        }
                    }

                    ListItem {
                        visible: mediaAccessItem.sitePermissionsList.length === 0
                        Accessible.role: Accessible.ListItem
                        Accessible.name: i18n.tr("No saved site permissions")
                        Accessible.ignored: !visible
                        ListItemLayout {
                            title.text: i18n.tr("No saved site permissions")
                            title.color: theme.palette.normal.backgroundSecondaryText
                        }
                    }

                    ListItem {
                        visible: mediaAccessItem.sitePermissionsList.length > 0
                        Accessible.role: Accessible.ListItem
                        Accessible.name: i18n.tr("Clear all permissions")
                        Accessible.ignored: !visible
                        Accessible.onPressAction: {
                            var list = mediaAccessItem.sitePermissionsList;
                            for (var i = 0; i < list.length; ++i) {
                                mediaAccessItem.resetSitePermission(list[i]);
                            }
                        }
                        ListItemLayout {
                            title.text: i18n.tr("Clear all permissions")
                            title.color: theme.palette.normal.negative
                        }
                        onClicked: {
                            var list = mediaAccessItem.sitePermissionsList;
                            for (var i = 0; i < list.length; ++i) {
                                mediaAccessItem.resetSitePermission(list[i]);
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: autofillSettingsComponent

        AutofillSettingsPage {
            anchors.fill: parent
            settingsObject: settingsItem.settingsObject
        }
    }

    Component {
        id: siteShortcutsComponent

        Common.BrowserPage {
            id: siteShortcutsPage
            objectName: "siteShortcutsPage"
            anchors.fill: parent
            title: i18n.tr("Site shortcuts")
            onBack: siteShortcutsPage.destroy()

            property var shortcutsList: []

            function refreshList() {
                if (typeof BrowserUtils === "undefined" || !BrowserUtils) {
                    shortcutsList = [];
                    return;
                }
                shortcutsList = BrowserUtils.listSystemSiteShortcuts();
            }

            Component.onCompleted: refreshList()

            Connections {
                target: typeof BrowserUtils !== "undefined" ? BrowserUtils : null
                function onSystemSiteShortcutsChanged() {
                    siteShortcutsPage.refreshList();
                }
            }

            Label {
                anchors.centerIn: parent
                width: parent.width - units.gu(6)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                visible: siteShortcutsPage.shortcutsList.length === 0
                text: i18n.tr("No system website shortcuts yet. Open any site and choose \"Create shortcut…\" from the browser menu.")
                color: theme.palette.normal.backgroundSecondaryText
            }

            ListView {
                id: shortcutsListView
                objectName: "siteShortcutsListView"
                anchors.fill: parent
                clip: true
                model: siteShortcutsPage.shortcutsList

                delegate: ListItem {
                    objectName: "systemShortcutItem"
                    width: shortcutsListView.width
                    height: shortcutRowLayout.height + (divider.visible ? divider.height : 0)

                    readonly property var entry: modelData

                    onClicked: {
                        if (entry && entry.id && typeof BrowserUtils !== "undefined" && BrowserUtils) {
                            BrowserUtils.launchSystemSiteShortcut(entry.id);
                        }
                    }

                    ListItemLayout {
                        id: shortcutRowLayout
                        title.text: entry ? entry.title : ""
                        subtitle.text: entry
                                       ? (entry.openAsWindow
                                          ? i18n.tr("Standalone window • %1").arg(entry.url)
                                          : i18n.tr("Browser tab • %1").arg(entry.url))
                                       : ""
                        subtitle.elide: Text.ElideRight

                        Image {
                            SlotsLayout.position: SlotsLayout.Leading
                            width: units.gu(4)
                            height: units.gu(4)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            source: (entry && entry.iconUrl) ? entry.iconUrl : ""
                        }

                        AbstractButton {
                            objectName: "systemShortcutItem.deleteButton"
                            SlotsLayout.position: SlotsLayout.Trailing
                            width: units.gu(4.5)
                            height: units.gu(4.5)
                            defaultBackground: false
                            Accessible.role: Accessible.Button
                            Accessible.name: i18n.tr("Remove")
                            onClicked: {
                                if (entry && entry.id && typeof BrowserUtils !== "undefined" && BrowserUtils) {
                                    BrowserUtils.removeSystemSiteShortcut(entry.id);
                                }
                            }

                            Icon {
                                anchors.centerIn: parent
                                width: units.gu(2.2)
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

    Loader {
        id: domainSettingsViewLoader

        anchors.fill: parent
        active: false
        asynchronous: true
        Component.onCompleted: {
            setSource("../DomainSettingsPage.qml")
        }

        Connections {
            target: domainSettingsViewLoader.item
            function onDone() { domainSettingsViewLoader.active = false }
            function onReload() {
                domainSettingsViewLoader.active = false
                domainSettingsViewLoader.active = true

                if (selectedDomain) {
                  domainSettingsViewLoader.item.setDomainAsCurrentItem(selectedDomain)
                }
            }
        }
    }

    Loader {
        id: domainPermissionsViewLoader

        anchors.fill: parent
        active: false
        asynchronous: true
        Component.onCompleted: {
            setSource("../DomainPermissionsPage.qml")
        }

        Connections {
            target: domainPermissionsViewLoader.item
            function onDone() { domainPermissionsViewLoader.active = false }
            function onReload() {
                domainPermissionsViewLoader.active = false
                domainPermissionsViewLoader.active = true

                if (selectedDomain) {
                  domainPermissionsViewLoader.item.setDomainAsCurrentItem(selectedDomain)
                }
            }
        }
    }
}
