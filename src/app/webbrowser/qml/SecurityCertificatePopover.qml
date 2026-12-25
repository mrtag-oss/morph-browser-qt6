/*
 * Copyright 2014-2015 Canonical Ltd.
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
import Morph.Web 0.1
import webbrowsercommon.private 0.1

Popover {
    id: certificatePopover
    objectName: "securityCertificatePopover"

    property var certificateError: null
    property string host
    property url pageUrl: ""

    property bool isWarning: false
    readonly property bool isError: (certificateError !== null && certificateError !== undefined)
    property bool loadingDetails: false
    property string activeRequestId: ""
    property var certDetails: null
    readonly property var leafCert: (certDetails && certDetails.chain && certDetails.chain.length > 0)
                                    ? certDetails.chain[0] : null

    signal showFullDetailsRequested()

    Component.onCompleted: {
        if (pageUrl && UrlUtils.schemeIs(pageUrl, "https")) {
            loadingDetails = true;
            activeRequestId = BrowserUtils.inspectHttpsCertificate(pageUrl);
        }
    }

    Connections {
        target: BrowserUtils
        function onCertificateDetailsReady(requestId, details) {
            if (requestId !== certificatePopover.activeRequestId) {
                return;
            }
            certificatePopover.loadingDetails = false;
            if (details && details.ok) {
                certificatePopover.certDetails = details;
            }
        }
    }

    Column {
        width: parent.width - units.gu(4)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: units.gu(0.75)

        Item {
            height: units.gu(1)
            width: parent.width
        }

        Column {
            width: parent.width
            visible: certificatePopover.isWarning || certificatePopover.isError
            spacing: units.gu(0.5)

            Row {
                width: parent.width
                spacing: units.gu(0.75)

                Icon {
                    id: alertIcon
                    name: "security-alert"
                    color: theme.palette.normal.negative
                    height: units.gu(2.2)
                    width: height
                }

                Column {
                    width: parent.width - alertIcon.width - parent.spacing
                    height: childrenRect.height
                    spacing: units.gu(0.5)

                    Label {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        textSize: Label.Small
                        font.bold: true
                        color: theme.palette.normal.negative
                        text: certificatePopover.isWarning ?
                                  i18n.tr("This site has insecure content") :
                                  i18n.tr("Identity Not Verified")
                    }

                    Label {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        visible: certificatePopover.isError
                        textSize: Label.XSmall
                        text: i18n.tr("The identity of this website has not been verified.")
                    }

                    Label {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        visible: certificatePopover.isError && text.length > 0
                        textSize: Label.XSmall
                        text: certificatePopover.certificateError ? (certificatePopover.certificateError.description || "") : ""
                    }
                }
            }

            ThinDivider {
                width: parent.width
                anchors.leftMargin: 0
                anchors.rightMargin: 0
                visible: !certificatePopover.isError
            }
        }

        Column {
            width: parent.width
            spacing: units.gu(0.5)
            visible: !certificatePopover.isError

            Row {
                width: parent.width
                spacing: units.gu(0.75)

                Icon {
                    id: secureIcon
                    name: "network-secure"
                    color: theme.palette.normal.positive
                    height: units.gu(2.2)
                    width: height
                }

                Label {
                    width: parent.width - secureIcon.width - parent.spacing
                    wrapMode: Text.WordWrap
                    text: i18n.tr("Connection is secure")
                    textSize: Label.Small
                    font.bold: true
                    color: theme.palette.normal.positive
                }
            }

            Label {
                width: parent.width
                wrapMode: Text.WordWrap
                text: i18n.tr("You are connected to %1 via HTTPS. The certificate is valid.").arg(host)
                textSize: Label.XSmall
            }
        }

        ThinDivider {
            width: parent.width
            anchors.leftMargin: 0
            anchors.rightMargin: 0
            visible: certificatePopover.loadingDetails || !!certificatePopover.leafCert
        }

        Row {
            visible: certificatePopover.loadingDetails
            spacing: units.gu(1)
            width: parent.width

            ActivityIndicator {
                width: units.gu(2)
                height: width
                running: certificatePopover.loadingDetails
                anchors.verticalCenter: parent.verticalCenter
            }

            Label {
                text: i18n.tr("Loading certificate details...")
                textSize: Label.XSmall
                color: theme.palette.normal.backgroundSecondaryText
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Column {
            width: parent.width
            spacing: units.dp(3)
            visible: !certificatePopover.loadingDetails && !!certificatePopover.leafCert

            Label {
                width: parent.width
                wrapMode: Text.WrapAnywhere
                textSize: Label.XSmall
                visible: text.length > 0
                text: certificatePopover.leafCert
                      ? i18n.tr("Issued To: %1").arg(certificatePopover.leafCert.commonName || certificatePopover.leafCert.organization || host)
                      : ""
            }

            Label {
                width: parent.width
                wrapMode: Text.WrapAnywhere
                textSize: Label.XSmall
                visible: text.length > 0
                text: certificatePopover.leafCert
                      ? i18n.tr("Issued By: %1").arg(certificatePopover.leafCert.issuerOrganization || certificatePopover.leafCert.issuerCommonName || "")
                      : ""
            }

            Label {
                width: parent.width
                wrapMode: Text.Wrap
                textSize: Label.XSmall
                visible: text.length > 0
                text: (certificatePopover.leafCert && certificatePopover.leafCert.expiryDate)
                      ? i18n.tr("Expires On: %1").arg(certificatePopover.leafCert.expiryDate)
                      : ""
            }

            Label {
                width: parent.width
                wrapMode: Text.Wrap
                textSize: Label.XSmall
                color: theme.palette.normal.backgroundSecondaryText
                visible: text.length > 0
                text: (certificatePopover.certDetails && certificatePopover.certDetails.protocol)
                      ? (certificatePopover.certDetails.protocol
                         + (certificatePopover.certDetails.cipher ? (" • " + certificatePopover.certDetails.cipher) : ""))
                      : ""
            }
        }

        Button {
            id: detailsButton
            objectName: "certificateDetailsButton"
            width: parent.width
            text: i18n.tr("Certificate details")
            onClicked: {
                PopupUtils.close(certificatePopover);
                certificatePopover.showFullDetailsRequested();
            }
        }

        Item {
            height: units.gu(1)
            width: parent.width
        }
    }
}
