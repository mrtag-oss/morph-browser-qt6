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
import Morph.Ui 1.0
import webbrowserapp.private 0.1

FocusScope {
    id: newTabViewWide

    property QtObject settingsObject
    property alias selectedIndex: sections.selectedIndex
    readonly property bool inBookmarksView: newTabViewWide.selectedIndex === 1

    signal bookmarkClicked(url url)
    signal bookmarkRemoved(url url)
    signal historyEntryClicked(url url)
    signal shortcutClicked(url url)
    signal shortcutOpenInNewTabRequested(url url)
    signal createSystemShortcutRequested(string title, url url, url icon)

    function openAddShortcutDialog() {
        PopupUtils.open(Qt.resolvedUrl("EditShortcutDialog.qml"), newTabViewWide, {
            "editMode": false
        });
    }

    function openEditShortcutDialog(id, title, url, icon) {
        PopupUtils.open(Qt.resolvedUrl("EditShortcutDialog.qml"), newTabViewWide, {
            "editMode": true,
            "shortcutId": id,
            "initialTitle": title,
            "initialUrl": url ? url.toString() : "",
            "initialIcon": icon || ""
        });
    }

    Keys.onTabPressed: selectedIndex = (selectedIndex + 1) % 2
    Keys.onBacktabPressed: selectedIndex = Math.abs((selectedIndex - 1) % 2)
    onActiveFocusChanged: {
        if (activeFocus) {
            if (inBookmarksView) {
                bookmarksFoldersViewWide.restoreLastFocusedColumn()
            } else {
                topSitesList.focus = true
            }
        }
    }

    LimitProxyModel {
        id: topSitesModel
        limit: 10
        sourceModel: TopSitesModel {
            model: HistoryModel
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.palette.normal.foreground
    }

    BookmarksFoldersViewWide {
        id: bookmarksFoldersViewWide

        onBookmarkClicked: function(url) { newTabViewWide.bookmarkClicked(url) }
        onBookmarkRemoved: function(url) { newTabViewWide.bookmarkRemoved(url) }

        anchors {
            top: sectionsGroup.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            rightMargin: units.gu(2)
        }

        visible: inBookmarksView
        homeBookmarkUrl: newTabViewWide.settingsObject.homepage
    }

    Flickable {
        id: homeFlickable
        anchors {
            top: sectionsGroup.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        visible: !inBookmarksView
        clip: true
        contentWidth: width
        contentHeight: homeContent.height + units.gu(4)
        boundsBehavior: Flickable.StopAtBounds

        readonly property real availableGridWidth: Math.max(topSitesList.cellWidth, width - units.gu(6))
        readonly property int gridColumns: Math.max(1, Math.min(5, Math.floor(availableGridWidth / topSitesList.cellWidth)))
        readonly property real centeredContentWidth: Math.min(availableGridWidth, gridColumns * topSitesList.cellWidth)

        Column {
            id: homeContent
            width: homeFlickable.centeredContentWidth
            anchors {
                top: parent.top
                topMargin: units.gu(3)
                horizontalCenter: parent.horizontalCenter
            }
            spacing: SiteShortcutsModel.count > 0 ? units.gu(2.5) : 0

            Column {
                id: shortcutsSection
                objectName: "shortcutsSection"
                width: parent.width
                visible: SiteShortcutsModel.count > 0
                height: visible ? implicitHeight : 0
                spacing: units.gu(1.5)

                Label {
                    text: i18n.tr("Shortcuts")
                    textSize: Label.Small
                    font.weight: Font.DemiBold
                    color: theme.palette.normal.backgroundSecondaryText
                }

                QuickShortcutsGrid {
                    id: quickShortcutsGrid
                    width: parent.width
                    compact: false
                    showAddTile: true
                    onActivated: function(url) { newTabViewWide.shortcutClicked(url) }
                    onOpenInNewTabRequested: function(url) { newTabViewWide.shortcutOpenInNewTabRequested(url) }
                    onAddRequested: newTabViewWide.openAddShortcutDialog()
                    onEditRequested: function(id, title, url, icon) {
                        newTabViewWide.openEditShortcutDialog(id, title, url, icon)
                    }
                    onCreateSystemShortcutRequested: function(title, url, icon) {
                        newTabViewWide.createSystemShortcutRequested(title, url, icon)
                    }
                    onRemoveRequested: function(id) {
                        SiteShortcutsModel.remove(id)
                    }
                }

                Rectangle {
                    width: parent.width
                    height: units.dp(1)
                    color: theme.dark ? "#3D4046" : "#E3E6EC"
                    visible: topSitesModel.count > 0
                }
            }

            Label {
                visible: SiteShortcutsModel.count > 0 && topSitesModel.count > 0
                text: i18n.tr("Top sites")
                textSize: Label.Small
                font.weight: Font.DemiBold
                color: theme.palette.normal.backgroundSecondaryText
            }

            UrlPreviewGrid {
                id: topSitesList
                objectName: "topSitesList"
                previewWidth: units.gu(24)
                previewHeight: units.gu(14.5)
                horizontalMargin: units.gu(2)
                verticalMargin: units.gu(1.5)

                width: parent.width
                height: Math.max(contentHeight, units.gu(20))
                interactive: false
                clip: false

                visible: !inBookmarksView

                model: topSitesModel
                showFavicons: true

                onActivated: function(url) { newTabViewWide.historyEntryClicked(url) }
                onRemoved: function(url) {
                    HistoryModel.hide(url)
                    PreviewManager.checkDelete(url)
                }
            }
        }
    }

    Scrollbar {
        flickableItem: homeFlickable
    }

    Rectangle {
        id: sectionsGroup
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        color: theme.dark ? "#2E2E2E" : "#FAFAFA"
        height: sections.height

        Sections {
            id: sections
            objectName: "sections"
            anchors {
                left: parent.left
                top: parent.top
                leftMargin: units.gu(3)
            }

            selectedIndex: settingsObject.newTabDefaultSection
            onSelectedIndexChanged: {
                settingsObject.newTabDefaultSection = selectedIndex
                if (selectedIndex === 0) {
                    topSitesList.focus = true
                } else {
                    bookmarksFoldersViewWide.restoreLastFocusedColumn()
                }
            }

            actions: [
                Action { text: i18n.tr("Top sites") },
                Action { text: i18n.tr("Bookmarks") }
            ]
        }

        Button {
            id: addShortcutHeaderButton
            objectName: "newTab.addShortcutButton"
            visible: !inBookmarksView
            anchors {
                right: parent.right
                rightMargin: units.gu(3)
                verticalCenter: parent.verticalCenter
            }
            height: Math.min(parent.height - units.gu(1.2), units.gu(3.8))
            activeFocusOnPress: false
            text: i18n.tr("Add shortcut")
            iconName: "add"
            onClicked: newTabViewWide.openAddShortcutDialog()
        }

        Rectangle {
            // Header divider
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            height: units.dp(1)
            color: theme.dark ? "#424242" : "#E0E2E6"
        }
    }

    Component.onCompleted: {
        BookmarksModel.syncNow()
        HistoryModel.syncNow()
        SiteShortcutsModel.syncNow()
    }
}
