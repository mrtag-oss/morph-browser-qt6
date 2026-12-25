/*
 * Copyright 2020-2026 UBports Foundation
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
import Morph.Ui 1.0 as Popups
import webbrowsercommon.private 0.1

Popups.PopupBase {
    id: dialogRoot
    objectName: "confirmDialog"

    property string url: ""
    property string domain: ""
    property bool showAllowPermanentlyCheckBox: true
    readonly property alias selectedDesktopId: internal.selectedDesktopId

    signal allow(string desktopId)
    signal allowPermanently(string desktopId)
    signal cancel()

    parent: QuickUtils.rootItem(this)
    __foreground: dialogForeground
    __dimBackground: true
    __dimBackgroundColor: Qt.rgba(0, 0, 0, 0.20)
    __closeOnDismissAreaPress: true

    focus: true
    Keys.onEscapePressed: internal.reject()
    Keys.onReturnPressed: internal.acceptOnce()
    Keys.onEnterPressed: internal.acceptOnce()

    onUrlChanged: internal.loadApps()
    onVisibleChanged: {
        if (visible) {
            internal.wasOpened = true;
            dialogRoot.forceActiveFocus();
        } else if (internal.wasOpened && !internal.decisionMade) {
            internal.decisionMade = true;
            cancel();
        }
    }

    Component.onCompleted: {
        show();
        internal.loadApps();
    }

    component AppChooserRow: Rectangle {
        id: rowItem
        property var appData: null
        property string selectedId: ""
        readonly property bool isSelected: appData !== null && appData !== undefined && selectedId === appData.desktopId
        signal clickedApp(string desktopId)
        signal doubleClickedApp(string desktopId)

        height: units.dp(46)
        radius: units.dp(6)
        color: isSelected
            ? (rowMouse.pressed ? "#e5e5e5" : (rowMouse.containsMouse ? "#ececec" : "#f3f3f3"))
            : (rowMouse.pressed ? "#ececec" : (rowMouse.containsMouse ? "#f6f6f6" : "transparent"))

        Rectangle {
            visible: rowItem.isSelected
            width: units.dp(3)
            height: units.dp(18)
            radius: units.dp(2)
            color: "#0067c0"
            anchors.left: parent.left
            anchors.leftMargin: units.dp(2)
            anchors.verticalCenter: parent.verticalCenter
        }

        Row {
            anchors.fill: parent
            anchors.leftMargin: units.dp(14)
            anchors.rightMargin: units.dp(12)
            spacing: units.dp(14)

            Item {
                width: units.dp(26)
                height: units.dp(26)
                anchors.verticalCenter: parent.verticalCenter

                Image {
                    id: appIconImage
                    anchors.fill: parent
                    source: rowItem.appData && rowItem.appData.iconSource ? rowItem.appData.iconSource : ""
                    sourceSize: Qt.size(units.dp(52), units.dp(52))
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                    visible: source !== "" && status === Image.Ready
                }

                Icon {
                    anchors.centerIn: parent
                    width: units.dp(22)
                    height: units.dp(22)
                    name: visible ? "stock_application" : ""
                    color: "#555555"
                    visible: !appIconImage.visible
                }
            }

            Text {
                width: parent.width - units.dp(40)
                anchors.verticalCenter: parent.verticalCenter
                text: rowItem.appData && rowItem.appData.name ? rowItem.appData.name : ""
                font.pixelSize: units.dp(14)
                color: "#1b1b1b"
                elide: Text.ElideRight
            }
        }

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (rowItem.appData && rowItem.appData.desktopId) {
                    rowItem.clickedApp(rowItem.appData.desktopId);
                }
            }
            onDoubleClicked: {
                if (rowItem.appData && rowItem.appData.desktopId) {
                    rowItem.doubleClickedApp(rowItem.appData.desktopId);
                }
            }
        }
    }

    QtObject {
        id: internal

        property string scheme: ""
        property var defaultApp: null
        property var suggestedApps: []
        property string selectedDesktopId: ""
        property string loadedUrl: ""
        property bool wasOpened: false
        property bool decisionMade: false

        readonly property var fallbackSystemApp: ({
            desktopId: "__system__",
            name: i18n.tr("System default handler"),
            iconSource: "",
            isDefault: false
        })

        function loadApps() {
            if (!dialogRoot.url || loadedUrl === dialogRoot.url) {
                return;
            }
            loadedUrl = dialogRoot.url;

            var info = BrowserUtils.externalAppOptionsForUrl(dialogRoot.url);
            scheme = info && info.scheme ? info.scheme : UrlUtils.extractScheme(dialogRoot.url).toLowerCase();

            var def = info && info.defaultApp && info.defaultApp.desktopId ? info.defaultApp : null;
            var suggested = info && info.suggestedApps ? info.suggestedApps : [];

            defaultApp = def;
            suggestedApps = suggested;

            if (def && def.desktopId) {
                selectedDesktopId = def.desktopId;
            } else if (suggested.length > 0 && suggested[0].desktopId) {
                selectedDesktopId = suggested[0].desktopId;
            } else {
                selectedDesktopId = "__system__";
            }
        }

        function acceptOnce() {
            if (decisionMade || !selectedDesktopId) {
                return;
            }
            decisionMade = true;
            var chosen = selectedDesktopId;
            dialogRoot.hide();
            dialogRoot.allow(chosen);
        }

        function acceptAlways() {
            if (decisionMade || !selectedDesktopId || !dialogRoot.showAllowPermanentlyCheckBox) {
                return;
            }
            decisionMade = true;
            var chosen = selectedDesktopId;
            dialogRoot.hide();
            dialogRoot.allowPermanently(chosen);
        }

        function reject() {
            if (decisionMade) {
                return;
            }
            decisionMade = true;
            dialogRoot.hide();
            dialogRoot.cancel();
        }
    }

    component ActionButton: Rectangle {
        id: btnItem
        property string label: ""
        property bool actionEnabled: true
        signal triggered()

        width: (parent.width - parent.spacing) / 2
        height: units.dp(34)
        radius: units.dp(5)
        opacity: actionEnabled ? 1.0 : 0.45
        color: actionEnabled
            ? (btnMouse.pressed ? "#ededed" : (btnMouse.containsMouse ? "#f7f7f7" : "#ffffff"))
            : "#f7f7f7"
        border.width: 1
        border.color: "#d6d6d6"

        Text {
            anchors.centerIn: parent
            text: btnItem.label
            font.pixelSize: units.dp(13.5)
            color: "#1b1b1b"
        }

        MouseArea {
            id: btnMouse
            anchors.fill: parent
            enabled: btnItem.actionEnabled
            hoverEnabled: true
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: btnItem.triggered()
        }
    }

    StyledItem {
        id: dialogForeground
        anchors.centerIn: parent
        width: Math.min((dialogRoot.width > 0 ? dialogRoot.width : units.gu(60)) - units.gu(4), units.dp(420))
        height: dialogCard.height

        // Soft layered card elevation shadow without shader dependencies.
        Rectangle {
            anchors.fill: dialogCard
            anchors.margins: -units.dp(1)
            anchors.topMargin: units.dp(4)
            anchors.bottomMargin: -units.dp(6)
            radius: dialogCard.radius + units.dp(2)
            color: Qt.rgba(0, 0, 0, 0.08)
        }
        Rectangle {
            anchors.fill: dialogCard
            anchors.margins: -units.dp(4)
            anchors.topMargin: units.dp(8)
            anchors.bottomMargin: -units.dp(12)
            radius: dialogCard.radius + units.dp(5)
            color: Qt.rgba(0, 0, 0, 0.06)
        }

        Rectangle {
            id: dialogCard
            readonly property real maxDialogHeight: Math.max(units.dp(220), (dialogRoot.height > 0 ? dialogRoot.height : units.gu(60)) - units.gu(6))
            width: parent.width
            height: contentColumn.implicitHeight + units.dp(44)
            radius: units.dp(8)
            color: "#ffffff"
            border.width: 1
            border.color: "#e2e2e2"

            Column {
                id: contentColumn
                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    margins: units.dp(22)
                }
                spacing: units.dp(14)

                Text {
                    id: titleText
                    objectName: "dialogTitle"
                    width: parent.width
                    text: internal.scheme
                        ? i18n.tr("Select an app to open this '%1' link").arg(internal.scheme)
                        : i18n.tr("Select an app to open this link")
                    font.pixelSize: units.dp(17.5)
                    font.weight: Font.DemiBold
                    color: "#1b1b1b"
                    wrapMode: Text.Wrap
                    lineHeight: 1.2
                }

                Flickable {
                    id: appsFlickable
                    readonly property real maxAppsHeight: Math.max(units.dp(100),
                                                                   dialogCard.maxDialogHeight - titleText.implicitHeight - buttonsRow.height - units.dp(72))
                    width: parent.width
                    height: Math.min(appsColumn.implicitHeight, maxAppsHeight)
                    contentWidth: width
                    contentHeight: appsColumn.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Column {
                        id: appsColumn
                        width: appsFlickable.width
                        spacing: units.dp(6)

                        Text {
                            visible: internal.defaultApp !== null
                            width: parent.width
                            text: i18n.tr("Default app")
                            font.pixelSize: units.dp(12.5)
                            color: "#4a4a4a"
                            topPadding: units.dp(2)
                            bottomPadding: units.dp(2)
                        }

                        AppChooserRow {
                            objectName: "defaultAppRow"
                            visible: internal.defaultApp !== null
                            width: appsColumn.width
                            appData: internal.defaultApp
                            selectedId: internal.selectedDesktopId
                            onClickedApp: function(desktopId) { internal.selectedDesktopId = desktopId; }
                            onDoubleClickedApp: function(desktopId) {
                                internal.selectedDesktopId = desktopId;
                                internal.acceptOnce();
                            }
                        }

                        Text {
                            visible: internal.suggestedApps.length > 0 || internal.defaultApp === null
                            width: parent.width
                            text: i18n.tr("Suggested apps")
                            font.pixelSize: units.dp(12.5)
                            color: "#4a4a4a"
                            topPadding: internal.defaultApp !== null ? units.dp(8) : units.dp(2)
                            bottomPadding: units.dp(2)
                        }

                        Repeater {
                            model: internal.suggestedApps
                            delegate: AppChooserRow {
                                required property var modelData
                                required property int index
                                objectName: "suggestedAppRow_" + index
                                width: appsColumn.width
                                appData: modelData
                                selectedId: internal.selectedDesktopId
                                onClickedApp: function(desktopId) { internal.selectedDesktopId = desktopId; }
                                onDoubleClickedApp: function(desktopId) {
                                    internal.selectedDesktopId = desktopId;
                                    internal.acceptOnce();
                                }
                            }
                        }

                        AppChooserRow {
                            objectName: "fallbackSystemRow"
                            visible: internal.defaultApp === null && internal.suggestedApps.length === 0
                            width: appsColumn.width
                            appData: internal.fallbackSystemApp
                            selectedId: internal.selectedDesktopId
                            onClickedApp: function(desktopId) { internal.selectedDesktopId = desktopId; }
                            onDoubleClickedApp: function(desktopId) {
                                internal.selectedDesktopId = desktopId;
                                internal.acceptOnce();
                            }
                        }
                    }
                }

                Row {
                    id: buttonsRow
                    width: parent.width
                    spacing: units.dp(10)

                    ActionButton {
                        objectName: "alwaysButton"
                        label: i18n.tr("Always")
                        actionEnabled: internal.selectedDesktopId !== "" && dialogRoot.showAllowPermanentlyCheckBox
                        onTriggered: internal.acceptAlways()
                    }

                    ActionButton {
                        objectName: "justOnceButton"
                        label: i18n.tr("Just once")
                        actionEnabled: internal.selectedDesktopId !== ""
                        onTriggered: internal.acceptOnce()
                    }
                }
            }
        }
    }
}
