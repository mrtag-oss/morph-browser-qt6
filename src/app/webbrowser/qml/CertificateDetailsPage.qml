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
import webbrowsercommon.private 0.1
import ".." as Common

Common.BrowserPage {
    id: certPage
    objectName: "certificateDetailsPage"

    property url pageUrl: ""
    property string host: ""
    property var certificateError: null

    property bool loading: false
    property bool __ready: false
    property string activeRequestId: ""
    property var certDetails: null
    property string errorMessage: ""
    property int selectedChainIndex: 0
    property bool showRawPem: false
    property string copiedTag: ""

    readonly property var certChain: (certDetails && certDetails.chain) ? certDetails.chain : []
    readonly property var activeCert: (selectedChainIndex >= 0 && selectedChainIndex < certChain.length)
                                      ? certChain[selectedChainIndex] : null
    readonly property bool hasUntrustedError: (certificateError !== null && certificateError !== undefined)
                                              || (certDetails && certDetails.ok && certDetails.trusted === false)

    signal done()

    title: i18n.tr("Certificate details")
    subtitle: host
    onBack: done()

    trailingActions: [
        Action {
            objectName: "refreshCertificateAction"
            iconName: "reload"
            text: i18n.tr("Reload")
            enabled: !certPage.loading && certPage.pageUrl.toString().length > 0
            onTriggered: certPage.inspect()
        }
    ]

    function inspect() {
        var u = pageUrl ? pageUrl.toString() : "";
        if (!u || !UrlUtils.schemeIs(pageUrl, "https")) {
            loading = false;
            certDetails = null;
            errorMessage = i18n.tr("Certificate details are only available for HTTPS pages.");
            return;
        }
        loading = true;
        errorMessage = "";
        certDetails = null;
        selectedChainIndex = 0;
        showRawPem = false;
        activeRequestId = BrowserUtils.inspectHttpsCertificate(pageUrl);
    }

    function copyText(tag, text) {
        if (!text || text.length === 0) {
            return;
        }
        Clipboard.push(["text/plain", text]);
        copiedTag = tag;
        copiedResetTimer.restart();
    }

    Timer {
        id: copiedResetTimer
        interval: 1800
        repeat: false
        onTriggered: certPage.copiedTag = ""
    }

    Component.onCompleted: {
        __ready = true;
        inspect();
    }
    onPageUrlChanged: {
        if (__ready) {
            inspect();
        }
    }

    Connections {
        target: BrowserUtils
        function onCertificateDetailsReady(requestId, details) {
            if (requestId !== certPage.activeRequestId) {
                return;
            }
            certPage.loading = false;
            if (details && details.ok && details.chain && details.chain.length > 0) {
                certPage.certDetails = details;
                certPage.errorMessage = "";
                certPage.selectedChainIndex = 0;
            } else {
                certPage.certDetails = details || null;
                certPage.errorMessage = (details && details.error)
                    ? details.error
                    : i18n.tr("Unable to retrieve certificate details.");
            }
        }
    }

    component DetailRow: Column {
        property string label: ""
        property string value: ""
        property bool monospace: false
        property string copyKey: ""

        width: parent ? parent.width : 0
        spacing: units.dp(2)
        visible: value.length > 0

        Row {
            width: parent.width
            spacing: units.gu(1)

            Label {
                width: copyBtn.visible ? (parent.width - copyBtn.width - parent.spacing) : parent.width
                text: label
                textSize: Label.XSmall
                color: theme.palette.normal.backgroundSecondaryText
                elide: Text.ElideRight
            }

            Label {
                id: copyBtn
                objectName: copyKey ? ("copy_" + copyKey) : ""
                visible: copyKey.length > 0
                text: (certPage.copiedTag === copyKey) ? i18n.tr("Copied") : i18n.tr("Copy")
                textSize: Label.XSmall
                color: (certPage.copiedTag === copyKey) ? theme.palette.normal.positive : theme.palette.normal.focus
                font.bold: true

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -units.dp(4)
                    cursorShape: Qt.PointingHandCursor
                    onClicked: certPage.copyText(copyKey, value)
                }
            }
        }

        Label {
            width: parent.width
            text: value
            textSize: Label.Small
            color: theme.palette.normal.foregroundText
            wrapMode: Text.WrapAnywhere
            font.family: monospace ? "monospace" : Qt.application.font.family
        }
    }

    component SectionCard: Rectangle {
        property string heading: ""
        default property alias bodyData: bodyColumn.data

        width: parent ? parent.width : 0
        height: cardCol.implicitHeight + units.gu(3)
        radius: units.dp(8)
        color: theme.palette.normal.background
        border.width: units.dp(1)
        border.color: theme.palette.normal.base

        Column {
            id: cardCol
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                margins: units.gu(1.5)
            }
            spacing: units.gu(1)

            Label {
                visible: heading.length > 0
                width: parent.width
                text: heading
                textSize: Label.Small
                font.bold: true
                color: theme.palette.normal.backgroundText
            }

            Rectangle {
                visible: heading.length > 0
                width: parent.width
                height: units.dp(1)
                color: theme.palette.normal.base
                opacity: 0.6
            }

            Column {
                id: bodyColumn
                width: parent.width
                spacing: units.gu(1)
            }
        }
    }

    Flickable {
        id: scrollArea
        objectName: "certificateDetailsFlickable"
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: mainColumn.implicitHeight + units.gu(4)
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: mainColumn
            anchors {
                top: parent.top
                topMargin: units.gu(2)
                horizontalCenter: parent.horizontalCenter
            }
            width: Math.min(parent.width - units.gu(3), units.gu(84))
            spacing: units.gu(1.5)

            // Status summary banner
            Rectangle {
                objectName: "certificateStatusBanner"
                width: parent.width
                height: statusRow.implicitHeight + units.gu(3)
                radius: units.dp(8)
                color: theme.palette.normal.background
                border.width: units.dp(1)
                border.color: certPage.hasUntrustedError ? theme.palette.normal.negative : theme.palette.normal.positive

                Row {
                    id: statusRow
                    anchors {
                        top: parent.top
                        left: parent.left
                        right: parent.right
                        margins: units.gu(1.5)
                    }
                    spacing: units.gu(1.5)

                    Icon {
                        name: certPage.hasUntrustedError ? "security-alert" : "network-secure"
                        width: units.gu(3.5)
                        height: width
                        color: certPage.hasUntrustedError ? theme.palette.normal.negative : theme.palette.normal.positive
                        anchors.top: parent.top
                        anchors.topMargin: units.dp(2)
                    }

                    Column {
                        width: parent.width - units.gu(5)
                        spacing: units.dp(4)

                        Label {
                            objectName: "certificateStatusTitle"
                            width: parent.width
                            text: certPage.hasUntrustedError
                                  ? i18n.tr("Identity Not Verified")
                                  : i18n.tr("Connection is secure")
                            textSize: Label.Medium
                            font.bold: true
                            color: certPage.hasUntrustedError ? theme.palette.normal.negative : theme.palette.normal.positive
                            wrapMode: Text.Wrap
                        }

                        Label {
                            width: parent.width
                            text: {
                                var h = certPage.host || (certPage.certDetails ? certPage.certDetails.host : "");
                                var p = (certPage.certDetails && certPage.certDetails.port && certPage.certDetails.port !== 443)
                                        ? (":" + certPage.certDetails.port) : "";
                                var proto = (certPage.certDetails && certPage.certDetails.protocol) ? certPage.certDetails.protocol : "HTTPS";
                                var cipher = (certPage.certDetails && certPage.certDetails.cipher) ? (" • " + certPage.certDetails.cipher) : "";
                                var bits = (certPage.certDetails && certPage.certDetails.cipherBits > 0)
                                           ? (" (" + certPage.certDetails.cipherBits + "-bit)") : "";
                                return h + p + " • " + proto + cipher + bits;
                            }
                            textSize: Label.XSmall
                            color: theme.palette.normal.backgroundSecondaryText
                            wrapMode: Text.WrapAnywhere
                        }

                        Label {
                            visible: text.length > 0
                            width: parent.width
                            text: {
                                var parts = [];
                                if (certPage.certificateError && certPage.certificateError.description) {
                                    parts.push(certPage.certificateError.description);
                                }
                                if (certPage.certDetails && certPage.certDetails.sslErrors && certPage.certDetails.sslErrors.length > 0) {
                                    for (var i = 0; i < certPage.certDetails.sslErrors.length; ++i) {
                                        var s = certPage.certDetails.sslErrors[i];
                                        if (parts.indexOf(s) === -1) {
                                            parts.push(s);
                                        }
                                    }
                                }
                                return parts.join("\n");
                            }
                            textSize: Label.XSmall
                            color: theme.palette.normal.negative
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // Loading indicator
            Item {
                visible: certPage.loading
                width: parent.width
                height: units.gu(12)

                Column {
                    anchors.centerIn: parent
                    spacing: units.gu(1)

                    ActivityIndicator {
                        anchors.horizontalCenter: parent.horizontalCenter
                        running: certPage.loading
                    }

                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: i18n.tr("Loading certificate details...")
                        textSize: Label.Small
                        color: theme.palette.normal.backgroundSecondaryText
                    }
                }
            }

            // Error fallback card
            SectionCard {
                visible: !certPage.loading && !certPage.activeCert && certPage.errorMessage.length > 0
                heading: i18n.tr("Certificate unavailable")

                Label {
                    width: parent.width
                    text: certPage.errorMessage
                    textSize: Label.Small
                    color: theme.palette.normal.foregroundText
                    wrapMode: Text.Wrap
                }

                Button {
                    text: i18n.tr("Retry")
                    onClicked: certPage.inspect()
                }
            }

            // Certificate chain selector (shown whenever 1+ certs loaded)
            SectionCard {
                visible: !certPage.loading && certPage.certChain.length > 1
                heading: i18n.tr("Certificate hierarchy")

                Flow {
                    width: parent.width
                    spacing: units.gu(1)

                    Repeater {
                        model: certPage.certChain
                        delegate: Rectangle {
                            objectName: "certChainItem_" + index
                            readonly property bool selected: certPage.selectedChainIndex === index
                            height: units.gu(4)
                            width: Math.min(parent.width, chainLbl.implicitWidth + units.gu(2.5))
                            radius: units.dp(6)
                            color: selected ? theme.palette.normal.focus : theme.palette.normal.foreground
                            border.width: units.dp(1)
                            border.color: selected ? theme.palette.normal.focus : theme.palette.normal.base

                            Label {
                                id: chainLbl
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, parent.width - units.gu(2))
                                elide: Text.ElideRight
                                textSize: Label.XSmall
                                font.bold: selected
                                color: selected ? "#FFFFFF" : theme.palette.normal.foregroundText
                                text: (index + 1) + ". " + (modelData.commonName || modelData.organization || i18n.tr("Certificate"))
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: certPage.selectedChainIndex = index
                            }
                        }
                    }
                }
            }

            // Issued To (Subject)
            SectionCard {
                visible: !certPage.loading && !!certPage.activeCert
                heading: i18n.tr("Issued To")

                DetailRow {
                    objectName: "certSubjectCN"
                    label: i18n.tr("Common Name (CN)")
                    value: certPage.activeCert ? (certPage.activeCert.commonName || "") : ""
                }
                DetailRow {
                    label: i18n.tr("Organization (O)")
                    value: certPage.activeCert ? (certPage.activeCert.organization || "") : ""
                }
                DetailRow {
                    label: i18n.tr("Organizational Unit (OU)")
                    value: certPage.activeCert ? (certPage.activeCert.organizationalUnit || "") : ""
                }
                DetailRow {
                    label: i18n.tr("Location")
                    value: {
                        if (!certPage.activeCert) return "";
                        var parts = [];
                        if (certPage.activeCert.locality) parts.push(certPage.activeCert.locality);
                        if (certPage.activeCert.state) parts.push(certPage.activeCert.state);
                        if (certPage.activeCert.country) parts.push(certPage.activeCert.country);
                        return parts.join(", ");
                    }
                }
                DetailRow {
                    objectName: "certSubjectSAN"
                    label: i18n.tr("Subject Alternative Names")
                    value: (certPage.activeCert && certPage.activeCert.subjectAlternativeNames && certPage.activeCert.subjectAlternativeNames.length > 0)
                           ? certPage.activeCert.subjectAlternativeNames.join("\n") : ""
                    monospace: true
                }
            }

            // Issued By (Issuer)
            SectionCard {
                visible: !certPage.loading && !!certPage.activeCert
                heading: i18n.tr("Issued By")

                DetailRow {
                    objectName: "certIssuerCN"
                    label: i18n.tr("Common Name (CN)")
                    value: certPage.activeCert ? (certPage.activeCert.issuerCommonName || "") : ""
                }
                DetailRow {
                    label: i18n.tr("Organization (O)")
                    value: certPage.activeCert ? (certPage.activeCert.issuerOrganization || "") : ""
                }
                DetailRow {
                    label: i18n.tr("Country (C)")
                    value: certPage.activeCert ? (certPage.activeCert.issuerCountry || "") : ""
                }
            }

            // Validity
            SectionCard {
                visible: !certPage.loading && !!certPage.activeCert
                heading: i18n.tr("Validity")

                DetailRow {
                    objectName: "certValidFrom"
                    label: i18n.tr("Issued On")
                    value: certPage.activeCert ? (certPage.activeCert.effectiveDate || "") : ""
                }
                DetailRow {
                    objectName: "certValidUntil"
                    label: i18n.tr("Expires On")
                    value: certPage.activeCert ? (certPage.activeCert.expiryDate || "") : ""
                }
                DetailRow {
                    label: i18n.tr("Status")
                    value: {
                        if (!certPage.activeCert) return "";
                        if (certPage.activeCert.isExpired) return i18n.tr("Expired");
                        if (certPage.activeCert.isNotYetValid) return i18n.tr("Not yet valid");
                        return i18n.tr("Valid");
                    }
                }
            }

            // Technical Details
            SectionCard {
                visible: !certPage.loading && !!certPage.activeCert
                heading: i18n.tr("Technical Details")

                DetailRow {
                    objectName: "certSerial"
                    label: i18n.tr("Serial Number")
                    value: certPage.activeCert ? (certPage.activeCert.serialNumber || "") : ""
                    monospace: true
                }
                DetailRow {
                    label: i18n.tr("Version")
                    value: certPage.activeCert ? (certPage.activeCert.version || "") : ""
                }
                DetailRow {
                    objectName: "certPublicKey"
                    label: i18n.tr("Public Key")
                    value: {
                        if (!certPage.activeCert || !certPage.activeCert.publicKeyAlgorithm) return "";
                        return certPage.activeCert.publicKeyBits > 0
                               ? (certPage.activeCert.publicKeyAlgorithm + " (" + certPage.activeCert.publicKeyBits + "-bit)")
                               : certPage.activeCert.publicKeyAlgorithm;
                    }
                }
                DetailRow {
                    label: i18n.tr("Self-Signed")
                    value: certPage.activeCert ? (certPage.activeCert.isSelfSigned ? i18n.tr("Yes") : i18n.tr("No")) : ""
                }
            }

            // Fingerprints & PEM
            SectionCard {
                visible: !certPage.loading && !!certPage.activeCert
                heading: i18n.tr("Fingerprints")

                DetailRow {
                    objectName: "certSha256"
                    label: i18n.tr("SHA-256 Fingerprint")
                    value: certPage.activeCert ? (certPage.activeCert.sha256 || "") : ""
                    monospace: true
                    copyKey: "sha256"
                }
                DetailRow {
                    objectName: "certSha1"
                    label: i18n.tr("SHA-1 Fingerprint")
                    value: certPage.activeCert ? (certPage.activeCert.sha1 || "") : ""
                    monospace: true
                    copyKey: "sha1"
                }

                Row {
                    width: parent.width
                    spacing: units.gu(1)

                    Button {
                        objectName: "togglePemButton"
                        text: certPage.showRawPem ? i18n.tr("Hide PEM") : i18n.tr("Show PEM")
                        onClicked: certPage.showRawPem = !certPage.showRawPem
                    }

                    Button {
                        objectName: "copyPemButton"
                        text: (certPage.copiedTag === "pem") ? i18n.tr("Copied") : i18n.tr("Copy PEM")
                        onClicked: {
                            if (certPage.activeCert && certPage.activeCert.pem) {
                                certPage.copyText("pem", certPage.activeCert.pem);
                            }
                        }
                    }
                }

                Rectangle {
                    visible: certPage.showRawPem && certPage.activeCert && certPage.activeCert.pem.length > 0
                    width: parent.width
                    height: pemLabel.implicitHeight + units.gu(2)
                    radius: units.dp(6)
                    color: theme.palette.normal.foreground
                    border.width: units.dp(1)
                    border.color: theme.palette.normal.base

                    Label {
                        id: pemLabel
                        anchors {
                            top: parent.top
                            left: parent.left
                            right: parent.right
                            margins: units.gu(1)
                        }
                        text: certPage.activeCert ? (certPage.activeCert.pem || "") : ""
                        textSize: Label.XxSmall
                        font.family: "monospace"
                        color: theme.palette.normal.foregroundText
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }
        }
    }

    Scrollbar {
        flickableItem: scrollArea
        align: Qt.AlignTrailing
    }
}
