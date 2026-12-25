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

Item {
    id: autofillPopup
    objectName: "autofillPopup"

    property bool active: false
    property string fieldId: ""
    property string category: ""
    property real anchorX: 0
    property real anchorY: 0
    property real anchorW: 240
    property real anchorH: 32
    property var items: []
    property real zoomScale: 1.0

    signal suggestionSelected(string kind, string entryId, string fieldId)
    signal manageRequested()
    signal dismissed()

    visible: active && items && items.length > 0
    anchors.fill: parent
    z: 950

    function showPayload(payload) {
        if (!payload || !payload.visible || !payload.items || payload.items.length === 0) {
            hide();
            return;
        }
        fieldId = payload.fieldId || "";
        category = payload.category || "";
        anchorX = payload.rectX || 0;
        anchorY = payload.rectY || 0;
        anchorW = payload.rectW || 240;
        anchorH = payload.rectH || 32;
        items = payload.items;
        active = true;
    }

    function hide() {
        active = false;
        items = [];
        fieldId = "";
    }

    function selectSuggestion(kind, entryId, fid) {
        active = false;
        suggestionSelected(kind, entryId, fid);
        Qt.callLater(hide);
    }

    readonly property real cardWidth: Math.min(
        Math.max(anchorW * zoomScale, units.dp(250)),
        Math.min(units.dp(340), Math.max(units.dp(200), autofillPopup.width - units.dp(16)))
    )
    readonly property real cardHeight: Math.min(cardColumn.implicitHeight + units.dp(8), units.dp(280))
    readonly property real clampedX: Math.max(
        units.dp(8),
        Math.min(anchorX * zoomScale, Math.max(units.dp(8), autofillPopup.width - cardWidth - units.dp(8)))
    )
    readonly property real preferredBelowY: (anchorY + anchorH) * zoomScale + units.dp(4)
    readonly property real preferredAboveY: anchorY * zoomScale - cardHeight - units.dp(4)
    readonly property real clampedY: {
        if (preferredBelowY + cardHeight <= autofillPopup.height - units.dp(8)) {
            return Math.max(units.dp(8), preferredBelowY);
        }
        if (preferredAboveY >= units.dp(8)) {
            return preferredAboveY;
        }
        return Math.max(units.dp(8), autofillPopup.height - cardHeight - units.dp(8));
    }

    Rectangle {
        anchors.fill: card
        anchors.margins: -units.dp(1)
        anchors.topMargin: units.dp(2)
        anchors.bottomMargin: -units.dp(5)
        radius: card.radius + units.dp(2)
        color: theme.dark ? "#55000000" : "#1A000000"
    }

    Rectangle {
        id: card
        objectName: "autofillPopup.card"
        x: autofillPopup.clampedX
        y: autofillPopup.clampedY
        width: autofillPopup.cardWidth
        height: autofillPopup.cardHeight
        radius: units.dp(8)
        color: theme.palette.normal.overlay
        border.width: units.dp(1)
        border.color: theme.dark ? "#4A4A4A" : "#D4D4D4"
        clip: true

        MouseArea {
            anchors.fill: parent
            onPressed: function(mouse) { mouse.accepted = true; }
        }

        Column {
            id: cardColumn
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                topMargin: units.dp(4)
            }

            Rectangle {
                width: parent.width
                height: units.gu(3.2)
                color: "transparent"

                Label {
                    anchors {
                        left: parent.left
                        leftMargin: units.gu(1.5)
                        right: closeIconArea.left
                        rightMargin: units.gu(0.5)
                        verticalCenter: parent.verticalCenter
                    }
                    text: autofillPopup.category === "credential"
                          ? i18n.tr("Saved passwords")
                          : i18n.tr("Autofill form")
                    textSize: Label.XSmall
                    font.weight: Font.DemiBold
                    color: theme.palette.normal.backgroundSecondaryText
                    elide: Text.ElideRight
                }

                MouseArea {
                    id: closeIconArea
                    objectName: "autofillPopup.closeButton"
                    anchors {
                        right: parent.right
                        rightMargin: units.gu(0.5)
                        verticalCenter: parent.verticalCenter
                    }
                    width: units.gu(3)
                    height: units.gu(3)
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        autofillPopup.hide();
                        autofillPopup.dismissed();
                    }

                    Icon {
                        anchors.centerIn: parent
                        width: units.gu(1.6)
                        height: width
                        name: "close"
                        color: theme.palette.normal.backgroundSecondaryText
                    }
                }
            }

            ThinDivider { width: parent.width }

            Flickable {
                width: parent.width
                height: Math.min(suggestionsCol.implicitHeight, units.gu(26))
                contentHeight: suggestionsCol.implicitHeight
                clip: true

                Column {
                    id: suggestionsCol
                    width: parent.width

                    Repeater {
                        model: autofillPopup.items

                        delegate: Rectangle {
                            id: rowItem
                            objectName: "autofillPopup.suggestionItem"
                            width: suggestionsCol.width
                            height: units.gu(6)
                            color: rowMouse.containsMouse ? theme.palette.highlighted.background : "transparent"

                            readonly property var entry: modelData
                            readonly property bool isCredential: entry && entry.kind === "credential"

                            Row {
                                anchors {
                                    fill: parent
                                    leftMargin: units.gu(1.5)
                                    rightMargin: units.gu(1.5)
                                }
                                spacing: units.gu(1.2)

                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: units.dp(18)
                                    height: width
                                    name: rowItem.isCredential ? "key" : "contact"
                                    color: theme.palette.normal.focus
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - units.gu(3.4)
                                    spacing: units.dp(1)

                                    Label {
                                        width: parent.width
                                        text: rowItem.isCredential
                                              ? ((rowItem.entry.username && rowItem.entry.username.length > 0)
                                                 ? rowItem.entry.username
                                                 : i18n.tr("(No username)"))
                                              : (rowItem.entry.primaryValue || rowItem.entry.label || "")
                                        textSize: Label.Small
                                        font.weight: Font.DemiBold
                                        color: theme.palette.normal.overlayText
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        width: parent.width
                                        text: rowItem.isCredential
                                              ? ("%1 • ••••••••".arg(rowItem.entry.host || rowItem.entry.origin || ""))
                                              : (rowItem.entry.summary || rowItem.entry.label || "")
                                        textSize: Label.XSmall
                                        color: theme.palette.normal.overlaySecondaryText
                                        elide: Text.ElideRight
                                    }
                                }
                            }

                            ThinDivider {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                visible: index < (autofillPopup.items.length - 1)
                            }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onPressed: function(mouse) { mouse.accepted = true; }
                                onClicked: {
                                    var k = rowItem.entry ? (rowItem.entry.kind || "") : "";
                                    var eid = rowItem.entry ? (rowItem.entry.id || "") : "";
                                    var fid = autofillPopup.fieldId;
                                    autofillPopup.selectSuggestion(k, eid, fid);
                                }
                            }
                        }
                    }
                }
            }

            ThinDivider { width: parent.width }

            Rectangle {
                objectName: "autofillPopup.manageItem"
                width: parent.width
                height: units.gu(4.2)
                color: manageMouse.containsMouse ? theme.palette.highlighted.background : "transparent"

                Row {
                    anchors {
                        verticalCenter: parent.verticalCenter
                        left: parent.left
                        leftMargin: units.gu(1.5)
                        right: parent.right
                        rightMargin: units.gu(1.5)
                    }
                    spacing: units.gu(1)

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        width: units.gu(1.8)
                        height: width
                        name: "settings"
                        color: theme.palette.normal.overlaySecondaryText
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - units.gu(2.8)
                        text: i18n.tr("Manage passwords & autofill…")
                        textSize: Label.XSmall
                        color: theme.palette.normal.overlaySecondaryText
                        elide: Text.ElideRight
                    }
                }

                MouseArea {
                    id: manageMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onPressed: function(mouse) { mouse.accepted = true; }
                    onClicked: {
                        autofillPopup.hide();
                        autofillPopup.manageRequested();
                    }
                }
            }
        }
    }
}
