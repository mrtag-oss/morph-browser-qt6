/*
 * Copyright 2014-2016 Canonical Ltd.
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
import QtWebEngine
import Morph.Ui 1.0

Rectangle {
    property var certificateError

    signal allowed()
    signal denied()

    Flickable {
        anchors.fill: parent
        anchors.margins: units.gu(4)
        contentHeight: errorCol.height

        Column {
            id: errorCol
            anchors.centerIn: parent
            width: parent.width

            spacing: units.gu(3)

            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "security-alert"
                width: units.gu(4)
                height: width
                asynchronous: true
            }

            Label {
                width: parent.width
                text: certificateError ? i18n.tr("This site security certificate is not trusted.\n") + textForError(certificateError) : ""
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                textSize: Label.XSmall
            }

            Label {
                width: parent.width
                text: i18n.tr("Learn more")
                font.underline: true
                textSize: Label.XSmall
                horizontalAlignment: Text.AlignHCenter
                visible: !moreInfo.visible && !!certificateError
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        moreInfo.visible = true
                    }
                }
            }

            Column {
                id: moreInfo
                width: parent.width
                visible: false
                spacing: units.gu(1)

                Label {
                    textSize: Label.XSmall
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: certificateError && certificateError.url ? certificateError.url.toString() : ""
                    visible: text.length > 0
                }
                Label {
                    textSize: Label.XSmall
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: certificateError && certificateError.description ? certificateError.description : ""
                    visible: text.length > 0
                }
            }

            Label {
                width: parent.width
                visible: certificateError ? certificateError.overridable : false
                text: i18n.tr("You should not proceed, especially if you have never seen this warning before for this site.")
                wrapMode: Text.Wrap
                textSize: Label.XSmall
                horizontalAlignment: Text.AlignHCenter
            }

            Button {
                text: i18n.tr("Proceed anyway")
                anchors.horizontalCenter: parent.horizontalCenter
                visible: certificateError ? certificateError.overridable : false
                onClicked: {
                    if (certificateError && typeof certificateError.acceptCertificate === "function") {
                        certificateError.acceptCertificate()
                    }
                    allowed()
                }
            }

            Button {
                id: backButton
                anchors.horizontalCenter: parent.horizontalCenter
                visible: certificateError ? certificateError.overridable : false
                text: i18n.tr("Back to safety")
                onClicked: {
                    if (certificateError && typeof certificateError.rejectCertificate === "function") {
                        certificateError.rejectCertificate()
                    }
                    denied()
                }
                color: theme.palette.normal.positive
            }
        }
    }

    function textForError(err) {
        if (!err) {
            return ""
        }
        if (err.description && err.description.length > 0) {
            return err.description
        }
        return i18n.tr("You attempted to reach %1 but the server presented an invalid security certificate.").arg(err.url || "")
    }

    onVisibleChanged: {
        if (!visible) {
            moreInfo.visible = false
        }
    }
}
