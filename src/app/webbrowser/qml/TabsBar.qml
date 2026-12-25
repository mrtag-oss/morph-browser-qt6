/*
 * Copyright 2013-2017 Canonical Ltd.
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
import Morph.Ui 1.0 as Extras
import webbrowsercommon.private 0.1
import ".."

Extras.TabsBar {
    id: tabsBar
    actionColor: incognito ? theme.palette.normal.background : theme.palette.normal.backgroundText
    color: incognito ? "#3A3A3A" : (theme.dark ? "#202020" : "#DCDFE4")
    contourColor: incognito ? "#525252" : (theme.dark ? "#4A4A4A" : "#C0C4CA")
    backgroundColor: incognito ? theme.palette.normal.overlayText : theme.palette.normal.background
    foregroundColor: incognito ? theme.palette.normal.background : theme.palette.normal.backgroundText
    overlayDragPreferred: BrowserUtils.prefersOverlayTabDrag()
    overlayDragBeginHandler: function(tabItem, index, barX, barY) {
        return browser ? browser.beginOverlayTabDrag(tabsBar, tabItem, index, barX, barY) : false;
    }
    overlayDragMoveHandler: function(barX, barY, latestIdx, tabObj) {
        if (browser) {
            browser.updateOverlayTabDrag(tabsBar, barX, barY, latestIdx, tabObj);
        }
    }
    overlayDragEndHandler: function(barX, barY, latestIdx, tabObj) {
        if (browser) {
            browser.endOverlayTabDrag(tabsBar, barX, barY, latestIdx, tabObj);
        }
    }
    overlayDragCancelHandler: function() {
        if (browser) {
            browser.cancelOverlayTabDrag();
        }
    }
    dragAndDrop {
        enabled: __platformName != "ubuntumirclient"
        maxYDiff: height / 12
        mimeType: "webbrowser/tab-" + (incognito ? "incognito" : "public")
        currentPid: BrowserUtils.currentPid
        windowInstanceId: browser ? browser.windowInstanceId : ""
        previewUrlFromIndex: function(index) {
            if (tabsBar.model && tabsBar.model.get(index)) {
                return PreviewManager.previewPathFromUrl(tabsBar.model.get(index).url)
            } else {
                return "";
            }
        }
        payloadForIndex: function(index) {
            var t = tabsBar.model ? tabsBar.model.get(index) : null;
            return {
                "sourcePid": BrowserUtils.currentPid,
                "sourceWindowId": browser ? browser.windowInstanceId : "",
                "sourceIpcServer": BrowserUtils.ensureTabTransferServer(),
                "tabUniqueId": t ? t.uniqueId : "",
                "tabIndex": index,
                "incognito": !!tabsBar.incognito,
                "url": t ? t.url.toString() : "",
                "title": t ? (t.title || "") : ""
            };
        }
        execDragHandler: function(tabItem, index, payload, helper) {
            var t = tabsBar.model ? tabsBar.model.get(index) : null;
            var iconUrl = t ? (t.localIcon || "") : "";
            var title = t ? tabsBar.titleFromModelItem(t) : "";
            return BrowserUtils.execTabDrag(
                tabItem,
                tabsBar.dragAndDrop.mimeType,
                payload,
                title,
                iconUrl,
                tabsBar.dragAndDrop.previewUrlFromIndex(index),
                tabsBar.dragAndDrop.previewSize,
                tabsBar.dragAndDrop.previewTopCrop,
                tabsBar.dragAndDrop.previewBorderWidth
            );
        }
        detachTabHandler: function(index) {
            if (browser) {
                return browser.detachTabToNewWindow(index);
            }
            return false;
        }
        extractPayloadFromDrop: function(dropEvent) {
            if (!dropEvent) {
                return ({});
            }
            var parsed = {};
            if (typeof dropEvent.getDataAsArrayBuffer === "function") {
                parsed = BrowserUtils.parseTabDragData(
                    dropEvent.getDataAsArrayBuffer("application/x-morph-browser-tab")
                );
            }
            if ((!parsed || Object.keys(parsed).length === 0) && typeof dropEvent.getDataAsString === "function") {
                parsed = BrowserUtils.parseTabDragData(
                    dropEvent.getDataAsString("application/x-morph-browser-tab")
                );
            }
            return parsed || ({});
        }
        handleExternalDrop: function(payload, dropEvent, insertIndex) {
            if (browser) {
                return browser.acceptTabDrop(payload, dropEvent, insertIndex);
            }
            return false;
        }
    }
    fallbackIcon: "stock_website"
    windowFactoryProperties: {
        "incognito": tabsBar.incognito,
        "height": dragAndDrop.thisWindow ? dragAndDrop.thisWindow.height : units.gu(75),
        "width": dragAndDrop.thisWindow ? dragAndDrop.thisWindow.width : units.gu(100),
    }

    property bool incognito
    property var browser: null

    signal requestNewTab(int index, bool makeCurrent)
    signal tabClosed(int index, bool moving)

    onContextMenu: function(tabDelegate, index) { PopupUtils.open(contextualOptionsComponent, tabDelegate, {"targetIndex": index}) }

    // Note: This works as a binding, when the returned value changes, QML recalls the function
    function iconSourceFromModelItem(modelData, index) {
        return (modelData && modelData.tab) ? modelData.tab.localIcon : "";
    }

    function titleFromModelItem(modelItem) {
        return (modelItem && modelItem.title) ? modelItem.title : ((modelItem && modelItem.url && modelItem.url.toString()) ? modelItem.url : i18n.tr("New tab"))
    }

    actions: [
        Action {
            // FIXME: icon from theme is fuzzy at many GUs
//                     iconSource: Qt.resolvedUrl("Tabs/tab_add.png")
            iconName: "add"
            objectName: "newTabButton"
            onTriggered: tabsBar.model.addTab()
        }
    ]

    Component {
        id: contextualOptionsComponent
        ActionSelectionPopover {
            id: menu
            objectName: "tabContextualActions"
            property int targetIndex
            readonly property var tab: tabsBar.model ? tabsBar.model.get(targetIndex) : null

            actions: ActionList {
                Action {
                    objectName: "tab_action_new_tab"
                    text: i18n.tr("New Tab")
                    onTriggered: tabsBar.requestNewTab(menu.targetIndex + 1, true)
                }
                Action {
                    objectName: "tab_action_reload"
                    text: i18n.tr("Reload")
                    enabled: !!(menu.tab && menu.tab.url && menu.tab.url.toString().length > 0)
                    onTriggered: { if (menu.tab) menu.tab.reload(); }
                }
                Action {
                    objectName: "tab_action_reload_bypass_cache"
                    text: i18n.tr("Reload without cache")
                    enabled: !!(menu.tab && menu.tab.url && menu.tab.url.toString().length > 0)
                    onTriggered: { if (menu.tab) menu.tab.reloadAndBypassCache(); }
                }
                Action {
                    objectName: "tab_action_move_to_new_window"
                    text: i18n.tr("Move to New Window")
                    enabled: !!tabsBar.model && tabsBar.model.count > 1
                    onTriggered: {
                        if (!menu.tab) {
                            return;
                        }
                        if (browser && typeof browser.detachTabToNewWindow === "function") {
                            browser.detachTabToNewWindow(menu.targetIndex);
                            return;
                        }
                        if (!tabsBar.windowFactory) {
                            return;
                        }
                        var window = tabsBar.windowFactory.createObject(null, windowFactoryProperties);
                        window.model.addExistingTab(menu.tab);
                        window.model.selectTab(window.model.count - 1);
                        if (dragAndDrop.thisWindow && typeof window.showWithVisibility === "function") {
                            window.showWithVisibility(dragAndDrop.thisWindow.visibility);
                        } else {
                            window.show();
                            window.raise();
                            window.requestActivate();
                        }
                        tabsBar.model.removeTabWithoutDestroying(menu.targetIndex);
                    }
                }
                Action {
                    objectName: "tab_action_close_tab"
                    text: i18n.tr("Close Tab")
                    onTriggered: tabsBar.tabClosed(menu.targetIndex, false)
                }
            }
        }
    }
}
