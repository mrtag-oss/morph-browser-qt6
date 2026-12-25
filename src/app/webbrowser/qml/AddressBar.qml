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
import webbrowsercommon.private 0.1
import ".."

FocusScope {
    id: addressbar

    property alias icon: favicon.source
    property bool incognito: false
    property string text
    property int searchTextTimerInterval: 0
    property bool bookmarked: false
    signal toggleBookmark()
    property url requestedUrl
    property url actualUrl
    readonly property string actualScheme: UrlUtils.extractScheme(actualUrl)
    signal validated()
    property bool loading
    signal requestReload()
    signal requestReloadAndBypassCache()
    signal requestStop()
    property string searchUrl
    property bool canSimplifyText: true
    property bool editing: false
    property bool bottomPosition: false
    property bool mobileSelectionMode: false
    property real oskHeight: 0
    property bool showFavicon: true
    property bool findInPageMode: false
    property bool tabListMode: false
    property bool contextMenuVisible: addressBarContextMenu.visible
    property var findController: null
    property color fgColor: theme.palette.normal.baseText
    signal searchSelectedText(string query)
    signal shareSelectedText(string text)

    property bool isReaderable: false
    property bool readerMode: false
    signal toggleReaderMode()
    signal showCertificateDetailsRequested()
    property var certificateErrorsMap: null
    property bool lastLoadSucceeded
    readonly property bool hasSecurityError: (actualScheme === "https") && (certificateErrorsMap[UrlUtils.extractHost(actualUrl)] !== undefined)
    // is mixed content (https page loads http elements) blocked ? If not how to check it ?
    // show a warning for http / ftp pages ?
    //readonly property bool hasSecurityWarning: (actualScheme === "http" || actualScheme === "ftp")
    readonly property bool hasSecurityWarning: false

    readonly property Item bookmarkTogglePlaceHolder: bookmarkTogglePlaceHolderItem

    // XXX: for testing purposes only, do not use to modify the
    // contents/behaviour of the internals of the component.
    readonly property Item __textField: textField
    readonly property Item __actionButton: action
    readonly property Item __bookmarkToggle: bookmarkToggle

    function selectAll() {
        textField.selectAll()
    }

    function focusInput() {
        textField.forceActiveFocus()
    }

    Binding {
        target: findController
        property: "searchText"
        value: findInPageMode ? textField.text : ""
    }

    Timer {
        id: searchTextTimer
        onTriggered: (addressbar.text = textField.text)
        interval: addressbar.searchTextTimerInterval
    }

    TextField {
        id: textField
        objectName: "addressBarTextField"
        popover: Qt.resolvedUrl("../TextInputContextMenu.qml")
        mobileSelectionMode: addressbar.mobileSelectionMode
        suppressDefaultPopover: true
        mobileHandleDragging: mobileSel.draggingHandle

        anchors.fill: parent

        onTextChanged: {
           if (mobileSel.manualMenu) {
             mobileSel.manualMenu = false;
           }
           if (editing) {
             addressbar.text = "";
             searchTextTimer.restart();
           }
           else if (!findInPageMode) {
             addressbar.text = textField.text;
           }
           if (addressbar.mobileSelectionMode && textField.activeFocus) {
             Qt.callLater(mobileSel.syncGeometry);
           }
        }

        onSelectedTextChanged: {
           if (!addressbar.mobileSelectionMode) {
             return;
           }
           if (selectedText.length > 0) {
             mobileSel.dismissed = false;
             mobileSel.showMoreActions = false;
             mobileSel.manualMenu = false;
             mobileSel.refreshClipboard();
             Qt.callLater(mobileSel.syncGeometry);
           } else {
             mobileSel.showMoreActions = false;
             if (!mobileSel.manualMenu) {
               mobileSel.dismissed = false;
             }
             Qt.callLater(mobileSel.syncGeometry);
           }
        }

        onSelectionStartChanged: if (addressbar.mobileSelectionMode && textField.activeFocus) Qt.callLater(mobileSel.syncGeometry)
        onSelectionEndChanged: if (addressbar.mobileSelectionMode && textField.activeFocus) Qt.callLater(mobileSel.syncGeometry)
        onCursorRectangleChanged: if (addressbar.mobileSelectionMode && textField.activeFocus) Qt.callLater(mobileSel.syncGeometry)

        onActiveFocusChanged: {
           if (!activeFocus) {
             mobileSel.reset();
           } else if (addressbar.mobileSelectionMode) {
             mobileSel.refreshClipboard();
             Qt.callLater(mobileSel.syncGeometry);
           }
        }

        onMobilePressAndHold: function(pos, fromTouch) {
           if (!addressbar.mobileSelectionMode) {
             return;
           }
           mobileSel.dismissed = false;
           mobileSel.showMoreActions = false;
           mobileSel.manualMenu = (textField.selectedText.length === 0);
           mobileSel.refreshClipboard();
           Qt.callLater(mobileSel.syncGeometry);
        }

        primaryItem: Item {
            id: icons

            width: iconsRow.anyIconVisible ? iconsRow.width + units.gu(1) : 0
            height: units.gu(2)
            visible: !findInPageMode

            Row {
                id: iconsRow
                property bool anyIconVisible: favicon.visible || action.visible ||
                                              secure.visible || insecure.visible ||
                                              securityAlert.visible
                spacing: units.gu(1)
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    horizontalCenter: parent.horizontalCenter
                }

                Favicon {
                    id: favicon
                    shouldCache: !addressbar.incognito
                    anchors.verticalCenter: parent.verticalCenter
                    visible: showFavicon && internal.idle && addressbar.actualUrl.toString() &&
                             !internal.securityWarning && !internal.securityError
                }

                Icon {
                    id: action

                    height: parent.height
                    width: height

                    visible: addressbar.editing || addressbar.loading || !addressbar.text

                    enabled: addressbar.text
                    opacity: enabled ? 1.0 : 0.3
                    asynchronous: true

                    readonly property bool reload: addressbar.activeFocus && addressbar.text &&
                                                   (addressbar.text == addressbar.actualUrl)
                    readonly property bool looksLikeAUrl: UrlUtils.looksLikeAUrl(addressbar.text.trim())

                    name: addressbar.loading ? "stop" :
                          reload ? "reload" :
                          looksLikeAUrl ? "stock_website" : "search"
                    color: addressbar.fgColor

                    MouseArea {
                        objectName: "actionButton"
                        acceptedButtons: Qt.LeftButton | Qt.RightButton

                        function triggerAction(bypassCache) {
                            if (addressbar.loading) {
                                addressbar.requestStop()
                            } else if (action.reload) {
                                if (bypassCache) {
                                    addressbar.requestReloadAndBypassCache()
                                } else {
                                    addressbar.requestReload()
                                }
                            } else {
                                textField.accepted()
                            }
                        }

                        anchors {
                            fill: parent
                            margins: -units.gu(1)
                        }

                        Accessible.role: Accessible.Button
                        Accessible.name: addressbar.loading ? i18n.tr("Stop")
                                       : action.reload ? i18n.tr("Reload")
                                       : action.looksLikeAUrl ? i18n.tr("Go")
                                       : i18n.tr("Search")
                        Accessible.onPressAction: triggerAction(false)

                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                if (!addressbar.loading && action.reload) {
                                    PopupUtils.open(reloadMenuComponent, action)
                                }
                                return
                            }
                            triggerAction(!!(mouse.modifiers & Qt.ShiftModifier))
                        }
                        onPressAndHold: {
                            if (!addressbar.loading && action.reload) {
                                PopupUtils.open(reloadMenuComponent, action)
                            }
                        }
                    }

                    Component {
                        id: reloadMenuComponent
                        ActionSelectionPopover {
                            objectName: "addressBarReloadMenu"
                            grabDismissAreaEvents: true
                            actions: ActionList {
                                Action {
                                    objectName: "addressBarReloadMenu.reload"
                                    text: i18n.tr("Reload")
                                    onTriggered: addressbar.requestReload()
                                }
                                Action {
                                    objectName: "addressBarReloadMenu.reloadBypassCache"
                                    text: i18n.tr("Reload without cache")
                                    onTriggered: addressbar.requestReloadAndBypassCache()
                                }
                            }
                        }
                    }
                }

                Icon {
                    id: secure
                    name: "network-secure"
                    color: addressbar.fgColor
                    height: parent.height
                    width: height
                    visible: internal.idle && internal.secureConnection
                    asynchronous: true
                }

                Image {
                    id: insecure
                    source: "assets/broken_lock@27.png"
                    scale: units.gridUnit / 27
                    height: parent.height
                    fillMode: Image.PreserveAspectFit
                    visible: internal.idle && internal.securityError
                    asynchronous: true
                }

                Icon {
                    id: securityAlert
                    name: "security-alert"
                    color: addressbar.fgColor
                    height: parent.height
                    width: height
                    visible: internal.idle && internal.securityWarning
                    asynchronous: true
                }
            }

            Item {
                id: certificatePopoverPositioner
                anchors {
                    top: iconsRow.top
                    bottom: iconsRow.bottom
                    left: iconsRow.left
                }
                width: units.gu(2)
            }

            MouseArea {
                objectName: "securityCertificateButton"
                enabled: internal.idle
                cursorShape: (internal.secureConnection || internal.securityError) ? Qt.PointingHandCursor : Qt.ArrowCursor
                anchors {
                    left: iconsRow.left
                    leftMargin: -units.gu(1)
                    right: iconsRow.right
                    verticalCenter: parent.verticalCenter
                }
                height: textField.height

                Accessible.role: Accessible.Button
                Accessible.name: i18n.tr("Certificate details")
                Accessible.ignored: !(internal.idle && (internal.secureConnection || internal.securityError))
                Accessible.onPressAction: {
                    if (internal.securityCertificateDetails) {
                        addressbar.hideSecurityCertificateDetails()
                    } else if (internal.secureConnection || internal.securityError) {
                        addressbar.showSecurityCertificateDetails()
                    }
                }

                onClicked: {
                    if (internal.securityCertificateDetails) {
                        addressbar.hideSecurityCertificateDetails()
                    } else if (internal.secureConnection || internal.securityError) {
                        addressbar.showSecurityCertificateDetails()
                    }
                }
            }
        }

        secondaryItem: Row {
            height: textField.height
            id: secondaryIconsRow
            MouseArea {
                id: readerToggle
                objectName: "readerToggle"

                height: parent.height
                width: visible ? height : 0

                visible: bookmarkToggle.visible && isReaderable

                Icon {
                    height: parent.height - units.gu(2)
                    width: height
                    anchors.centerIn: parent

                    name: "stock_ebook"
                    color: readerMode ? theme.palette.normal.focus : addressbar.fgColor
                }

                onClicked: addressbar.toggleReaderMode()

                Item {
                    id: readerTogglePlaceHolderItem
                    anchors.fill: parent
                }
            }
            MouseArea {
                id: bookmarkToggle
                objectName: "bookmarkToggle"

                height: parent.height
                width: visible ? height : 0

                visible: !findInPageMode && internal.idle && addressbar.actualUrl.toString()

                Accessible.role: Accessible.Button
                Accessible.name: addressbar.bookmarked ? i18n.tr("Remove bookmark") : i18n.tr("Bookmark this page")
                Accessible.onPressAction: addressbar.toggleBookmark()

                Icon {
                    height: parent.height - units.gu(2)
                    width: height
                    anchors.centerIn: parent

                    name: addressbar.bookmarked ? "starred" : "non-starred"
                    color: addressbar.bookmarked ? theme.palette.normal.focus : addressbar.fgColor
                }

                onClicked: addressbar.toggleBookmark()

                Item {
                    id: bookmarkTogglePlaceHolderItem
                    anchors.fill: parent
                }
            }
        }

        font.pixelSize: FontUtils.sizeToPixels("small")
        color: addressbar.fgColor
        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText

        placeholderText: findInPageMode ? i18n.tr("find in page")
                                        : i18n.tr("search or enter an address")

        // Work around the "fix" for http://pad.lv/1089370 which
        // unsets focus on the TextField when it becomes invisible
        // (to ensure the OSK is hidden).
        focus: true
        onVisibleChanged: {
            if (visible) {
                focus = true
            }
        }

        highlighted: true

        onAccepted: if (!internal.idle) internal.validate()

        Keys.onReturnPressed: {

            if (!findInPageMode) {
                accepted()
            } else if (event.modifiers & Qt.ShiftModifier) {
                addressbar.findController.previous()
            } else {
                addressbar.findController.next()
            }
        }
    }

    // Make sure that all the text is selected at the first click
    MouseArea {
        anchors {
            fill: parent
            leftMargin: icons.width
            rightMargin: secondaryIconsRow.width
        }

        enabled: !addressbar.activeFocus

        onClicked: {
            textField.forceActiveFocus();
            textField.selectAll();
            Qt.inputMethod.show();
        }
        onPressAndHold: {
            if (addressbar.mobileSelectionMode) {
                textField.forceActiveFocus();
                if (textField.text.length > 0) {
                    textField.selectAll();
                    mobileSel.manualMenu = false;
                } else {
                    mobileSel.manualMenu = true;
                }
                mobileSel.dismissed = false;
                mobileSel.showMoreActions = false;
                mobileSel.refreshClipboard();
                Qt.callLater(mobileSel.syncGeometry);
            } else if (addressBarContextMenu.visible) {
                textField.forceActiveFocus();
                textField.selectAll();
            } else {
                addressBarContextMenu.visible = true;
                addressBarContextMenu.forceActiveFocus();
            }
        }
    }

    onMobileSelectionModeChanged: {
        if (!mobileSelectionMode) {
            mobileSel.reset();
        } else if (textField.activeFocus && textField.selectedText.length > 0) {
            mobileSel.dismissed = false;
            mobileSel.refreshClipboard();
            Qt.callLater(mobileSel.syncGeometry);
        }
    }
    onBottomPositionChanged: if (mobileSelectionOverlay.overlayActive) Qt.callLater(mobileSel.syncGeometry)
    onOskHeightChanged: if (mobileSelectionOverlay.overlayActive) Qt.callLater(mobileSel.syncGeometry)
    onWidthChanged: if (mobileSelectionOverlay.overlayActive) Qt.callLater(mobileSel.syncGeometry)
    onXChanged: if (mobileSelectionOverlay.overlayActive) Qt.callLater(mobileSel.syncGeometry)
    onYChanged: if (mobileSelectionOverlay.overlayActive) Qt.callLater(mobileSel.syncGeometry)

    QtObject {
        id: mobileSel
        readonly property bool hasSelection: textField.selectedText.length > 0
        property bool manualMenu: false
        property bool dismissed: false
        property bool showMoreActions: false
        property bool draggingHandle: false
        property string clipboardText: ""
        readonly property bool canPaste: !textField.readOnly && (textField.canPaste || clipboardText.length > 0)

        property real startX: 0
        property real endX: 0
        property real selTop: 0
        property real selBottom: 0
        property real selMidY: 0
        property real fieldTop: 0
        property real fieldBottom: 0
        property rect bounds: Qt.rect(0, 0, 1, 1)

        function reset() {
            manualMenu = false;
            dismissed = false;
            showMoreActions = false;
            draggingHandle = false;
        }

        function refreshClipboard() {
            clipboardText = (Clipboard.data && Clipboard.data.text) ? Clipboard.data.text : "";
        }

        function syncGeometry() {
            if (!addressbar.mobileSelectionMode || !textField || !textField.visible || !mobileSelectionOverlay.overlayActive) {
                return;
            }
            var visLeftLocal = textField.leftPadding;
            var visRightLocal = Math.max(visLeftLocal + 1, textField.width - textField.rightPadding);
            var fTopPt = textField.mapToItem(mobileSelectionOverlay, 0, 0);
            var fBotPt = textField.mapToItem(mobileSelectionOverlay, textField.width, textField.height);
            fieldTop = fTopPt.y;
            fieldBottom = fBotPt.y;

            if (textField.selectedText.length > 0) {
                var sStart = Math.min(textField.selectionStart, textField.selectionEnd);
                var sEnd = Math.max(textField.selectionStart, textField.selectionEnd);
                var rStart = textField.positionToRectangle(sStart);
                var rEnd = textField.positionToRectangle(sEnd);
                // Qt 6 QQuickTextInput::positionToRectangle() is relative to the padded
                // content rect, while cursorRectangle and positionAt() use item coordinates.
                var cRect = textField.cursorRectangle;
                var pCur = textField.positionToRectangle(textField.cursorPosition);
                var padOffX = cRect.x - pCur.x;
                var padOffY = cRect.y - pCur.y;
                var sxLocal = Math.max(visLeftLocal, Math.min(visRightLocal, rStart.x + padOffX));
                var exLocal = Math.max(visLeftLocal, Math.min(visRightLocal, rEnd.x + padOffX));
                var topLocal = Math.min(rStart.y, rEnd.y) + padOffY;
                var botLocal = Math.max(rStart.y + rStart.height, rEnd.y + rEnd.height) + padOffY;
                if (botLocal <= topLocal) {
                    topLocal = textField.topPadding;
                    botLocal = Math.max(topLocal + 1, textField.height - textField.bottomPadding);
                }
                var pStartTop = textField.mapToItem(mobileSelectionOverlay, sxLocal, topLocal);
                var pStartBot = textField.mapToItem(mobileSelectionOverlay, sxLocal, botLocal);
                var pEndBot = textField.mapToItem(mobileSelectionOverlay, exLocal, botLocal);
                startX = pStartBot.x;
                endX = pEndBot.x;
                selTop = pStartTop.y;
                selBottom = pStartBot.y;
                selMidY = (selTop + selBottom) / 2;
                var minX = Math.min(startX, endX);
                var maxX = Math.max(startX, endX);
                bounds = Qt.rect(minX, selTop, Math.max(1, maxX - minX), Math.max(1, selBottom - selTop));
            } else {
                var cr = textField.cursorRectangle;
                var cxLocal = Math.max(visLeftLocal, Math.min(visRightLocal, cr.x));
                var cTopLocal = cr.height > 0 ? cr.y : textField.topPadding;
                var cBotLocal = cr.height > 0 ? (cr.y + cr.height) : Math.max(cTopLocal + 1, textField.height - textField.bottomPadding);
                var pTop = textField.mapToItem(mobileSelectionOverlay, cxLocal, cTopLocal);
                var pBot = textField.mapToItem(mobileSelectionOverlay, cxLocal, cBotLocal);
                startX = pBot.x;
                endX = pBot.x;
                selTop = pTop.y;
                selBottom = pBot.y;
                selMidY = (selTop + selBottom) / 2;
                bounds = Qt.rect(pTop.x, selTop, 1, Math.max(1, selBottom - selTop));
            }
        }
    }

    Timer {
        id: mobileSelectionSyncTimer
        interval: 60
        repeat: true
        running: mobileSelectionOverlay.overlayActive
        onTriggered: mobileSel.syncGeometry()
    }

    // Mobile-mode blue teardrop selection handles & floating white pill toolbar
    // Parented to the window root item while active so Chrome / suggestionsList never clip or cover it.
    Item {
        id: mobileSelectionOverlay
        objectName: "addressBarMobileSelectionOverlay"
        readonly property bool overlayActive: addressbar.mobileSelectionMode
                                              && addressbar.visible
                                              && textField.activeFocus
                                              && !mobileSel.dismissed
                                              && (mobileSel.hasSelection || mobileSel.manualMenu)
        parent: overlayActive ? (QuickUtils.rootItem(addressbar) || addressbar) : addressbar
        anchors.fill: parent
        z: 200
        visible: overlayActive

        readonly property real availBottom: height - Math.max(0, addressbar.oskHeight)
        readonly property bool handlesAbove: mobileSel.hasSelection && ((availBottom - mobileSel.selBottom) < units.dp(26))

        onParentChanged: if (overlayActive) Qt.callLater(mobileSel.syncGeometry)
        onVisibleChanged: if (visible) Qt.callLater(mobileSel.syncGeometry)
        onWidthChanged: if (overlayActive) Qt.callLater(mobileSel.syncGeometry)
        onHeightChanged: if (overlayActive) Qt.callLater(mobileSel.syncGeometry)

        // Left blue teardrop handle
        Item {
            id: addressBarLeftHandle
            objectName: "addressBarLeftSelectionHandle"
            visible: mobileSelectionOverlay.overlayActive && mobileSel.hasSelection
            width: units.dp(22)
            height: units.dp(22)
            x: Math.round(Math.max(units.dp(2), Math.min(mobileSelectionOverlay.width - width - units.dp(2), mobileSel.startX - width)))
            y: Math.round(mobileSelectionOverlay.handlesAbove
                          ? (mobileSel.selTop - height + units.dp(2))
                          : (mobileSel.selBottom - units.dp(2)))
            z: 1

            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: "#0B57D0"
                antialiasing: true
            }
            Rectangle {
                width: parent.width / 2
                height: parent.height / 2
                anchors.right: parent.right
                y: mobileSelectionOverlay.handlesAbove ? (parent.height / 2) : 0
                color: "#0B57D0"
                antialiasing: true
            }

            MouseArea {
                id: addressBarLeftHandleMouseArea
                anchors.fill: parent
                anchors.margins: -units.dp(6)
                preventStealing: true
                property real offsetX: 0
                property int anchorPos: 0
                onPressed: function(mouse) {
                    var p = mapToItem(mobileSelectionOverlay, mouse.x, mouse.y);
                    offsetX = p.x - mobileSel.startX;
                    anchorPos = Math.max(textField.selectionStart, textField.selectionEnd);
                    mobileSel.draggingHandle = true;
                    mouse.accepted = true;
                }
                onPositionChanged: function(mouse) {
                    if (!pressed) return;
                    var p = mapToItem(mobileSelectionOverlay, mouse.x, mouse.y);
                    var tfPt = textField.mapFromItem(mobileSelectionOverlay, p.x - offsetX, mobileSel.selMidY);
                    var newPos = textField.positionAt(tfPt.x, tfPt.y);
                    if (newPos >= anchorPos) {
                        newPos = Math.max(0, anchorPos - 1);
                    }
                    textField.select(anchorPos, newPos);
                    mobileSel.syncGeometry();
                }
                onReleased: {
                    mobileSel.draggingHandle = false;
                    mobileSel.refreshClipboard();
                    mobileSel.syncGeometry();
                }
                onCanceled: {
                    mobileSel.draggingHandle = false;
                    mobileSel.syncGeometry();
                }
            }
        }

        // Right blue teardrop handle
        Item {
            id: addressBarRightHandle
            objectName: "addressBarRightSelectionHandle"
            visible: mobileSelectionOverlay.overlayActive && mobileSel.hasSelection
            width: units.dp(22)
            height: units.dp(22)
            x: Math.round(Math.max(units.dp(2), Math.min(mobileSelectionOverlay.width - width - units.dp(2), mobileSel.endX)))
            y: Math.round(mobileSelectionOverlay.handlesAbove
                          ? (mobileSel.selTop - height + units.dp(2))
                          : (mobileSel.selBottom - units.dp(2)))
            z: 1

            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: "#0B57D0"
                antialiasing: true
            }
            Rectangle {
                width: parent.width / 2
                height: parent.height / 2
                anchors.left: parent.left
                y: mobileSelectionOverlay.handlesAbove ? (parent.height / 2) : 0
                color: "#0B57D0"
                antialiasing: true
            }

            MouseArea {
                id: addressBarRightHandleMouseArea
                anchors.fill: parent
                anchors.margins: -units.dp(6)
                preventStealing: true
                property real offsetX: 0
                property int anchorPos: 0
                onPressed: function(mouse) {
                    var p = mapToItem(mobileSelectionOverlay, mouse.x, mouse.y);
                    offsetX = p.x - mobileSel.endX;
                    anchorPos = Math.min(textField.selectionStart, textField.selectionEnd);
                    mobileSel.draggingHandle = true;
                    mouse.accepted = true;
                }
                onPositionChanged: function(mouse) {
                    if (!pressed) return;
                    var p = mapToItem(mobileSelectionOverlay, mouse.x, mouse.y);
                    var tfPt = textField.mapFromItem(mobileSelectionOverlay, p.x - offsetX, mobileSel.selMidY);
                    var newPos = textField.positionAt(tfPt.x, tfPt.y);
                    if (newPos <= anchorPos) {
                        newPos = Math.min(textField.length, anchorPos + 1);
                    }
                    textField.select(anchorPos, newPos);
                    mobileSel.syncGeometry();
                }
                onReleased: {
                    mobileSel.draggingHandle = false;
                    mobileSel.refreshClipboard();
                    mobileSel.syncGeometry();
                }
                onCanceled: {
                    mobileSel.draggingHandle = false;
                    mobileSel.syncGeometry();
                }
            }
        }

        // Floating white pill selection toolbar matching web page mobile selection
        Item {
            id: addressBarSelectionPill
            objectName: "addressBarTouchSelectionActions"
            readonly property bool hasAnyAction: mobileSel.hasSelection || mobileSel.canPaste || textField.length > 0
            visible: mobileSelectionOverlay.overlayActive && !mobileSel.draggingHandle && hasAnyAction
            z: 2
            readonly property int horizontalPadding: units.dp(10)
            width: addressBarPillRow.width + horizontalPadding * 2
            height: units.dp(42)

            readonly property real spacing: units.dp(8)
            readonly property real handleHeight: units.dp(22)
            readonly property real topClearanceY: mobileSelectionOverlay.handlesAbove
                ? Math.min(mobileSel.fieldTop, mobileSel.selTop - handleHeight)
                : mobileSel.fieldTop
            readonly property real bottomClearanceY: (!mobileSelectionOverlay.handlesAbove && mobileSel.hasSelection)
                ? Math.max(mobileSel.fieldBottom, mobileSel.selBottom + handleHeight)
                : mobileSel.fieldBottom
            readonly property bool preferAbove: addressbar.bottomPosition || mobileSelectionOverlay.handlesAbove
            readonly property bool fitsAbove: (topClearanceY - height - spacing) >= units.dp(6)
            readonly property bool fitsBelow: (bottomClearanceY + spacing + height) <= (mobileSelectionOverlay.availBottom - units.dp(6))

            readonly property real xCentered: mobileSel.bounds.x + (mobileSel.bounds.width - width) / 2
            x: Math.round(Math.max(units.dp(8), Math.min(mobileSelectionOverlay.width - width - units.dp(8), xCentered)))
            y: Math.round(
                   (preferAbove && fitsAbove) ? (topClearanceY - height - spacing)
                 : (!preferAbove && fitsBelow) ? (bottomClearanceY + spacing)
                 : fitsAbove ? (topClearanceY - height - spacing)
                 : fitsBelow ? (bottomClearanceY + spacing)
                 : Math.max(units.dp(6), Math.min(mobileSelectionOverlay.availBottom - height - units.dp(6), topClearanceY - height - spacing))
               )

            // Soft multi-layer elevation shadow behind the pill
            Rectangle {
                anchors.fill: addressBarPillBg
                anchors.margins: -units.dp(2.5)
                anchors.topMargin: -units.dp(0.5)
                anchors.bottomMargin: -units.dp(3.5)
                radius: height / 2
                color: "#0A000000"
                antialiasing: true
            }
            Rectangle {
                anchors.fill: addressBarPillBg
                anchors.margins: -units.dp(1)
                anchors.topMargin: 0
                anchors.bottomMargin: -units.dp(2)
                radius: height / 2
                color: "#12000000"
                antialiasing: true
            }

            Rectangle {
                id: addressBarPillBg
                anchors.fill: parent
                radius: height / 2
                color: "#FFFFFF"
                border.width: units.dp(1)
                border.color: "#0E000000"
                antialiasing: true
            }

            MouseArea {
                anchors.fill: parent
                preventStealing: true
                onPressed: function(mouse) { mouse.accepted = true; }
                onClicked: {}
            }

            Row {
                id: addressBarPillRow
                x: parent.horizontalPadding
                anchors.verticalCenter: parent.verticalCenter
                height: parent.height
                spacing: units.dp(2)

                Repeater {
                    model: addressBarMobileSelectionActions.children
                    Item {
                        objectName: "addressBarTouchSelectionAction_" + modelData.name
                        visible: modelData.visible
                        height: addressBarPillRow.height
                        width: visible ? (pillActionLabel.implicitWidth + units.dp(18)) : 0

                        Rectangle {
                            anchors.fill: parent
                            anchors.topMargin: units.dp(4)
                            anchors.bottomMargin: units.dp(4)
                            radius: height / 2
                            color: pillActionMouseArea.pressed ? "#14000000" : "transparent"
                        }

                        Text {
                            id: pillActionLabel
                            anchors.centerIn: parent
                            text: modelData.text
                            color: "#1F1F1F"
                            font.pixelSize: units.dp(13)
                            font.weight: Font.Medium
                            font.letterSpacing: 0.3
                        }

                        MouseArea {
                            id: pillActionMouseArea
                            anchors.fill: parent
                            preventStealing: true
                            onClicked: modelData.trigger()
                        }
                    }
                }

                // Three vertical dots (⋮) overflow button
                Item {
                    id: addressBarOverflowDotsButton
                    objectName: "addressBarTouchSelectionAction_overflow"
                    width: units.dp(30)
                    height: addressBarPillRow.height

                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: units.dp(4)
                        anchors.bottomMargin: units.dp(4)
                        radius: height / 2
                        color: addressBarOverflowMouseArea.pressed ? "#14000000" : "transparent"
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: units.dp(3)
                        Repeater {
                            model: 3
                            Rectangle {
                                width: units.dp(3.5)
                                height: units.dp(3.5)
                                radius: width / 2
                                color: "#1F1F1F"
                                antialiasing: true
                            }
                        }
                    }

                    MouseArea {
                        id: addressBarOverflowMouseArea
                        anchors.fill: parent
                        preventStealing: true
                        onClicked: {
                            mobileSel.showMoreActions = !mobileSel.showMoreActions;
                        }
                    }
                }
            }

            ActionList {
                id: addressBarMobileSelectionActions

                Action {
                    name: "cut"
                    text: "CUT"
                    iconName: "edit-cut"
                    enabled: !textField.readOnly && mobileSel.hasSelection
                    visible: enabled && !mobileSel.showMoreActions
                    onTriggered: {
                        var sel = textField.selectedText;
                        if (sel.length > 0) {
                            Clipboard.push(["text/plain", sel]);
                        }
                        textField.cut();
                        mobileSel.dismissed = true;
                        mobileSel.manualMenu = false;
                        mobileSel.showMoreActions = false;
                    }
                }
                Action {
                    name: "copy"
                    text: "COPY"
                    iconName: "edit-copy"
                    enabled: mobileSel.hasSelection
                    visible: enabled && !mobileSel.showMoreActions
                    onTriggered: {
                        var sel = textField.selectedText;
                        if (sel.length > 0) {
                            Clipboard.push(["text/plain", sel]);
                        }
                        textField.copy();
                        mobileSel.dismissed = true;
                        mobileSel.manualMenu = false;
                        mobileSel.showMoreActions = false;
                        textField.deselect();
                    }
                }
                Action {
                    name: "paste"
                    text: "PASTE"
                    iconName: "edit-paste"
                    enabled: mobileSel.canPaste
                    visible: enabled && !mobileSel.showMoreActions
                    onTriggered: {
                        var clip = (Clipboard.data && Clipboard.data.text) ? Clipboard.data.text : mobileSel.clipboardText;
                        if (textField.canPaste) {
                            textField.paste();
                        } else if (clip && clip.length > 0) {
                            if (textField.selectedText.length > 0) {
                                var a = Math.min(textField.selectionStart, textField.selectionEnd);
                                var b = Math.max(textField.selectionStart, textField.selectionEnd);
                                textField.remove(a, b);
                            }
                            textField.insert(textField.cursorPosition, clip);
                        }
                        mobileSel.dismissed = true;
                        mobileSel.manualMenu = false;
                        mobileSel.showMoreActions = false;
                    }
                }
                Action {
                    name: "pasteandgo_primary"
                    text: "PASTE & GO"
                    iconName: "edit-paste"
                    enabled: !addressbar.findInPageMode && mobileSel.canPaste && !mobileSel.hasSelection
                    visible: enabled && !mobileSel.showMoreActions
                    onTriggered: {
                        var clip = (Clipboard.data && Clipboard.data.text) ? Clipboard.data.text : mobileSel.clipboardText;
                        mobileSel.reset();
                        if (clip && clip.length > 0) {
                            textField.text = clip;
                            textField.accepted();
                        }
                    }
                }
                Action {
                    name: "selectall"
                    text: "SELECT ALL"
                    iconName: "edit-select-all"
                    enabled: textField.length > 0 && textField.selectedText.length < textField.length
                    visible: enabled && !mobileSel.showMoreActions
                    onTriggered: {
                        mobileSel.manualMenu = false;
                        mobileSel.dismissed = false;
                        mobileSel.showMoreActions = false;
                        textField.selectAll();
                        Qt.callLater(mobileSel.syncGeometry);
                    }
                }
                Action {
                    name: "pasteandgo"
                    text: "PASTE & GO"
                    iconName: "edit-paste"
                    enabled: !addressbar.findInPageMode && mobileSel.canPaste && mobileSel.hasSelection
                    visible: enabled && mobileSel.showMoreActions
                    onTriggered: {
                        var clip = (Clipboard.data && Clipboard.data.text) ? Clipboard.data.text : mobileSel.clipboardText;
                        mobileSel.reset();
                        if (clip && clip.length > 0) {
                            textField.text = clip;
                            textField.accepted();
                        }
                    }
                }
                Action {
                    name: "websearch"
                    text: "WEB SEARCH"
                    iconName: "search"
                    enabled: mobileSel.hasSelection && textField.selectedText.trim().length > 0
                    visible: enabled && mobileSel.showMoreActions
                    onTriggered: {
                        var q = textField.selectedText.trim();
                        mobileSel.dismissed = true;
                        mobileSel.manualMenu = false;
                        mobileSel.showMoreActions = false;
                        if (q.length > 0) {
                            addressbar.searchSelectedText(q);
                        }
                    }
                }
                Action {
                    name: "share"
                    text: "SHARE"
                    iconName: "share"
                    enabled: mobileSel.hasSelection && textField.selectedText.trim().length > 0
                    visible: enabled && mobileSel.showMoreActions
                    onTriggered: {
                        var txt = textField.selectedText;
                        mobileSel.showMoreActions = false;
                        if (txt && txt.length > 0) {
                            addressbar.shareSelectedText(txt);
                        }
                    }
                }
                Action {
                    name: "close"
                    text: "CLOSE"
                    iconName: "close"
                    enabled: true
                    visible: mobileSel.showMoreActions
                    onTriggered: {
                        mobileSel.showMoreActions = false;
                        mobileSel.dismissed = true;
                        mobileSel.manualMenu = false;
                        if (textField.selectedText.length > 0) {
                            textField.deselect();
                        }
                    }
                }
            }
        }
    }

    MorphShape {

        z:3
        aspect: MorphShape.Flat
        id: addressBarContextMenu
        objectName: "addressBarActions"
        visible: false
        backgroundColor: theme.palette.normal.background
        readonly property int padding: units.gu(1)
        property string clipboardText: ""
        width: addressBarActionsRow.width + padding * 2
        height: addressBarActionsRow.height + padding * 2

        readonly property real spacing: units.gu(0.5)
        x: Math.max(0, Math.min(parent.width - width, (parent.width - width) / 2))
        y: addressbar.bottomPosition
           ? (addressbar.y - height - spacing)
           : (addressbar.y + addressbar.height)

        onActiveFocusChanged: {

            if (activeFocus) {
                clipboardText = Clipboard.data.text ? Clipboard.data.text : "";
                textField.selectAll();
            }
            else {
                visible = false;
            }
        }

        MouseArea {
            // without that MouseArea the user can click "through" inactive parts of the context menu
            anchors.fill: addressBarContextMenu
            onClicked: console.log("inactive part of address bar menu clicked.")
        }

        Row {
            id: addressBarActionsRow
            x: parent.padding
            y: parent.padding
            height: units.gu(6)

            Repeater {
                model: addressBarActions.children
                AbstractButton {
                    objectName: "addressBarAction_" + action.name
                    anchors {
                        top: parent.top
                        bottom: parent.bottom
                    }
                    width: Math.max(units.gu(4), implicitWidth) + units.gu(2)
                    action: modelData
                    styleName: "ToolbarButtonStyle"
                    activeFocusOnPress: false
                }
            }
        }

        /*
         * ActionList is created later to workaround QObject children
         * destruction order which destruct in creation order.
         */
        ActionList {
            id: addressBarActions
            Action {
                name: "cut"
                text: i18n.tr("Cut")
                iconName: "edit-cut"
                enabled: textField.selectedText.length > 0
                onTriggered: {
                    Clipboard.push(["text/plain", textField.selectedText]);
                    textField.text = "";
                    textField.forceActiveFocus();
                }
            }
            Action {
                name: "copy"
                text: i18n.tr("Copy")
                iconName: "edit-copy"
                enabled: textField.selectedText.length > 0
                onTriggered: {
                    Clipboard.push(["text/plain", textField.selectedText]);
                    textField.selectAll();
                    textField.forceActiveFocus();
                }
            }
            Action {
                name: "paste"
                text: i18n.tr("Paste")
                iconName: "edit-paste"
                enabled: addressBarContextMenu.clipboardText.length > 0
                onTriggered: {
                    textField.text = Clipboard.data.text;
                    textField.selectAll();
                    textField.forceActiveFocus();
                }
            }
            Action {
                name: "pasteAndGo"
                text: i18n.tr("Paste and Go")
                iconName: "edit-paste"
                visible: !findInPageMode
                enabled: addressBarContextMenu.clipboardText.length > 0
                onTriggered: {
                    textField.text = Clipboard.data.text;
                    textField.accepted();
                }
            }
        }
    }

    QtObject {
        id: internal

        readonly property bool idle: !addressbar.loading && !addressbar.editing
        property var securityCertificateDetails: null
        readonly property bool secureConnection: lastLoadSucceeded && (actualScheme === "https") && ! hasSecurityError && ! hasSecurityWarning
        readonly property bool securityWarning: hasSecurityWarning
        readonly property bool securityError: hasSecurityError

        function escapeHtmlEntities(query) {
            return query.replace(/\W/g, encodeURIComponent)
        }

        function buildSearchUrl(query) {
            var terms = query.split(/\s/).map(internal.escapeHtmlEntities)
            return addressbar.searchUrl.replace(/\{searchTerms\}/g, terms.join("+"))
        }

        function validate() {
            text = textField.text;
            var query = text.trim();
            if (UrlUtils.looksLikeAUrl(query)) {
                requestedUrl = UrlUtils.fixUrl(query);
            } else {
                requestedUrl = internal.buildSearchUrl(query);
            }
            validated();
        }

        function simplifyUrl(url) {
            var urlString = url.toString()
            if (urlString === "about:blank" || urlString.match(/^data:/i) || urlString.match(/^chrome-extension:/i)) {
                return url
            }
            var hasProtocol = urlString.indexOf("://") !== -1
            var domain
            if (hasProtocol) {
                if (urlString.split("://")[0] === "file") {
                    // Don't process file:// urls
                    return url
                }
                domain = urlString.split('/')[2]
            } else {
                domain = urlString.split('/')[0]
            }
            if (typeof domain !== 'undefined' && domain.length > 0) {
                // Remove user component if present
                var userRemoved = domain.split('@')[1]
                if (typeof userRemoved !== 'undefined') {
                    domain = userRemoved
                }
                // Remove port number if present
                domain = domain.split(':')[0]
                if (domain.lastIndexOf('.') !== 3) { // http://www.com shouldn't be trimmed
                    domain = domain.replace(/^www\./, "")
                }
                return domain
            } else {
                return url
            }
        }

        // has the URL in the address bar been simplified?
        property bool simplified: false

        function applyActualUrl(allowSimplify) {
            if (allowSimplify && canSimplifyText && !loading && actualUrl.toString()) {
                textField.text = internal.simplifyUrl(actualUrl);
                internal.simplified = true;
            } else {
                textField.text = actualUrl;
                internal.simplified = false;
            }
        }
    }

    onIncognitoChanged: {
        hideSecurityCertificateDetails()
        if (incognito) {
            textField.text = "";
            internal.simplified = false;
        }
    }

    onEditingChanged: {
        if (editing) {
            hideSecurityCertificateDetails()
        }
        if (findInPageMode) {
           return;
        }
        if (editing && internal.simplified) {
            textField.text = actualUrl;
            addressbar.text = textField.text;
            internal.simplified = false;
        } else if (!editing) {
            internal.applyActualUrl(true);
        }
    }

    onCanSimplifyTextChanged: {
        if (editing || findInPageMode) {
           return;
        }
        if (canSimplifyText && !loading && actualUrl.toString()) {
            textField.text = internal.simplifyUrl(actualUrl);
            internal.simplified = true;
        } else if (!canSimplifyText && internal.simplified) {
            textField.text = actualUrl;
            internal.simplified = false;
        }
    }

    // Always synchronize the visible TextField when switching or closing tabs,
    // even if focusAddressBar() set editing=true before NavigationBar.onTabChanged ran.
    function syncTabUrl(url) {
        hideSecurityCertificateDetails()
        actualUrl = url
        if (findInPageMode) {
            return;
        }
        internal.applyActualUrl(!editing);
        searchTextTimer.stop();
        addressbar.text = textField.text;
    }

    onActualUrlChanged: {
        hideSecurityCertificateDetails()
        if (findInPageMode) {
           return;
        }
        if (editing && (actualUrl.toString() === "" || textField.text.length > 0)) {
           return;
        }
        internal.applyActualUrl(!editing);
        addressbar.text = textField.text;
    }

    onRequestedUrlChanged: {
        if (editing || findInPageMode) {
           return;
        }
        if (canSimplifyText) {
            textField.text = internal.simplifyUrl(requestedUrl);
            internal.simplified = true;
        } else {
            textField.text = requestedUrl;
            internal.simplified = false;
        }
    }

    onFindInPageModeChanged: {
        if (findInPageMode) {
            hideSecurityCertificateDetails()
            textField.text = "";
        } else if (canSimplifyText) {
            textField.text = internal.simplifyUrl(actualUrl);
            internal.simplified = true;
        } else {
            textField.text = actualUrl;
            internal.simplified = false;
        }
    }

    onTabListModeChanged: {
        if (tabListMode) {
            hideSecurityCertificateDetails()
        }
    }

    onVisibleChanged: {
        if (!visible) {
            hideSecurityCertificateDetails()
        }
    }

    Component.onDestruction: {
        mobileSel.reset()
        mobileSelectionOverlay.parent = addressbar
        hideSecurityCertificateDetails()
    }

    Connections {
        target: internal.securityCertificateDetails
        function onVisibleChanged() {
            if (target && !target.visible && internal.securityCertificateDetails === target) {
                internal.securityCertificateDetails = null
            }
        }
    }

    function showSecurityCertificateDetails() {
        if (!internal.securityCertificateDetails) {
            var popup = PopupUtils.open(Qt.resolvedUrl("SecurityCertificatePopover.qml"), certificatePopoverPositioner, {
                "host": UrlUtils.extractHost(actualUrl),
                "pageUrl": actualUrl,
                "certificateError": hasSecurityError ? certificateErrorsMap[UrlUtils.extractHost(actualUrl)] : null
            });
            if (popup && popup.showFullDetailsRequested) {
                popup.showFullDetailsRequested.connect(function() {
                    addressbar.hideSecurityCertificateDetails();
                    addressbar.showCertificateDetailsRequested();
                });
            }
            internal.securityCertificateDetails = popup;
        }
    }

    function hideSecurityCertificateDetails() {
        if (internal.securityCertificateDetails) {
            var popup = internal.securityCertificateDetails
            internal.securityCertificateDetails = null
            PopupUtils.close(popup)
        }
    }
}
