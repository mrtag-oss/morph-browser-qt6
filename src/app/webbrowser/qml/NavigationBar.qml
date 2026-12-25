/*
 * Copyright 2013-2016 Canonical Ltd.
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
import QtWebEngine
import webbrowsercommon.private 0.1
import ".."

FocusScope {
    id: root

    property var tab
    property alias loading: addressbar.loading
    property alias searchUrl: addressbar.searchUrl
    readonly property string text: addressbar.text
    property alias bookmarked: addressbar.bookmarked
    signal closeTabRequested()
    signal toggleBookmark()
    signal toggleDownloads()
    signal showCertificateDetailsRequested()
    signal openTabListRequested()
    property bool showDownloadButton: false
    property bool downloadNotify: false
    property bool bottomPosition: false
    property bool showTabListButton: false
    property int tabCount: 0
    property list<Action> drawerActions
    readonly property bool drawerOpen: internal.openDrawer
    property alias requestedUrl: addressbar.requestedUrl
    property alias canSimplifyText: addressbar.canSimplifyText
    property alias findInPageMode: addressbar.findInPageMode
    property alias tabListMode: addressbar.tabListMode
    property alias contextMenuVisible: addressbar.contextMenuVisible
    property alias editing: addressbar.editing
    property alias incognito: addressbar.incognito
    property alias showFaviconInAddressBar: addressbar.showFavicon
    property alias mobileSelectionMode: addressbar.mobileSelectionMode
    property string deviceMode: "desktop"
    signal deviceModeSelected(string mode)
    property alias oskHeight: addressbar.oskHeight
    readonly property alias bookmarkTogglePlaceHolder: addressbar.bookmarkTogglePlaceHolder
    readonly property alias downloadsButtonPlaceHolder: downloadsButton
    property color fgColor: theme.palette.normal.baseText
    property color iconColor: theme.palette.normal.baseText
    property real availableHeight

    onFindInPageModeChanged: if (findInPageMode) addressbar.text = ""
    onIncognitoChanged: findInPageMode = false

    function selectAll() {
        addressbar.selectAll()
    }

    function focusInput() {
        addressbar.focusInput()
    }

    function syncTabUrl(url) {
        addressbar.syncTabUrl(url)
    }

    function hideSecurityCertificateDetails() {
        addressbar.hideSecurityCertificateDetails()
    }

    function showNavHistory(model, caller) {
        if (!model) {
            return
        }
        var count = (typeof model.rowCount === "function") ? model.rowCount() : (model.length || 0)
        if (count <= 0) {
            return
        }
        navHistPopup.model = model
        navHistPopup.show(caller)
    }

    NavHistoryPopup {
        id: navHistPopup
        
        incognito: root.incognito
        availHeight: root.availableHeight
        availWidth: root.width
        bottomPosition: root.bottomPosition
        onNavigate: {
            if (!internal.webview) {
                return
            }
            if (typeof internal.webview.morphGoBackOrForward === "function") {
                internal.webview.morphGoBackOrForward(offset)
            } else {
                internal.webview.goBackOrForward(offset)
            }
        }
    }

    FocusScope {
        anchors {
            fill: parent
            leftMargin: units.dp(6)
            rightMargin: units.dp(6)
            topMargin: units.dp(6)
            bottomMargin: units.dp(6)
        }

        focus: true

        ChromeButton {
            id: backButton
            objectName: "backButton"

            iconName: "previous"
            iconSize: units.dp(17)
            iconColor: root.iconColor

            height: parent.height
            width: height

            enableContextMenu: true
            contextMenu: navHistPopup

            anchors {
                left: parent.left
                verticalCenter: parent.verticalCenter
            }

            enabled: findInPageMode || (internal.webview ? !!(internal.webview.morphCanGoBack !== undefined ? internal.webview.morphCanGoBack : internal.webview.canGoBack) : false)
            onTriggered: {
                if (findInPageMode) {
                    findInPageMode = false
                } else {
                    if (internal.webview.loading) {
                        internal.webview.stop()
                    }
                    if (typeof internal.webview.morphGoBack === "function") {
                        internal.webview.morphGoBack()
                    } else {
                        internal.webview.goBack()
                    }
                }
            }

            onShowContextMenu: {
                if (!internal.webview) {
                    return
                }
                showNavHistory((typeof internal.webview.morphBackHistoryEntries === "function") ? internal.webview.morphBackHistoryEntries() : internal.webview.history.backItems, backButton)
            }
        }

        Connections {
            enabled: ! backButton.enabled
            target: internal.webview

            // normally the "canGoBack" should be automatically updated, but does not for webview.url changes.
            // this is a workaround for https://github.com/ubports/morph-browser/issues/306
            function onLoadingChanged(loadingInfo) {
                if (loadingInfo.status !== WebEngineView.LoadStartedStatus) {
                    if (typeof internal.webview.urlChanged === "function") {
                        internal.webview.urlChanged();
                    }
                }
            }
        }

        ChromeButton {
            id: forwardButton
            objectName: "forwardButton"

            iconName: "next"
            iconSize: units.dp(17)
            iconColor: root.iconColor

            height: parent.height
            visible: enabled
            width: visible ? height : 0

            enableContextMenu: true
            contextMenu: navHistPopup

            anchors {
                left: backButton.right
                verticalCenter: parent.verticalCenter
            }

            enabled: findInPageMode ? false :
                     (internal.webview ? !!(internal.webview.morphCanGoForward !== undefined ? internal.webview.morphCanGoForward : internal.webview.canGoForward) : false)
            onTriggered: {
                if (internal.webview.loading)
                {
                    internal.webview.stop()
                }
                if (typeof internal.webview.morphGoForward === "function") {
                    internal.webview.morphGoForward()
                } else {
                    internal.webview.goForward()
                }
            }

            onShowContextMenu: {
                if (!internal.webview) {
                    return
                }
                showNavHistory((typeof internal.webview.morphForwardHistoryEntries === "function") ? internal.webview.morphForwardHistoryEntries() : internal.webview.history.forwardItems, forwardButton)
            }
        }

        AddressBar {
            id: addressbar

            fgColor: root.fgColor
            bottomPosition: root.bottomPosition

            focus: true
            isReaderable: !!(tab && tab.isReaderable)
            readerMode: !!(tab && tab.readerMode)
            findInPageMode: findInPageMode
            findController: internal.webview ? internal.webview.findController : null
            certificateErrorsMap: internal.webview ? internal.webview.profile.certificateErrorsMap : ({})
            lastLoadSucceeded: internal.webview ? internal.webview.lastLoadSucceeded : false
            searchTextTimerInterval: 900

            anchors {
                left: parent.left
                // Work around https://launchpad.net/bugs/1546346 by ensuring
                // that the x coordinate of the text field is an integer.
                leftMargin: Math.round(backButton.width + forwardButton.width + units.gu(1))
                right: rightButtonsBar.left
                rightMargin: units.gu(1)
                top: parent.top
                bottom: parent.bottom
            }

            icon: (internal.webview && internal.webview.certificateError) ? "" : tab ? tab.icon : ""

            onValidated: {
                if (!findInPageMode) {
                    var targetUrl = requestedUrl
                    if (UrlUtils.hasCustomScheme(targetUrl) && browser && typeof browser.handleCustomSchemeUrl === "function") {
                        var sourceUrl = internal.webview ? internal.webview.url : ""
                        addressbar.syncTabUrl(sourceUrl)
                        browser.handleCustomSchemeUrl(targetUrl, sourceUrl, true)
                        return
                    }
                    if (browser && browser.settings && browser.settings.setDesktopMode) {
                        var uStr = requestedUrl.toString()
                        var fixed = uStr.replace(/^(https?:\/\/)(?:([a-z]{2,3})\.)?m\./i, function(match, proto, lang) {
                            return lang ? (proto + lang + ".") : proto;
                        })
                        if (fixed !== uStr) {
                            targetUrl = fixed
                        }
                    }
                    if (!tab) {
                        if (browser && typeof browser.openUrlFromAddressBar === "function") {
                            browser.openUrlFromAddressBar(targetUrl)
                        }
                        return
                    }
                    if (!internal.webview && tab && typeof tab.loadSync === "function") {
                        tab.initialUrl = targetUrl
                        tab.loadSync()
                    }
                    if (internal.webview) {
                        internal.webview.forceActiveFocus()
                        if (internal.webview.url.toString() !== targetUrl.toString()) {
                            internal.webview.url = targetUrl
                        }
                    }
                }
            }
            onRequestReload: {
                if (!internal.webview) {
                    if (tab) {
                        tab.reload()
                    }
                    return
                }
                internal.webview.forceActiveFocus()
                if (browser && browser.settings && browser.settings.setDesktopMode && internal.webview && internal.webview.url) {
                    var u = internal.webview.url.toString()
                    var targetUrl = u.replace(/^(https?:\/\/)(?:([a-z]{2,3})\.)?m\./i, function(match, proto, lang) {
                        return lang ? (proto + lang + ".") : proto;
                    })
                    if (targetUrl !== u) {
                        internal.webview.url = targetUrl
                        return
                    }
                }
                internal.webview.reload()
            }
            onRequestReloadAndBypassCache: {
                if (!internal.webview) {
                    if (tab) {
                        tab.reloadAndBypassCache()
                    }
                    return
                }
                internal.webview.forceActiveFocus()
                if (browser && browser.settings && browser.settings.setDesktopMode && internal.webview && internal.webview.url) {
                    var u = internal.webview.url.toString()
                    var targetUrl = u.replace(/^(https?:\/\/)(?:([a-z]{2,3})\.)?m\./i, function(match, proto, lang) {
                        return lang ? (proto + lang + ".") : proto;
                    })
                    if (targetUrl !== u) {
                        internal.webview.url = targetUrl
                        return
                    }
                }
                if (typeof internal.webview.reloadAndBypassCache === "function") {
                    internal.webview.reloadAndBypassCache()
                } else {
                    internal.webview.reload()
                }
            }
            onRequestStop: {
                if (internal.webview) {
                    internal.webview.stop()
                }
            }
            onToggleBookmark: root.toggleBookmark()
            onToggleReaderMode: {
                if (tab) {
                    tab.toggleReaderMode()
                }
            }
            onShowCertificateDetailsRequested: root.showCertificateDetailsRequested()
            onSearchSelectedText: function(query) {
                if (query && query.length > 0 && typeof browser !== "undefined" && browser && typeof browser.searchText === "function") {
                    browser.searchText(query)
                }
            }
            onShareSelectedText: function(txt) {
                if (txt && txt.length > 0 && typeof browser !== "undefined" && browser && typeof browser.shareTextRequested === "function") {
                    browser.shareTextRequested(txt)
                }
            }

            Connections {
                target: tab
                function onUrlChanged() {
                    addressbar.actualUrl = tab.url
                }
            }
        }

        Row {
            id: rightButtonsBar
            spacing: units.dp(2)

            anchors {
                right: parent.right
                top: parent.top
                bottom: parent.bottom
            }

            ChromeButton {
                id: findPreviousButton
                objectName: "findPreviousButton"

                iconName: "up"
                iconSize: units.dp(17)

                height: parent.height
                width: height

                anchors.verticalCenter: parent.verticalCenter

                visible: findInPageMode
                enabled: internal.webview && internal.webview.findController && internal.webview.findController.foundMatch
                onTriggered: internal.webview.findController.previous()
            }

            ChromeButton {
                id: findNextButton
                objectName: "findNextButton"

                iconName: "down"
                iconSize: units.dp(17)

                height: parent.height
                width: height

                anchors.verticalCenter: parent.verticalCenter

                visible: findInPageMode
                enabled: internal.webview && internal.webview.findController && internal.webview.findController.foundMatch
                onTriggered: internal.webview.findController.next()
            }

            ChromeButton {
                id: closeButton
                objectName: "closeButton"

                iconName: "close"
                iconSize: units.dp(15)
                iconColor: root.iconColor

                height: parent.height
                width: height

                anchors.verticalCenter: parent.verticalCenter

                visible: tabListMode

                onTriggered: closeTabRequested()
            }
            
            ChromeButton {
                id: downloadsButton
                objectName: "downloadsButton"

                visible: showDownloadButton && !tabListMode
                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Downloads")
                Accessible.ignored: !visible
                Accessible.onPressAction: toggleDownloads()
                iconName: "save"
                iconSize: units.dp(17)
                iconColor: downloadNotify ? theme.palette.normal.focus : root.iconColor

                height: parent.height
                width: height

                anchors.verticalCenter: parent.verticalCenter

                Connections {
                    target: root

                    function onDownloadNotifyChanged() {
                        if (downloadNotify) {
                            shakeAnimation.start()
                        }
                    }
                }

                Behavior on iconColor {
                    ColorAnimation { duration: MorphAnimation.BriskDuration  }
                }

                SequentialAnimation {
                    id: shakeAnimation

                    loops: 4

                    RotationAnimation {
                        target: downloadsButton
                        direction: RotationAnimation.Counterclockwise
                        to: 350
                        duration: 50
                    }

                    RotationAnimation {
                        target: downloadsButton
                        direction: RotationAnimation.Clockwise
                        to: 10
                        duration: 50
                    }

                    RotationAnimation {
                        target: downloadsButton
                        direction: RotationAnimation.Counterclockwise
                        to: 0
                        duration: 50
                    }
                }

                onTriggered: {
                    toggleDownloads()
                }
            }

            AbstractButton {
                id: tabListButton
                objectName: "tabListButton"

                visible: root.showTabListButton && !tabListMode && !findInPageMode
                enabled: visible
                width: visible ? parent.height : 0
                height: parent.height
                anchors.verticalCenter: parent.verticalCenter

                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Open tabs (%1)").arg(root.tabCount)
                Accessible.ignored: !visible
                Accessible.onPressAction: root.openTabListRequested()

                Rectangle {
                    anchors.centerIn: parent
                    width: units.dp(20)
                    height: units.dp(20)
                    radius: units.dp(4)
                    color: tabListButton.pressed ? theme.palette.selected.background : "transparent"
                    border.width: units.dp(1.5)
                    border.color: root.iconColor

                    Label {
                        anchors.centerIn: parent
                        text: root.tabCount > 99 ? ":D" : String(root.tabCount)
                        font.pixelSize: root.tabCount > 9 ? units.dp(10) : units.dp(11)
                        font.weight: Font.DemiBold
                        color: root.iconColor
                    }
                }

                onTriggered: root.openTabListRequested()
            }

            ChromeButton {
                id: drawerButton
                objectName: "drawerButton"

                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Menu")
                Accessible.onPressAction: trigger()

                iconName: "contextual-menu"
                iconSize: units.dp(18)
                iconColor: root.iconColor

                height: parent.height
                width: height

                anchors.verticalCenter: parent.verticalCenter

                onTriggered: {
                    addressbar.hideSecurityCertificateDetails()
                    if (!internal.openDrawer) {
                        internal.openDrawer = drawerComponent.createObject(chrome)
                        internal.openDrawer.opened = true
                    }
                }
            }
        }
    }

    QtObject {
        id: internal
        property var openDrawer: null
        readonly property var webview: tab ? tab.webview : null
    }

    onTabChanged: addressbar.syncTabUrl(tab ? tab.url : "")

    Component {
        id: drawerComponent

        Item {
            id: drawer
            objectName: "drawer"

            property bool opened: false
            property bool closing: false
            property bool deviceModeExpanded: false
            property int deviceModeRowIndex: -1
            onOpenedChanged: {
                if (!opened) {
                    deviceModeExpanded = false
                    closing = true
                }
            }

            anchors {
                right: parent.right
                rightMargin: units.dp(6)
            }
            y: root.bottomPosition ? (-height - units.dp(4)) : (parent.height + units.dp(2))
            width: units.gu(26)
            height: actionsListView.height + units.dp(8)
            clip: actionsListView.y != units.dp(4)

            InverseMouseArea {
                anchors.fill: parent
                enabled: drawer.opened
                onPressed: drawer.opened = false
            }

            Rectangle {
                anchors.fill: parent
                radius: units.dp(6)
                color: theme.palette.normal.overlay
                border.width: units.dp(1)
                border.color: theme.dark ? "#545454" : "#C4C8CE"
            }

            ListView {
                id: actionsListView

                anchors {
                    left: parent.left
                    right: parent.right
                    leftMargin: units.dp(4)
                    rightMargin: units.dp(4)
                }
                height: Math.min(_contentHeight, Math.max(0, availableHeight - units.dp(16)))
                // avoid a binding loop
                property real _contentHeight: 0
                onContentHeightChanged: {
                    _contentHeight = contentHeight
                    if (drawer.deviceModeExpanded && drawer.deviceModeRowIndex >= 0) {
                        Qt.callLater(function() {
                            if (drawer && drawer.opened && drawer.deviceModeExpanded) {
                                actionsListView.positionViewAtIndex(drawer.deviceModeRowIndex, ListView.Contain)
                            }
                        })
                    }
                }

                readonly property real closedY: root.bottomPosition ? height : -height
                y: drawer.opened ? units.dp(4) : closedY
                Behavior on y { MorphNumberAnimation {} }
                onYChanged: {
                    if (drawer.closing && (y == closedY)) {
                        drawer.destroy()
                    }
                }

                clip: true

                model: drawerActions

                delegate: Item {
                    id: drawerDelegate
                    readonly property var act: modelData
                    readonly property bool isDeviceModeItem: act && act.objectName === "desktopmode"
                    readonly property int rowIndex: index
                    width: actionsListView.width
                    visible: act ? act.enabled : false
                    height: !visible ? 0 : (isDeviceModeItem ? (deviceModeLoader.item ? deviceModeLoader.item.implicitHeight : units.dp(36)) : units.dp(36))

                    AbstractButton {
                        visible: !drawerDelegate.isDeviceModeItem
                        objectName: drawerDelegate.isDeviceModeItem ? "" : (drawerDelegate.act ? drawerDelegate.act.objectName : "")
                        Accessible.role: Accessible.MenuItem
                        Accessible.name: drawerDelegate.act ? drawerDelegate.act.text : ""
                        Accessible.ignored: !drawer.opened || !visible
                        Accessible.onPressAction: {
                            drawer.opened = false
                            trigger()
                        }
                        anchors.fill: parent
                        action: drawerDelegate.isDeviceModeItem ? null : drawerDelegate.act
                        onClicked: drawer.opened = false

                        Icon {
                            id: actionIcon
                            anchors {
                                left: parent.left
                                leftMargin: units.dp(10)
                                verticalCenter: parent.verticalCenter
                            }
                            width: units.dp(16)
                            height: width

                            source: drawerDelegate.act ? drawerDelegate.act.iconSource : ""
                            color: root.fgColor
                        }

                        Label {
                            anchors {
                                left: actionIcon.right
                                leftMargin: units.dp(12)
                                verticalCenter: parent.verticalCenter
                                right: parent.right
                                rightMargin: units.dp(10)
                            }
                            text: drawerDelegate.act ? drawerDelegate.act.text : ""
                            textSize: Label.Small
                            color: root.fgColor
                            elide: Text.ElideRight
                        }
                    }

                    Loader {
                        id: deviceModeLoader
                        active: drawerDelegate.isDeviceModeItem
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                        }
                        sourceComponent: Column {
                            width: parent ? parent.width : actionsListView.width
                            spacing: units.dp(2)
                            bottomPadding: drawer.deviceModeExpanded ? units.dp(4) : 0

                            Item {
                                id: deviceModeHeader
                                objectName: "drawerDeviceModeDropdown"
                                width: parent.width
                                height: units.dp(36)

                                readonly property string activeLabel: root.deviceMode === "mobile"
                                    ? i18n.tr("Mobile")
                                    : (root.deviceMode === "tablet" ? i18n.tr("Tablet") : i18n.tr("Desktop"))
                                readonly property string activeIcon: root.deviceMode === "mobile"
                                    ? "phone"
                                    : (root.deviceMode === "tablet" ? "tablet" : "computer")

                                Accessible.role: Accessible.ComboBox
                                Accessible.name: i18n.tr("Mode: %1").arg(activeLabel)
                                Accessible.onPressAction: {
                                    drawer.deviceModeRowIndex = drawerDelegate.rowIndex
                                    drawer.deviceModeExpanded = !drawer.deviceModeExpanded
                                    if (drawer.deviceModeExpanded) {
                                        Qt.callLater(function() {
                                            if (drawer && drawer.opened && drawer.deviceModeExpanded) {
                                                actionsListView.positionViewAtIndex(drawerDelegate.rowIndex, ListView.Contain)
                                            }
                                        })
                                    }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    radius: units.dp(4)
                                    color: deviceModeHeaderMouse.containsMouse || drawer.deviceModeExpanded
                                           ? (theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))
                                           : "transparent"
                                }

                                Icon {
                                    id: dmHeaderIcon
                                    anchors {
                                        left: parent.left
                                        leftMargin: units.dp(10)
                                        verticalCenter: parent.verticalCenter
                                    }
                                    width: units.dp(16)
                                    height: width
                                    name: deviceModeHeader.activeIcon
                                    color: root.fgColor
                                }

                                Label {
                                    anchors {
                                        left: dmHeaderIcon.right
                                        leftMargin: units.dp(12)
                                        right: dmChevron.left
                                        rightMargin: units.dp(6)
                                        verticalCenter: parent.verticalCenter
                                    }
                                    text: i18n.tr("Mode: %1").arg(deviceModeHeader.activeLabel)
                                    textSize: Label.Small
                                    color: root.fgColor
                                    elide: Text.ElideRight
                                }

                                Icon {
                                    id: dmChevron
                                    anchors {
                                        right: parent.right
                                        rightMargin: units.dp(10)
                                        verticalCenter: parent.verticalCenter
                                    }
                                    width: units.dp(14)
                                    height: width
                                    name: "dropdown-menu"
                                    color: theme.palette.normal.backgroundSecondaryText
                                    rotation: drawer.deviceModeExpanded ? 180 : 0
                                }

                                MouseArea {
                                    id: deviceModeHeaderMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        drawer.deviceModeRowIndex = drawerDelegate.rowIndex
                                        drawer.deviceModeExpanded = !drawer.deviceModeExpanded
                                        if (drawer.deviceModeExpanded) {
                                            Qt.callLater(function() {
                                                if (drawer && drawer.opened && drawer.deviceModeExpanded) {
                                                    actionsListView.positionViewAtIndex(drawerDelegate.rowIndex, ListView.Contain)
                                                }
                                            })
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                id: deviceModeDropdownBox
                                objectName: "drawerDeviceModeList"
                                visible: drawer.deviceModeExpanded
                                width: parent.width - units.dp(12)
                                anchors.horizontalCenter: parent.horizontalCenter
                                height: visible ? (deviceModeOptionsCol.implicitHeight + units.dp(4)) : 0
                                radius: units.dp(5)
                                color: theme.palette.normal.field
                                border.width: units.dp(1)
                                border.color: theme.dark ? "#525252" : "#C4C8CE"
                                clip: true

                                Column {
                                    id: deviceModeOptionsCol
                                    anchors {
                                        left: parent.left
                                        right: parent.right
                                        top: parent.top
                                        margins: units.dp(2)
                                    }

                                    Repeater {
                                        model: [
                                            { mode: "mobile",  label: i18n.tr("Mobile"),  icon: "phone" },
                                            { mode: "tablet",  label: i18n.tr("Tablet"),  icon: "tablet" },
                                            { mode: "desktop", label: i18n.tr("Desktop"), icon: "computer" }
                                        ]

                                        Item {
                                            id: dmOptItem
                                            objectName: "drawerDeviceMode_" + modelData.mode
                                            readonly property bool selected: root.deviceMode === modelData.mode
                                            width: deviceModeOptionsCol.width
                                            height: units.dp(34)

                                            Accessible.role: Accessible.MenuItem
                                            Accessible.name: modelData.label
                                            Accessible.checked: selected
                                            Accessible.onPressAction: {
                                                root.deviceModeSelected(modelData.mode)
                                                drawer.deviceModeExpanded = false
                                                drawer.opened = false
                                            }

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: units.dp(4)
                                                color: dmOptItem.selected
                                                       ? theme.palette.selected.background
                                                       : (dmOptMouse.containsMouse
                                                          ? (theme.dark ? Qt.rgba(1, 1, 1, 0.08) : "#EBF4FC")
                                                          : "transparent")
                                            }

                                            Icon {
                                                id: dmOptIcon
                                                anchors {
                                                    left: parent.left
                                                    leftMargin: units.dp(8)
                                                    verticalCenter: parent.verticalCenter
                                                }
                                                width: units.dp(15)
                                                height: width
                                                name: modelData.icon
                                                color: theme.palette.normal.fieldText
                                            }

                                            Label {
                                                anchors {
                                                    left: dmOptIcon.right
                                                    leftMargin: units.dp(10)
                                                    right: dmOptTick.visible ? dmOptTick.left : parent.right
                                                    rightMargin: units.dp(6)
                                                    verticalCenter: parent.verticalCenter
                                                }
                                                text: modelData.label
                                                textSize: Label.Small
                                                font.weight: dmOptItem.selected ? Font.DemiBold : Font.Normal
                                                color: theme.palette.normal.fieldText
                                                elide: Text.ElideRight
                                            }

                                            Icon {
                                                id: dmOptTick
                                                visible: dmOptItem.selected
                                                anchors {
                                                    right: parent.right
                                                    rightMargin: units.dp(8)
                                                    verticalCenter: parent.verticalCenter
                                                }
                                                width: units.dp(14)
                                                height: width
                                                name: "tick"
                                                color: theme.palette.normal.focus
                                            }

                                            MouseArea {
                                                id: dmOptMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                onClicked: {
                                                    root.deviceModeSelected(modelData.mode)
                                                    drawer.deviceModeExpanded = false
                                                    drawer.opened = false
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
