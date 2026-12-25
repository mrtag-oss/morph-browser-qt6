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
import webbrowsercommon.private 0.1
import ".." as Common

Item {
    id: root
    objectName: "quickShortcutsGrid"

    property var shortcutsModel: SiteShortcutsModel
    property bool compact: false
    property bool showAddTile: true
    property real tileWidth: compact ? units.gu(12) : units.gu(12.5)
    property real tileHeight: compact ? units.gu(11.5) : units.gu(13)

    signal activated(url url)
    signal openInNewTabRequested(url url)
    signal addRequested()
    signal editRequested(string id, string title, url url, url icon)
    signal createSystemShortcutRequested(string title, url url, url icon)
    signal removeRequested(string id)

    implicitHeight: flow.implicitHeight

    function accentColorForUrl(u, titleText) {
        var palette = ["#0D7499", "#2563EB", "#4F46E5", "#059669", "#D97706", "#DC2626", "#9333EA", "#334155"];
        var host = UrlUtils.extractHost(u) || titleText || "w";
        var s = host.toLowerCase();
        var hash = 0;
        for (var i = 0; i < s.length; ++i) {
            hash = ((hash << 5) - hash + s.charCodeAt(i)) | 0;
        }
        return palette[Math.abs(hash) % palette.length];
    }

    function monogramLetter(titleText, u) {
        var src = (titleText || "").trim();
        if (src.length === 0) {
            src = UrlUtils.extractHost(u) || "";
            if (src.indexOf("www.") === 0) {
                src = src.substring(4);
            }
        }
        for (var i = 0; i < src.length; ++i) {
            var ch = src.charAt(i);
            if (/[A-Za-z0-9А-Яа-яЁё]/.test(ch)) {
                return ch.toUpperCase();
            }
        }
        return "W";
    }

    Flow {
        id: flow
        width: parent.width
        spacing: root.compact ? units.gu(1) : units.gu(1.5)

        Repeater {
            id: shortcutsRepeater
            model: root.shortcutsModel

            delegate: AbstractButton {
                id: tile
                objectName: "siteShortcutTile"
                width: root.tileWidth
                height: root.tileHeight
                defaultBackground: false

                readonly property string itemId: model.id
                readonly property string itemTitle: model.title
                readonly property url itemUrl: model.url
                readonly property url itemIcon: model.icon

                Accessible.role: Accessible.Button
                Accessible.name: itemTitle
                Accessible.onPressAction: tile.clicked()

                onClicked: root.activated(itemUrl)
                onPressAndHold: openMenu()

                function openMenu() {
                    PopupUtils.open(tileContextMenuComponent, tile, {
                        "targetId": tile.itemId,
                        "targetTitle": tile.itemTitle,
                        "targetUrl": tile.itemUrl,
                        "targetIcon": tile.itemIcon
                    });
                }

                Rectangle {
                    id: tileCard
                    anchors.fill: parent
                    radius: units.dp(10)
                    color: tile.pressed
                           ? theme.palette.selected.background
                           : (tile.hovered
                              ? (theme.dark ? Qt.rgba(1, 1, 1, 0.08) : "#EEF3F8")
                              : "transparent")
                    border.width: 1
                    border.color: (tile.hovered || tile.pressed)
                                  ? (theme.dark ? "#545860" : "#C4D1E0")
                                  : "transparent"

                    Behavior on color { ColorAnimation { duration: 100 } }
                    Behavior on border.color { ColorAnimation { duration: 100 } }
                }

                Column {
                    anchors.centerIn: parent
                    width: parent.width - units.dp(12)
                    spacing: units.dp(8)

                    Rectangle {
                        id: iconBadge
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: root.compact ? units.dp(44) : units.dp(50)
                        height: width
                        radius: units.dp(12)
                        color: faviconImg.hasRealIcon
                               ? (theme.dark ? "#2E3033" : "#F3F5F8")
                               : root.accentColorForUrl(tile.itemUrl, tile.itemTitle)
                        border.width: faviconImg.hasRealIcon ? 1 : 0
                        border.color: theme.dark ? "#464950" : "#DCE2EA"

                        FaviconFetcher {
                            id: iconFetcher
                            url: tile.itemIcon
                        }

                        Image {
                            id: faviconImg
                            anchors.centerIn: parent
                            width: parent.width * 0.58
                            height: width
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            mipmap: true
                            asynchronous: true
                            source: iconFetcher.localUrl
                            readonly property bool hasRealIcon: status === Image.Ready
                                                                && source.toString().length > 0
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: !faviconImg.hasRealIcon
                            text: root.monogramLetter(tile.itemTitle, tile.itemUrl)
                            font.bold: true
                            font.pixelSize: root.compact ? units.dp(18) : units.dp(20)
                            color: "#FFFFFF"
                        }
                    }

                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: tile.itemTitle
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        textSize: Label.Small
                        font.weight: Font.Medium
                        color: theme.palette.normal.backgroundText
                    }
                }

                // Right-click menu support
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: tile.openMenu()
                }

                // Hover menu button for easy editing/removal with mouse
                AbstractButton {
                    id: menuButton
                    objectName: "siteShortcutTile.menuButton"
                    width: units.dp(24)
                    height: units.dp(24)
                    anchors {
                        top: parent.top
                        right: parent.right
                        topMargin: units.dp(4)
                        rightMargin: units.dp(4)
                    }
                    visible: tile.hovered || menuButton.hovered
                    defaultBackground: false
                    onClicked: tile.openMenu()

                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: menuButton.hovered
                               ? (theme.dark ? "#4A4E57" : "#D6DFEA")
                               : (theme.dark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(1, 1, 1, 0.85))
                    }

                    Icon {
                        anchors.centerIn: parent
                        width: units.dp(14)
                        height: units.dp(14)
                        name: "contextual-menu"
                        color: theme.palette.normal.backgroundText
                    }
                }
            }
        }

        AbstractButton {
            id: addTile
            objectName: "addSiteShortcutTile"
            visible: root.showAddTile
            width: root.tileWidth
            height: root.tileHeight
            defaultBackground: false

            Accessible.role: Accessible.Button
            Accessible.name: i18n.tr("Add shortcut")
            Accessible.onPressAction: root.addRequested()

            onClicked: root.addRequested()

            Rectangle {
                anchors.fill: parent
                radius: units.dp(10)
                color: addTile.pressed
                       ? theme.palette.selected.background
                       : (addTile.hovered
                          ? (theme.dark ? Qt.rgba(1, 1, 1, 0.08) : "#EEF3F8")
                          : "transparent")
                border.width: 1
                border.color: (addTile.hovered || addTile.pressed)
                              ? (theme.dark ? "#545860" : "#C4D1E0")
                              : "transparent"

                Behavior on color { ColorAnimation { duration: 100 } }
                Behavior on border.color { ColorAnimation { duration: 100 } }
            }

            Column {
                anchors.centerIn: parent
                width: parent.width - units.dp(12)
                spacing: units.dp(8)

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: root.compact ? units.dp(44) : units.dp(50)
                    height: width
                    radius: units.dp(12)
                    color: theme.dark ? "#2E3033" : "#ECEFF4"
                    border.width: 1
                    border.color: theme.dark ? "#4F535B" : "#CBD3DE"

                    Icon {
                        anchors.centerIn: parent
                        width: units.dp(22)
                        height: units.dp(22)
                        name: "add"
                        color: theme.palette.normal.backgroundText
                    }
                }

                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: i18n.tr("Add shortcut")
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textSize: Label.Small
                    color: theme.palette.normal.backgroundSecondaryText
                }
            }
        }
    }

    Component {
        id: tileContextMenuComponent
        ActionSelectionPopover {
            id: tileMenu
            objectName: "siteShortcutTile.contextMenu"
            grabDismissAreaEvents: true

            property string targetId: ""
            property string targetTitle: ""
            property url targetUrl: ""
            property url targetIcon: ""

            actions: ActionList {
                Action {
                    objectName: "openInNewTab"
                    text: i18n.tr("Open in new tab")
                    onTriggered: root.openInNewTabRequested(tileMenu.targetUrl)
                }
                Action {
                    objectName: "edit"
                    text: i18n.tr("Edit")
                    onTriggered: root.editRequested(tileMenu.targetId,
                                                    tileMenu.targetTitle,
                                                    tileMenu.targetUrl,
                                                    tileMenu.targetIcon)
                }
                Action {
                    objectName: "createSystemShortcut"
                    text: i18n.tr("Add to Applications menu…")
                    visible: typeof BrowserUtils !== "undefined" && !!BrowserUtils
                    onTriggered: root.createSystemShortcutRequested(tileMenu.targetTitle,
                                                                    tileMenu.targetUrl,
                                                                    tileMenu.targetIcon)
                }
                Action {
                    objectName: "delete"
                    text: i18n.tr("Remove")
                    onTriggered: root.removeRequested(tileMenu.targetId)
                }
            }
        }
    }
}
