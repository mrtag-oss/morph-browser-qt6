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
import QtQuick.Layouts
import QtWebEngine
import Morph.Ui 1.0
import webbrowsercommon.private 0.1

PopupBase {
    id: printDialog
    objectName: "printDialog"

    z: 20000
    autoClose: false
    grabDismissAreaEvents: true
    __dimBackground: wideLayout
    __dimBackgroundColor: Qt.rgba(0, 0, 0, 0.48)
    __foreground: card

    property string documentTitle: ""
    property string documentUrl: ""
    property bool isPdfDocument: false
    property bool hasSelection: false
    property bool selectionOnly: false
    property string selectedTextPreview: ""
    property var printers: []
    property string suggestedDirectory: ""
    property string suggestedFileName: "document.pdf"
    property bool busy: false
    property string statusMessage: ""
    property bool statusIsError: false

    property int selectedDestinationIndex: 0
    property int copiesCount: 1
    property bool landscapeMode: false
    property bool duplexMode: false
    property int selectedPageSizeIndex: 0
    property string pageRangeText: ""
    property string fileNameText: ""

    // Live print preview state
    property var previewImageUrls: []
    property int previewTotalPages: 0
    property bool previewLoading: true
    property string previewError: ""
    property real previewZoom: 1.0
    property int currentPreviewPage: 1
    property var excludedPagesMap: ({})
    property bool mobileOptionsExpanded: false
    property bool mobileDestMenuOpen: false
    property bool __readyForPreview: false

    readonly property bool darkTheme: theme.dark
    readonly property color canvasBg: darkTheme ? "#16181B" : "#E8EBEE"
    readonly property color toolbarBg: darkTheme ? "#22262A" : "#F3F5F8"
    readonly property color mobileSurfaceBg: theme.palette.normal.foreground
    readonly property color cardBg: theme.palette.normal.background
    readonly property color dividerColor: darkTheme ? "#3F454C" : "#D2D7DE"
    readonly property color sheetBorder: darkTheme ? "#4A5058" : "#C5CCD4"
    readonly property color textPrimary: theme.palette.normal.backgroundText
    readonly property color textSecondary: theme.palette.normal.backgroundSecondaryText
    readonly property color accentBlue: theme.palette.normal.focus

    readonly property var pageSizeOptions: [
        { "label": "A4 (210 × 297 mm)", "name": "A4", "enumId": WebEngineView.A4, "ratio": 210.0 / 297.0 },
        { "label": "Letter (8.5 × 11 in)", "name": "Letter", "enumId": WebEngineView.Letter, "ratio": 8.5 / 11.0 },
        { "label": "Legal (8.5 × 14 in)", "name": "Legal", "enumId": WebEngineView.Legal, "ratio": 8.5 / 14.0 },
        { "label": "A3 (297 × 420 mm)", "name": "A3", "enumId": WebEngineView.A3, "ratio": 297.0 / 420.0 },
        { "label": "A5 (148 × 210 mm)", "name": "A5", "enumId": WebEngineView.A5, "ratio": 148.0 / 210.0 }
    ]

    readonly property string currentPageSizeName: {
        var ps = pageSizeOptions[Math.max(0, Math.min(selectedPageSizeIndex, pageSizeOptions.length - 1))];
        return ps ? ps.name : "A4";
    }

    readonly property real currentPageAspectRatio: {
        var ps = pageSizeOptions[Math.max(0, Math.min(selectedPageSizeIndex, pageSizeOptions.length - 1))];
        var r = (ps && ps.ratio > 0) ? ps.ratio : (210.0 / 297.0);
        return landscapeMode ? (1.0 / r) : r;
    }

    readonly property var destinationOptions: {
        var list = [];
        if (printers && printers.length > 0) {
            for (var i = 0; i < printers.length; ++i) {
                var p = printers[i];
                var label = p.name;
                if (p.description && p.description.length > 0 && p.description !== p.name) {
                    label = p.description + " (" + p.name + ")";
                }
                if (p.isDefault) {
                    label += " — " + i18n.tr("Default");
                }
                list.push({
                    "name": p.name,
                    "displayName": label,
                    "shortName": (p.description && p.description.length > 0) ? p.description : p.name,
                    "location": p.location || "",
                    "isSaveAsPdf": false
                });
            }
        }
        list.push({
            "name": "__save_as_pdf__",
            "displayName": i18n.tr("Save as PDF"),
            "shortName": i18n.tr("Save as PDF"),
            "location": "",
            "isSaveAsPdf": true
        });
        return list;
    }

    readonly property var currentDestination: {
        var idx = selectedDestinationIndex;
        if (idx >= 0 && idx < destinationOptions.length) {
            return destinationOptions[idx];
        }
        return destinationOptions[destinationOptions.length - 1];
    }

    readonly property bool isSaveAsPdf: !currentDestination || !!currentDestination.isSaveAsPdf
    readonly property string title: selectionOnly ? i18n.tr("Print selection") : i18n.tr("Print")
    readonly property string subtitleText: documentTitle.length > 0 ? documentTitle : documentUrl

    readonly property var parsedRangeInfo: {
        var rangeText = (!isSaveAsPdf && pageRangeText) ? pageRangeText.trim() : "";
        var total = Math.max(previewTotalPages, previewImageUrls ? previewImageUrls.length : 0);
        if (rangeText.length === 0 || total <= 0) {
            return { "valid": true, "pages": [], "error": "", "filtered": false };
        }
        var res = BrowserUtils.parsePageRanges(rangeText, total);
        return {
            "valid": !!(res && res.valid),
            "pages": (res && res.pages) ? res.pages : [],
            "error": (res && res.error) ? String(res.error) : "",
            "filtered": true
        };
    }

    readonly property string pageRangeError: (!isSaveAsPdf && parsedRangeInfo && !parsedRangeInfo.valid)
        ? (parsedRangeInfo.error || i18n.tr("Invalid page range"))
        : ""

    readonly property var displayedPreviewPages: {
        var urls = previewImageUrls || [];
        var out = [];
        if (urls.length === 0) {
            return out;
        }
        if (parsedRangeInfo && parsedRangeInfo.filtered && parsedRangeInfo.valid && parsedRangeInfo.pages.length > 0) {
            var allowed = {};
            for (var j = 0; j < parsedRangeInfo.pages.length; ++j) {
                allowed[Number(parsedRangeInfo.pages[j])] = true;
            }
            for (var i = 0; i < urls.length; ++i) {
                var pageNum = i + 1;
                if (allowed[pageNum]) {
                    out.push({ "pageNumber": pageNum, "url": urls[i] });
                }
            }
            return out;
        }
        for (var k = 0; k < urls.length; ++k) {
            out.push({ "pageNumber": k + 1, "url": urls[k] });
        }
        return out;
    }

    readonly property int displayedPageCount: displayedPreviewPages ? displayedPreviewPages.length : 0

    readonly property int includedPageCount: {
        var total = Math.max(previewTotalPages, displayedPageCount);
        if (total <= 0) {
            return 0;
        }
        var ex = excludedPagesMap || {};
        var count = 0;
        for (var p = 1; p <= total; ++p) {
            if (!ex[String(p)]) {
                count++;
            }
        }
        return count;
    }

    // Compact page range spec (e.g. "1,3-5") when user unchecked pages via per-page checkboxes; empty if all pages selected
    readonly property string selectedPagesSpec: {
        var total = Math.max(previewTotalPages, displayedPageCount);
        if (total <= 0) {
            return "";
        }
        var ex = excludedPagesMap || {};
        var hasExcluded = false;
        var included = [];
        for (var p = 1; p <= total; ++p) {
            if (ex[String(p)]) {
                hasExcluded = true;
            } else {
                included.push(p);
            }
        }
        if (!hasExcluded) {
            return "";
        }
        if (included.length === 0) {
            return "__none__";
        }
        var ranges = [];
        var start = included[0];
        var prev = included[0];
        for (var i = 1; i < included.length; ++i) {
            if (included[i] === prev + 1) {
                prev = included[i];
            } else {
                ranges.push(start === prev ? String(start) : (start + "-" + prev));
                start = included[i];
                prev = included[i];
            }
        }
        ranges.push(start === prev ? String(start) : (start + "-" + prev));
        return ranges.join(",");
    }

    readonly property bool wideLayout: (printDialog.parent ? printDialog.parent.width : 1024) >= 720
    readonly property bool canSubmit: !busy
        && pageRangeError.length === 0
        && (previewTotalPages <= 0 || includedPageCount > 0)

    signal printSubmitted(var jobConfig)
    signal cancelled()
    signal previewRequested(var previewConfig)

    function isPageIncluded(pageNum) {
        return !(excludedPagesMap && excludedPagesMap[String(pageNum)]);
    }

    function togglePageIncluded(pageNum) {
        var key = String(pageNum);
        var next = {};
        var cur = excludedPagesMap || {};
        for (var k in cur) {
            if (cur[k]) {
                next[k] = true;
            }
        }
        if (next[key]) {
            delete next[key];
        } else {
            next[key] = true;
        }
        excludedPagesMap = next;
    }

    function currentPreviewConfig() {
        var ps = pageSizeOptions[Math.max(0, Math.min(selectedPageSizeIndex, pageSizeOptions.length - 1))];
        return {
            "selectionOnly": hasSelection && selectionOnly,
            "pageSizeName": ps.name,
            "pageSizeId": ps.enumId,
            "orientation": landscapeMode ? WebEngineView.Landscape : WebEngineView.Portrait,
            "landscape": landscapeMode
        };
    }

    function emitPreviewRequest() {
        if (!__readyForPreview) {
            return;
        }
        previewLoading = true;
        previewError = "";
        previewRequested(currentPreviewConfig());
    }

    function schedulePreviewRefresh() {
        if (!__readyForPreview) {
            return;
        }
        previewLoading = true;
        previewDebounceTimer.restart();
    }

    function setPreviewLoading(loading) {
        previewLoading = !!loading;
        if (loading) {
            previewError = "";
        }
    }

    function setPreviewPages(urls, totalPages, errorMsg) {
        previewLoading = false;
        previewImageUrls = urls || [];
        previewTotalPages = Math.max(Number(totalPages || 0), previewImageUrls.length);
        previewError = errorMsg ? String(errorMsg) : "";
        excludedPagesMap = ({});
        currentPreviewPage = (displayedPageCount > 0) ? 1 : 0;
        if (previewFlickable) {
            previewFlickable.contentX = 0;
            previewFlickable.contentY = 0;
        }
    }

    function scrollToPreviewIndex(idx) {
        if (!previewFlickable || !previewRepeater || displayedPageCount <= 0) {
            return;
        }
        var clamped = Math.max(0, Math.min(idx, displayedPageCount - 1));
        var item = previewRepeater.itemAt(clamped);
        if (item) {
            var targetY = Math.max(0, Math.min(item.y, Math.max(0, previewFlickable.contentHeight - previewFlickable.height)));
            previewFlickable.contentY = targetY;
            currentPreviewPage = clamped + 1;
        }
    }

    function updateCurrentPageFromScroll() {
        if (!previewFlickable || !previewRepeater || displayedPageCount <= 0) {
            currentPreviewPage = 0;
            return;
        }
        var midY = previewFlickable.contentY + previewFlickable.height * 0.35;
        var best = 1;
        for (var i = 0; i < displayedPageCount; ++i) {
            var it = previewRepeater.itemAt(i);
            if (it && it.y <= midY) {
                best = i + 1;
            }
        }
        currentPreviewPage = best;
    }

    function adjustPreviewZoom(delta) {
        var next = Math.round((previewZoom + delta) * 100) / 100;
        previewZoom = Math.max(0.5, Math.min(2.0, next));
    }

    function setStatus(msg, isError) {
        statusMessage = msg || "";
        statusIsError = !!isError;
        if (isError) {
            busy = false;
        }
    }

    function finishSuccess() {
        busy = false;
        PopupUtils.close(printDialog);
    }

    function submitJob() {
        if (!canSubmit) {
            return;
        }
        mobileDestMenuOpen = false;
        var dest = currentDestination;
        var ps = pageSizeOptions[Math.max(0, Math.min(selectedPageSizeIndex, pageSizeOptions.length - 1))];
        var manualRange = pageRangeText ? pageRangeText.trim() : "";
        var effectiveSelectedPages = (selectedPagesSpec && selectedPagesSpec !== "__none__") ? selectedPagesSpec : "";
        var effectivePageRanges = manualRange.length > 0 ? manualRange : effectiveSelectedPages;
        var chosenFileName = (fileNameText && fileNameText.trim().length > 0) ? fileNameText.trim() : suggestedFileName;

        busy = true;
        statusIsError = false;
        statusMessage = (dest && !dest.isSaveAsPdf)
            ? i18n.tr("Sending document to %1…").arg(dest.name)
            : i18n.tr("Generating PDF…");
        printSubmitted({
            "saveAsPdf": !dest || !!dest.isSaveAsPdf,
            "printerName": (dest && !dest.isSaveAsPdf) ? dest.name : "",
            "selectionOnly": hasSelection && selectionOnly,
            "pageSizeName": ps.name,
            "pageSizeId": ps.enumId,
            "orientation": landscapeMode ? WebEngineView.Landscape : WebEngineView.Portrait,
            "landscape": landscapeMode,
            "copies": copiesCount,
            "pageRanges": effectivePageRanges,
            "selectedPagesCsv": effectiveSelectedPages,
            "duplex": duplexMode,
            "directory": suggestedDirectory,
            "fileName": chosenFileName
        });
    }

    onSuggestedFileNameChanged: {
        if (!fileNameText || fileNameText.length === 0) {
            fileNameText = suggestedFileName;
        }
    }
    onSelectionOnlyChanged: schedulePreviewRefresh()
    onSelectedPageSizeIndexChanged: schedulePreviewRefresh()
    onLandscapeModeChanged: schedulePreviewRefresh()

    Timer {
        id: previewDebounceTimer
        interval: 140
        repeat: false
        onTriggered: printDialog.emitPreviewRequest()
    }

    Component.onCompleted: {
        fileNameText = suggestedFileName;
        __readyForPreview = true;
        Qt.callLater(function() {
            if (printDialog && printDialog.visible) {
                printDialog.emitPreviewRequest();
            }
        });
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape) {
            if (mobileDestMenuOpen) {
                mobileDestMenuOpen = false;
            } else if (mobileOptionsExpanded) {
                mobileOptionsExpanded = false;
            } else if (!busy) {
                cancelled();
                PopupUtils.close(printDialog);
            }
            event.accepted = true;
        } else if ((event.modifiers & Qt.ControlModifier) && (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal)) {
            adjustPreviewZoom(0.25);
            event.accepted = true;
        } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Minus) {
            adjustPreviewZoom(-0.25);
            event.accepted = true;
        } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_0) {
            previewZoom = 1.0;
            event.accepted = true;
        } else if (event.key === Qt.Key_PageDown) {
            scrollToPreviewIndex(currentPreviewPage);
            event.accepted = true;
        } else if (event.key === Qt.Key_PageUp) {
            scrollToPreviewIndex(currentPreviewPage - 2);
            event.accepted = true;
        }
    }

    // Shared Settings Form Component (instantiated once inside active desktop sidebar or mobile drawer)
    Component {
        id: settingsFormComponent

        Column {
            id: settingsCol
            width: parent ? parent.width : units.dp(316)
            spacing: units.gu(1)

            // Destination selector (Desktop only; Mobile uses the top App Bar dropdown)
            Column {
                visible: printDialog.wideLayout
                width: parent.width
                spacing: units.gu(0.8)

                Label {
                    text: i18n.tr("Destination")
                    textSize: Label.Small
                    font.bold: true
                    color: printDialog.textSecondary
                }

                OptionSelector {
                    id: destinationSelector
                    objectName: "printDialog.destinationSelector"
                    width: parent.width
                    enabled: !printDialog.busy
                    model: printDialog.destinationOptions
                    selectedIndex: printDialog.selectedDestinationIndex
                    containerHeight: Math.min(itemHeight * model.length, units.gu(18))
                    delegate: OptionSelectorDelegate {
                        text: modelData.displayName
                        subText: modelData.location || ""
                    }
                    onDelegateClicked: function(index) {
                        if (index >= 0 && index < model.length) {
                            printDialog.selectedDestinationIndex = index;
                        }
                    }
                }
            }

            Label {
                objectName: "printDialog.noPrintersHint"
                width: parent.width
                visible: !printDialog.printers || printDialog.printers.length === 0
                wrapMode: Text.WordWrap
                textSize: Label.Small
                color: printDialog.textSecondary
                text: i18n.tr("No physical printers detected. You can save the document as a PDF file.")
            }

            Column {
                id: printScopeSection
                objectName: "printDialog.scopeSection"
                width: parent.width
                spacing: units.gu(0.8)
                visible: printDialog.hasSelection

                Label {
                    text: i18n.tr("Content")
                    textSize: Label.Small
                    font.bold: true
                    color: printDialog.textSecondary
                }

                Row {
                    id: scopeRow
                    width: parent.width
                    spacing: units.gu(1)

                    Button {
                        objectName: "printDialog.wholePageButton"
                        width: (scopeRow.width - scopeRow.spacing) / 2
                        text: i18n.tr("Whole page")
                        enabled: !printDialog.busy
                        color: !printDialog.selectionOnly ? theme.palette.normal.focus : theme.palette.normal.foreground
                        onClicked: printDialog.selectionOnly = false
                    }

                    Button {
                        objectName: "printDialog.selectionOnlyButton"
                        width: (scopeRow.width - scopeRow.spacing) / 2
                        text: i18n.tr("Selection only")
                        enabled: !printDialog.busy
                        color: printDialog.selectionOnly ? theme.palette.normal.focus : theme.palette.normal.foreground
                        onClicked: printDialog.selectionOnly = true
                    }
                }

                Rectangle {
                    objectName: "printDialog.selectionPreviewBox"
                    visible: printDialog.selectionOnly && printDialog.selectedTextPreview.length > 0
                    width: parent.width
                    height: previewLbl.implicitHeight + units.dp(12)
                    radius: units.dp(4)
                    color: printDialog.toolbarBg
                    border.width: 1
                    border.color: printDialog.dividerColor

                    Label {
                        id: previewLbl
                        anchors {
                            left: parent.left
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                            leftMargin: units.dp(8)
                            rightMargin: units.dp(8)
                        }
                        text: printDialog.selectedTextPreview
                        textSize: Label.XSmall
                        color: printDialog.textSecondary
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
            }

            Label {
                text: i18n.tr("Paper size")
                textSize: Label.Small
                font.bold: true
                color: printDialog.textSecondary
            }

            OptionSelector {
                id: pageSizeSelector
                objectName: "printDialog.pageSizeSelector"
                width: parent.width
                enabled: !printDialog.busy
                model: printDialog.pageSizeOptions
                selectedIndex: printDialog.selectedPageSizeIndex
                containerHeight: Math.min(itemHeight * model.length, units.gu(22))
                delegate: OptionSelectorDelegate {
                    text: modelData.label
                }
                onDelegateClicked: function(index) {
                    if (index >= 0 && index < model.length) {
                        printDialog.selectedPageSizeIndex = index;
                    }
                }
            }

            Label {
                text: i18n.tr("Orientation")
                textSize: Label.Small
                font.bold: true
                color: printDialog.textSecondary
            }

            Row {
                id: orientationRow
                width: parent.width
                spacing: units.gu(1)

                Button {
                    objectName: "printDialog.portraitButton"
                    width: (orientationRow.width - orientationRow.spacing) / 2
                    text: i18n.tr("Portrait")
                    enabled: !printDialog.busy
                    color: !printDialog.landscapeMode ? theme.palette.normal.focus : theme.palette.normal.foreground
                    onClicked: printDialog.landscapeMode = false
                }

                Button {
                    objectName: "printDialog.landscapeButton"
                    width: (orientationRow.width - orientationRow.spacing) / 2
                    text: i18n.tr("Landscape")
                    enabled: !printDialog.busy
                    color: printDialog.landscapeMode ? theme.palette.normal.focus : theme.palette.normal.foreground
                    onClicked: printDialog.landscapeMode = true
                }
            }

            // Physical CUPS printer options
            Column {
                id: physicalPrinterOptions
                width: parent.width
                spacing: units.gu(1)
                visible: !printDialog.isSaveAsPdf

                Row {
                    width: parent.width
                    spacing: units.gu(1)

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: i18n.tr("Copies")
                        width: units.gu(10)
                    }

                    Button {
                        objectName: "printDialog.copiesMinus"
                        width: units.gu(5)
                        text: "−"
                        enabled: !printDialog.busy && printDialog.copiesCount > 1
                        onClicked: printDialog.copiesCount = Math.max(1, printDialog.copiesCount - 1)
                    }

                    Label {
                        objectName: "printDialog.copiesValue"
                        anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignHCenter
                        width: units.gu(5)
                        text: String(printDialog.copiesCount)
                        font.bold: true
                    }

                    Button {
                        objectName: "printDialog.copiesPlus"
                        width: units.gu(5)
                        text: "+"
                        enabled: !printDialog.busy && printDialog.copiesCount < 99
                        onClicked: printDialog.copiesCount = Math.min(99, printDialog.copiesCount + 1)
                    }
                }

                TextField {
                    id: pageRangeField
                    objectName: "printDialog.pageRangeField"
                    width: parent.width
                    enabled: !printDialog.busy
                    text: printDialog.pageRangeText
                    onTextChanged: {
                        if (printDialog.pageRangeText !== text) {
                            printDialog.pageRangeText = text;
                        }
                    }
                    placeholderText: i18n.tr("Pages: All (or e.g. 1-3, 5)")
                }

                Label {
                    objectName: "printDialog.pageRangeError"
                    width: parent.width
                    visible: printDialog.pageRangeError.length > 0
                    wrapMode: Text.WordWrap
                    textSize: Label.XSmall
                    color: theme.palette.normal.negative
                    text: printDialog.pageRangeError
                }

                Row {
                    width: parent.width
                    spacing: units.gu(1)

                    CheckBox {
                        id: duplexCheckBox
                        objectName: "printDialog.duplexCheckBox"
                        enabled: !printDialog.busy
                        checked: printDialog.duplexMode
                        onTriggered: printDialog.duplexMode = checked
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: i18n.tr("Print on both sides")
                    }
                }
            }

            // Save as PDF options
            Column {
                id: saveAsPdfOptions
                width: parent.width
                spacing: units.gu(1)
                visible: printDialog.isSaveAsPdf

                Label {
                    text: i18n.tr("File name")
                    textSize: Label.Small
                    font.bold: true
                    color: printDialog.textSecondary
                }

                Row {
                    width: parent.width
                    spacing: units.gu(1)

                    TextField {
                        id: fileNameField
                        objectName: "printDialog.fileNameField"
                        width: parent.width - browseBtn.width - parent.spacing
                        enabled: !printDialog.busy
                        text: printDialog.fileNameText
                        onTextChanged: {
                            if (printDialog.fileNameText !== text) {
                                printDialog.fileNameText = text;
                            }
                        }
                        onAccepted: printDialog.submitJob()
                    }

                    Button {
                        id: browseBtn
                        objectName: "printDialog.browseButton"
                        width: units.gu(10)
                        text: i18n.tr("Browse…")
                        enabled: !printDialog.busy
                        color: theme.palette.normal.foreground
                        property var activeBrowseDialog: null
                        Component.onDestruction: {
                            if (activeBrowseDialog) {
                                activeBrowseDialog.__decisionMade = true;
                                PopupUtils.close(activeBrowseDialog);
                                activeBrowseDialog = null;
                            }
                        }
                        onClicked: {
                            if (activeBrowseDialog) {
                                return;
                            }
                            var currentPath = printDialog.suggestedDirectory + "/" + (printDialog.fileNameText.trim() || printDialog.suggestedFileName);
                            var dlg = PopupUtils.open(Qt.resolvedUrl("WebFileDialog.qml"), printDialog, {
                                mode: 3,
                                defaultFileName: currentPath,
                                acceptedMimeTypes: [".pdf"]
                            });
                            if (!dlg) {
                                return;
                            }
                            activeBrowseDialog = dlg;
                            dlg.accepted.connect(function(files) {
                                activeBrowseDialog = null;
                                if (!files || files.length === 0) {
                                    return;
                                }
                                var chosen = String(files[0] || "");
                                if (chosen.length === 0) {
                                    return;
                                }
                                if (!chosen.toLowerCase().endsWith(".pdf")) {
                                    chosen += ".pdf";
                                }
                                var slash = chosen.lastIndexOf("/");
                                if (slash > 0) {
                                    printDialog.suggestedDirectory = chosen.substring(0, slash);
                                    printDialog.fileNameText = chosen.substring(slash + 1);
                                } else {
                                    printDialog.fileNameText = chosen;
                                }
                            });
                            dlg.rejected.connect(function() {
                                activeBrowseDialog = null;
                            });
                        }
                    }
                }

                Label {
                    objectName: "printDialog.directoryLabel"
                    width: parent.width
                    elide: Text.ElideMiddle
                    textSize: Label.Small
                    color: printDialog.textSecondary
                    text: i18n.tr("Folder: %1").arg(printDialog.suggestedDirectory)
                }
            }

            Label {
                id: statusLabel
                objectName: "printDialog.statusLabel"
                width: parent.width
                visible: printDialog.statusMessage.length > 0
                wrapMode: Text.WordWrap
                textSize: Label.Small
                color: printDialog.statusIsError ? theme.palette.normal.negative : printDialog.textSecondary
                text: printDialog.statusMessage
            }
        }
    }

    // Main Dialog Surface (centered modal card on Desktop, full-screen edge-to-edge on Mobile)
    Rectangle {
        id: card
        objectName: "printDialog.card"
        readonly property real parentW: printDialog.parent ? printDialog.parent.width : 1024
        readonly property real parentH: printDialog.parent ? printDialog.parent.height : 740
        width: printDialog.wideLayout ? Math.min(1040, Math.max(720, parentW - 48)) : parentW
        height: printDialog.wideLayout ? Math.min(760, Math.max(420, parentH - 48)) : parentH
        anchors.centerIn: parent
        radius: printDialog.wideLayout ? units.dp(8) : 0
        color: printDialog.wideLayout ? printDialog.cardBg : printDialog.canvasBg
        border.width: printDialog.wideLayout ? 1 : 0
        border.color: printDialog.dividerColor
        clip: true

        MouseArea {
            anchors.fill: parent
            z: -1
        }

        // =====================================================================
        // SHARED LIVE PREVIEW PANE (Left column on Desktop, Full-height below top bar on Mobile)
        // =====================================================================
        Rectangle {
            id: previewPane
            objectName: "printDialog.previewPane"
            x: 0
            y: printDialog.wideLayout ? 0 : mobileHeaderBaseHeight
            width: printDialog.wideLayout ? Math.max(320, card.width - units.dp(348)) : card.width
            height: printDialog.wideLayout ? card.height : Math.max(120, card.height - mobileHeaderBaseHeight)
            color: printDialog.canvasBg
            clip: true

            readonly property real mobileHeaderBaseHeight: units.dp(48) + units.dp(50)

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Desktop-only preview toolbar (Mobile uses the Android-style top App Bar + per-page checkboxes)
                Rectangle {
                    id: previewToolbar
                    visible: printDialog.wideLayout
                    Layout.fillWidth: true
                    Layout.preferredHeight: units.dp(42)
                    color: printDialog.toolbarBg

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: units.dp(12)
                        anchors.rightMargin: units.dp(8)
                        spacing: units.dp(6)

                        Icon {
                            name: "document-print"
                            width: units.dp(16)
                            height: units.dp(16)
                            color: printDialog.textSecondary
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Label {
                            objectName: "printDialog.previewTitle"
                            text: i18n.tr("Print preview")
                            textSize: Label.Small
                            font.bold: true
                            color: printDialog.textPrimary
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Rectangle {
                            visible: !printDialog.previewLoading || printDialog.displayedPageCount > 0
                            radius: units.dp(10)
                            color: printDialog.darkTheme ? "#2F353B" : "#E1E6EC"
                            Layout.preferredHeight: units.dp(22)
                            Layout.preferredWidth: pageCounterLabel.implicitWidth + units.dp(16)
                            Layout.alignment: Qt.AlignVCenter

                            Label {
                                id: pageCounterLabel
                                objectName: "printDialog.previewPageCounter"
                                anchors.centerIn: parent
                                textSize: Label.XSmall
                                font.bold: true
                                color: printDialog.textPrimary
                                text: {
                                    if (printDialog.displayedPageCount > 0) {
                                        var cur = Math.max(1, Math.min(printDialog.currentPreviewPage, printDialog.displayedPageCount));
                                        if (printDialog.parsedRangeInfo && printDialog.parsedRangeInfo.filtered && printDialog.parsedRangeInfo.valid) {
                                            return i18n.tr("%1 / %2 (selected)").arg(cur).arg(printDialog.displayedPageCount);
                                        }
                                        if (printDialog.previewTotalPages > printDialog.displayedPageCount) {
                                            return i18n.tr("%1 / %2").arg(cur).arg(printDialog.previewTotalPages);
                                        }
                                        return i18n.tr("%1 / %2").arg(cur).arg(printDialog.displayedPageCount);
                                    }
                                    return printDialog.previewLoading ? i18n.tr("Loading…") : "0 / 0";
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Row {
                            spacing: units.dp(2)
                            visible: printDialog.displayedPageCount > 1
                            Layout.alignment: Qt.AlignVCenter

                            Button {
                                objectName: "printDialog.previewPrevPage"
                                width: units.dp(28)
                                height: units.dp(28)
                                leftPadding: 4; rightPadding: 4; topPadding: 2; bottomPadding: 2
                                iconName: "previous"
                                enabled: printDialog.currentPreviewPage > 1
                                onClicked: printDialog.scrollToPreviewIndex(printDialog.currentPreviewPage - 2)
                            }

                            Button {
                                objectName: "printDialog.previewNextPage"
                                width: units.dp(28)
                                height: units.dp(28)
                                leftPadding: 4; rightPadding: 4; topPadding: 2; bottomPadding: 2
                                iconName: "next"
                                enabled: printDialog.currentPreviewPage < printDialog.displayedPageCount
                                onClicked: printDialog.scrollToPreviewIndex(printDialog.currentPreviewPage)
                            }
                        }

                        Row {
                            spacing: units.dp(2)
                            Layout.alignment: Qt.AlignVCenter

                            Button {
                                objectName: "printDialog.previewZoomOut"
                                width: units.dp(28)
                                height: units.dp(28)
                                leftPadding: 4; rightPadding: 4; topPadding: 2; bottomPadding: 2
                                iconName: "zoom-out"
                                enabled: printDialog.previewZoom > 0.51 && printDialog.displayedPageCount > 0
                                onClicked: printDialog.adjustPreviewZoom(-0.25)
                            }

                            Button {
                                objectName: "printDialog.previewZoomReset"
                                width: units.dp(50)
                                height: units.dp(28)
                                leftPadding: 4; rightPadding: 4; topPadding: 2; bottomPadding: 2
                                text: Math.round(printDialog.previewZoom * 100) + "%"
                                enabled: printDialog.displayedPageCount > 0
                                onClicked: printDialog.previewZoom = 1.0
                            }

                            Button {
                                objectName: "printDialog.previewZoomIn"
                                width: units.dp(28)
                                height: units.dp(28)
                                leftPadding: 4; rightPadding: 4; topPadding: 2; bottomPadding: 2
                                iconName: "zoom-in"
                                enabled: printDialog.previewZoom < 1.99 && printDialog.displayedPageCount > 0
                                onClicked: printDialog.adjustPreviewZoom(0.25)
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: printDialog.dividerColor
                    }
                }

                // Scrollable preview canvas
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    Flickable {
                        id: previewFlickable
                        objectName: "printDialog.previewList"
                        anchors.fill: parent
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        readonly property real baseSheetWidth: {
                            var padX = printDialog.wideLayout ? units.dp(36) : units.dp(32);
                            var availW = Math.max(140, width - padX);
                            var availH = Math.max(140, height - units.dp(56));
                            var ratio = printDialog.currentPageAspectRatio;
                            if (!printDialog.wideLayout) {
                                // Mobile: large, clean full-width paper sheets like Android Print Preview
                                return Math.max(180, Math.min(availW, units.dp(520)));
                            }
                            var fitByHeight = availH * ratio;
                            var fitW = Math.max(220, Math.min(availW, fitByHeight));
                            return Math.max(120, Math.min(availW, fitW));
                        }
                        readonly property real sheetWidth: Math.round(baseSheetWidth * (printDialog.wideLayout ? printDialog.previewZoom : 1.0))
                        contentWidth: Math.max(width, sheetWidth + units.dp(32))
                        contentHeight: pagesColumn.y + pagesColumn.implicitHeight + units.dp(24)
                        onContentYChanged: printDialog.updateCurrentPageFromScroll()

                        WheelHandler {
                            enabled: printDialog.wideLayout
                            acceptedModifiers: Qt.ControlModifier
                            onWheel: function(event) {
                                if (event.angleDelta.y > 0) {
                                    printDialog.adjustPreviewZoom(0.15);
                                } else if (event.angleDelta.y < 0) {
                                    printDialog.adjustPreviewZoom(-0.15);
                                }
                            }
                        }

                        Column {
                            id: pagesColumn
                            y: printDialog.wideLayout ? units.dp(16) : units.dp(28)
                            width: previewFlickable.contentWidth
                            spacing: printDialog.wideLayout ? units.dp(16) : units.dp(20)

                            Repeater {
                                id: previewRepeater
                                model: printDialog.displayedPreviewPages

                                Item {
                                    id: sheetWrapper
                                    objectName: "printDialog.previewPage_" + modelData.pageNumber
                                    readonly property bool pageIncluded: printDialog.isPageIncluded(modelData.pageNumber)
                                    width: pagesColumn.width
                                    height: sheetCard.height + (printDialog.wideLayout ? (desktopPageCaption.implicitHeight + units.dp(6)) : (mobilePageFooter.height + units.dp(10)))

                                    // Soft sheet elevation shadow
                                    Rectangle {
                                        x: sheetCard.x + units.dp(1)
                                        y: sheetCard.y + units.dp(3)
                                        width: sheetCard.width
                                        height: sheetCard.height
                                        radius: units.dp(2)
                                        color: printDialog.darkTheme ? Qt.rgba(0, 0, 0, 0.48) : Qt.rgba(0, 0, 0, 0.14)
                                        opacity: (!printDialog.wideLayout && !sheetWrapper.pageIncluded) ? 0.35 : 1.0
                                    }

                                    // Crisp white paper sheet
                                    Rectangle {
                                        id: sheetCard
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: previewFlickable.sheetWidth
                                        height: {
                                            if (sheetImage.status === Image.Ready && sheetImage.sourceSize.width > 0 && sheetImage.sourceSize.height > 0) {
                                                return Math.round(width * (sheetImage.sourceSize.height / sheetImage.sourceSize.width));
                                            }
                                            return Math.round(width / Math.max(0.4, printDialog.currentPageAspectRatio));
                                        }
                                        color: "#FFFFFF"
                                        border.width: 1
                                        border.color: printDialog.sheetBorder
                                        radius: units.dp(1)
                                        clip: true
                                        opacity: (!printDialog.wideLayout && !sheetWrapper.pageIncluded) ? 0.42 : 1.0

                                        Behavior on opacity {
                                            NumberAnimation { duration: 120 }
                                        }

                                        Image {
                                            id: sheetImage
                                            objectName: "printDialog.previewImage_" + modelData.pageNumber
                                            anchors.fill: parent
                                            anchors.margins: 1
                                            source: modelData.url || ""
                                            asynchronous: true
                                            cache: false
                                            mipmap: true
                                            smooth: true
                                            fillMode: Image.PreserveAspectFit
                                            opacity: printDialog.previewLoading ? 0.55 : 1.0

                                            Behavior on opacity {
                                                NumberAnimation { duration: 120 }
                                            }
                                        }
                                    }

                                    // Desktop caption: "Page N"
                                    Label {
                                        id: desktopPageCaption
                                        visible: printDialog.wideLayout
                                        anchors.top: sheetCard.bottom
                                        anchors.topMargin: units.dp(4)
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: i18n.tr("Page %1").arg(modelData.pageNumber)
                                        textSize: Label.XSmall
                                        color: printDialog.textSecondary
                                    }

                                    // Mobile per-page checkbox + "N/Total" fraction (Android Print Preview pattern in Morph styling)
                                    Row {
                                        id: mobilePageFooter
                                        visible: !printDialog.wideLayout
                                        anchors.top: sheetCard.bottom
                                        anchors.topMargin: units.dp(10)
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        height: units.dp(28)
                                        spacing: units.dp(10)

                                        Item {
                                            id: pageCheckHitArea
                                            objectName: "printDialog.mobilePageCheck_" + modelData.pageNumber
                                            width: units.dp(28)
                                            height: units.dp(28)
                                            anchors.verticalCenter: parent.verticalCenter

                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: units.dp(21)
                                                height: units.dp(21)
                                                radius: units.dp(4)
                                                color: sheetWrapper.pageIncluded ? printDialog.accentBlue : printDialog.mobileSurfaceBg
                                                border.width: sheetWrapper.pageIncluded ? 1 : 1.5
                                                border.color: sheetWrapper.pageIncluded ? Qt.darker(printDialog.accentBlue, 1.15) : printDialog.textSecondary

                                                Icon {
                                                    anchors.centerIn: parent
                                                    width: units.dp(13)
                                                    height: units.dp(13)
                                                    name: "tick"
                                                    color: "#FFFFFF"
                                                    visible: sheetWrapper.pageIncluded
                                                }
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: printDialog.togglePageIncluded(modelData.pageNumber)
                                            }
                                        }

                                        Label {
                                            objectName: "printDialog.mobilePageFraction_" + modelData.pageNumber
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData.pageNumber + "/" + Math.max(printDialog.previewTotalPages, printDialog.displayedPageCount)
                                            textSize: Label.Small
                                            font.weight: Font.Medium
                                            color: sheetWrapper.pageIncluded ? printDialog.textPrimary : printDialog.textSecondary
                                        }
                                    }
                                }
                            }

                            // Truncated preview notice for huge documents (>30 pages)
                            Rectangle {
                                visible: printDialog.previewTotalPages > printDialog.previewImageUrls.length && printDialog.previewImageUrls.length > 0
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.min(previewFlickable.width - units.dp(32), units.dp(420))
                                height: truncatedNoticeLabel.implicitHeight + units.dp(14)
                                radius: units.dp(6)
                                color: printDialog.toolbarBg
                                border.width: 1
                                border.color: printDialog.dividerColor

                                Label {
                                    id: truncatedNoticeLabel
                                    anchors.fill: parent
                                    anchors.margins: units.dp(7)
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.WordWrap
                                    textSize: Label.XSmall
                                    color: printDialog.textSecondary
                                    text: i18n.tr("Showing first %1 of %2 pages in preview. All pages will be printed.")
                                        .arg(printDialog.previewImageUrls.length)
                                        .arg(printDialog.previewTotalPages)
                                }
                            }
                        }
                    }

                    // Loading overlay
                    Rectangle {
                        id: previewLoadingOverlay
                        objectName: "printDialog.previewLoadingOverlay"
                        anchors.fill: parent
                        visible: printDialog.previewLoading
                        color: printDialog.displayedPageCount > 0
                            ? Qt.rgba(printDialog.darkTheme ? 0.08 : 0.92, printDialog.darkTheme ? 0.09 : 0.94, printDialog.darkTheme ? 0.11 : 0.96, 0.55)
                            : "transparent"

                        Rectangle {
                            anchors.centerIn: parent
                            width: loadingRow.implicitWidth + units.dp(28)
                            height: loadingRow.implicitHeight + units.dp(18)
                            radius: units.dp(8)
                            color: printDialog.cardBg
                            border.width: 1
                            border.color: printDialog.dividerColor

                            Row {
                                id: loadingRow
                                anchors.centerIn: parent
                                spacing: units.dp(10)

                                ActivityIndicator {
                                    running: printDialog.previewLoading
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: i18n.tr("Generating preview…")
                                    textSize: Label.Small
                                    color: printDialog.textPrimary
                                }
                            }
                        }
                    }

                    // Error fallback box
                    Rectangle {
                        id: previewErrorBox
                        objectName: "printDialog.previewErrorBox"
                        visible: !printDialog.previewLoading && printDialog.previewError.length > 0 && printDialog.displayedPageCount === 0
                        anchors.centerIn: parent
                        width: Math.min(parent.width - units.dp(32), units.dp(340))
                        height: errCol.implicitHeight + units.dp(28)
                        radius: units.dp(8)
                        color: printDialog.cardBg
                        border.width: 1
                        border.color: printDialog.dividerColor

                        Column {
                            id: errCol
                            anchors.centerIn: parent
                            width: parent.width - units.dp(28)
                            spacing: units.dp(10)

                            Label {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                font.bold: true
                                textSize: Label.Medium
                                color: printDialog.textPrimary
                                text: i18n.tr("Preview unavailable")
                            }

                            Label {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                textSize: Label.Small
                                color: printDialog.textSecondary
                                text: printDialog.previewError
                            }

                            Button {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: i18n.tr("Retry preview")
                                iconName: "reload"
                                onClicked: printDialog.emitPreviewRequest()
                            }
                        }
                    }

                    // Mobile floating status pill (visible when drawer is collapsed and busy/error)
                    Rectangle {
                        visible: !printDialog.wideLayout && !printDialog.mobileOptionsExpanded && printDialog.statusMessage.length > 0
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: units.dp(14)
                        width: Math.min(parent.width - units.dp(32), mobileStatusLbl.implicitWidth + units.dp(28))
                        height: mobileStatusLbl.implicitHeight + units.dp(14)
                        radius: units.dp(16)
                        color: printDialog.statusIsError ? theme.palette.normal.negative : printDialog.mobileSurfaceBg
                        border.width: 1
                        border.color: printDialog.statusIsError ? Qt.darker(theme.palette.normal.negative, 1.15) : printDialog.dividerColor

                        Label {
                            id: mobileStatusLbl
                            anchors.centerIn: parent
                            width: Math.min(implicitWidth, previewPane.width - units.dp(60))
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            textSize: Label.Small
                            color: printDialog.statusIsError ? "#FFFFFF" : printDialog.textPrimary
                            text: printDialog.statusMessage
                        }
                    }
                }
            }

            // Vertical divider between preview & settings on Desktop
            Rectangle {
                visible: printDialog.wideLayout
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 1
                color: printDialog.dividerColor
            }
        }

        // =====================================================================
        // DESKTOP RIGHT SIDEBAR (visible only when wideLayout === true)
        // =====================================================================
        Item {
            id: desktopSettingsPane
            objectName: "printDialog.settingsPane"
            visible: printDialog.wideLayout
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            width: units.dp(348)

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Desktop Header
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: headerCol.implicitHeight + units.dp(20)
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: units.dp(16)
                        anchors.rightMargin: units.dp(10)
                        anchors.topMargin: units.dp(10)
                        anchors.bottomMargin: units.dp(10)
                        spacing: units.dp(8)

                        Column {
                            id: headerCol
                            Layout.fillWidth: true
                            spacing: units.dp(2)

                            Label {
                                objectName: "printDialog.titleLabel"
                                width: parent.width
                                text: printDialog.title
                                textSize: Label.Large
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                color: printDialog.textPrimary
                            }

                            Label {
                                objectName: "printDialog.subtitleLabel"
                                visible: printDialog.subtitleText.length > 0
                                width: parent.width
                                text: printDialog.subtitleText
                                textSize: Label.Small
                                elide: Text.ElideRight
                                color: printDialog.textSecondary
                            }
                        }

                        Button {
                            objectName: "printDialog.closeButton"
                            Layout.preferredWidth: units.dp(30)
                            Layout.preferredHeight: units.dp(30)
                            Layout.alignment: Qt.AlignTop
                            leftPadding: 4; rightPadding: 4; topPadding: 2; bottomPadding: 2
                            iconName: "close"
                            enabled: !printDialog.busy
                            onClicked: {
                                printDialog.cancelled();
                                PopupUtils.close(printDialog);
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: printDialog.dividerColor
                    }
                }

                // Scrollable desktop settings body
                Flickable {
                    id: desktopSettingsFlickable
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: width
                    contentHeight: (desktopSettingsLoader.item ? desktopSettingsLoader.item.implicitHeight : 0) + units.dp(24)
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Loader {
                        id: desktopSettingsLoader
                        active: printDialog.wideLayout
                        x: units.dp(16)
                        y: units.dp(12)
                        width: desktopSettingsFlickable.width - units.dp(32)
                        sourceComponent: settingsFormComponent
                    }
                }

                // Sticky desktop footer (Cancel / Save PDF or Print)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: units.dp(58)
                    color: printDialog.toolbarBg

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 1
                        color: printDialog.dividerColor
                    }

                    Row {
                        id: buttonsRow
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: units.dp(16)
                        anchors.rightMargin: units.dp(16)
                        spacing: units.gu(1)

                        Button {
                            objectName: "printDialog.cancelButton"
                            width: (buttonsRow.width - buttonsRow.spacing) / 2
                            text: i18n.tr("Cancel")
                            enabled: !printDialog.busy
                            onClicked: {
                                printDialog.cancelled();
                                PopupUtils.close(printDialog);
                            }
                        }

                        Button {
                            objectName: "printDialog.confirmButton"
                            width: (buttonsRow.width - buttonsRow.spacing) / 2
                            text: printDialog.isSaveAsPdf ? i18n.tr("Save PDF") : i18n.tr("Print")
                            color: theme.palette.normal.positive
                            enabled: printDialog.canSubmit
                            onClicked: printDialog.submitJob()
                        }
                    }
                }
            }
        }

        // =====================================================================
        // MOBILE ANDROID-STYLE PRINT PREVIEW HEADER + EXPANDABLE DRAWER + FAB
        // (Styled in Morph Browser's Qt 6 Fusion design language)
        // =====================================================================
        // Dim scrim over preview when mobile options drawer or destination dropdown is open
        Rectangle {
            visible: !printDialog.wideLayout && (printDialog.mobileOptionsExpanded || printDialog.mobileDestMenuOpen)
            anchors.fill: parent
            z: 10
            color: Qt.rgba(0, 0, 0, 0.28)

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    printDialog.mobileDestMenuOpen = false;
                    printDialog.mobileOptionsExpanded = false;
                }
            }
        }

        Rectangle {
            id: mobileTopPanel
            objectName: "printDialog.mobileHeader"
            visible: !printDialog.wideLayout
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: mobileHeaderCol.implicitHeight
            z: 20
            color: printDialog.mobileSurfaceBg

            // Soft elevation shadow under expanded drawer
            Rectangle {
                visible: printDialog.mobileOptionsExpanded
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.bottom
                height: units.dp(6)
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, printDialog.darkTheme ? 0.36 : 0.12) }
                    GradientStop { position: 1.0; color: "transparent" }
                }
            }

            Column {
                id: mobileHeaderCol
                width: parent.width

                // Row 1: App Bar (←  Save as PDF ▾)
                Item {
                    width: parent.width
                    height: units.dp(48)

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: units.dp(6)
                        anchors.rightMargin: units.dp(12)
                        spacing: units.dp(6)

                        // Clean flat Back arrow button
                        Rectangle {
                            id: mobileBackBtn
                            objectName: "printDialog.mobileBackButton"
                            Layout.preferredWidth: units.dp(38)
                            Layout.preferredHeight: units.dp(38)
                            Layout.alignment: Qt.AlignVCenter
                            radius: units.dp(19)
                            color: mobileBackMa.pressed
                                ? (printDialog.darkTheme ? "#454A50" : "#E2E6EB")
                                : (mobileBackMa.containsMouse ? (printDialog.darkTheme ? "#3C4046" : "#F0F2F5") : "transparent")

                            Icon {
                                anchors.centerIn: parent
                                width: units.dp(20)
                                height: units.dp(20)
                                name: "back"
                                color: printDialog.textPrimary
                            }

                            MouseArea {
                                id: mobileBackMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                enabled: !printDialog.busy
                                onClicked: {
                                    printDialog.cancelled();
                                    PopupUtils.close(printDialog);
                                }
                            }
                        }

                        // Destination selector trigger ("Save as PDF ▾" / "<Printer> ▾")
                        Rectangle {
                            id: mobileDestTrigger
                            objectName: "printDialog.mobileDestinationTrigger"
                            Layout.fillWidth: true
                            Layout.preferredHeight: units.dp(38)
                            Layout.alignment: Qt.AlignVCenter
                            radius: units.dp(6)
                            color: mobileDestMa.pressed
                                ? (printDialog.darkTheme ? "#454A50" : "#E6EAEE")
                                : (mobileDestMa.containsMouse ? (printDialog.darkTheme ? "#3B4046" : "#F2F4F7") : "transparent")

                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: units.dp(6)
                                anchors.right: parent.right
                                anchors.rightMargin: units.dp(6)
                                spacing: units.dp(8)

                                Label {
                                    id: mobileDestLabel
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(implicitWidth, parent.width - units.dp(24))
                                    text: printDialog.currentDestination ? printDialog.currentDestination.shortName : i18n.tr("Save as PDF")
                                    textSize: Label.Large
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    color: printDialog.textPrimary
                                }

                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: units.dp(14)
                                    height: units.dp(14)
                                    name: printDialog.mobileDestMenuOpen ? "up" : "down"
                                    color: printDialog.textSecondary
                                }
                            }

                            MouseArea {
                                id: mobileDestMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                enabled: !printDialog.busy
                                onClicked: {
                                    printDialog.mobileDestMenuOpen = !printDialog.mobileDestMenuOpen;
                                    if (printDialog.mobileDestMenuOpen) {
                                        printDialog.mobileOptionsExpanded = false;
                                    }
                                }
                            }
                        }
                    }
                }

                // Row 2: Compact Summary Strip ("Copies: 1   Paper size: A4" + centered ⌄)
                Item {
                    id: mobileSummaryBar
                    objectName: "printDialog.mobileSummaryBar"
                    width: parent.width
                    height: units.dp(50)

                    MouseArea {
                        id: summaryToggleMa
                        objectName: "printDialog.mobileOptionsToggle"
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            printDialog.mobileDestMenuOpen = false;
                            printDialog.mobileOptionsExpanded = !printDialog.mobileOptionsExpanded;
                        }
                    }

                    // Summary key-value row (leaves room on right for the straddling FAB)
                    RowLayout {
                        anchors.left: parent.left
                        anchors.leftMargin: units.dp(16)
                        anchors.right: parent.right
                        anchors.rightMargin: units.dp(74)
                        anchors.top: parent.top
                        anchors.topMargin: units.dp(4)
                        spacing: units.dp(12)

                        // Left summary pair: Content (if selection), Copies (if printer), or Orientation (if Save PDF)
                        Row {
                            Layout.fillWidth: true
                            spacing: units.dp(5)

                            Label {
                                textSize: Label.Small
                                color: printDialog.textPrimary
                                text: {
                                    if (printDialog.hasSelection && printDialog.selectionOnly) {
                                        return i18n.tr("Content:");
                                    }
                                    return printDialog.isSaveAsPdf ? i18n.tr("Orientation:") : i18n.tr("Copies:");
                                }
                            }

                            Label {
                                textSize: Label.Small
                                font.weight: (printDialog.hasSelection && printDialog.selectionOnly) ? Font.DemiBold : Font.Normal
                                color: (printDialog.hasSelection && printDialog.selectionOnly) ? printDialog.accentBlue : printDialog.textSecondary
                                text: {
                                    if (printDialog.hasSelection && printDialog.selectionOnly) {
                                        return i18n.tr("Selection");
                                    }
                                    if (!printDialog.isSaveAsPdf) {
                                        return String(printDialog.copiesCount);
                                    }
                                    return printDialog.landscapeMode ? i18n.tr("Landscape") : i18n.tr("Portrait");
                                }
                            }
                        }

                        // Right summary pair: Paper size
                        Row {
                            spacing: units.dp(5)

                            Label {
                                textSize: Label.Small
                                color: printDialog.textPrimary
                                text: i18n.tr("Paper size:")
                            }

                            Label {
                                textSize: Label.Small
                                color: printDialog.textSecondary
                                text: printDialog.currentPageSizeName
                            }
                        }
                    }

                    // Centered expand / collapse chevron right above divider
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: units.dp(6)
                        width: units.dp(16)
                        height: units.dp(16)
                        name: printDialog.mobileOptionsExpanded ? "up" : "down"
                        color: printDialog.textPrimary
                    }
                }

                // Expandable Mobile Options Drawer
                Item {
                    id: mobileOptionsDrawer
                    objectName: "printDialog.mobileOptionsDrawer"
                    visible: printDialog.mobileOptionsExpanded
                    width: parent.width
                    readonly property real maxDrawerH: Math.max(units.dp(180), Math.round(card.height * 0.56))
                    readonly property real desiredDrawerH: (mobileSettingsLoader.item ? mobileSettingsLoader.item.implicitHeight : 0) + units.dp(32)
                    height: printDialog.mobileOptionsExpanded ? Math.min(maxDrawerH, desiredDrawerH) : 0
                    clip: true

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 1
                        color: printDialog.dividerColor
                    }

                    Flickable {
                        id: mobileSettingsFlickable
                        anchors.fill: parent
                        anchors.topMargin: 1
                        contentWidth: width
                        contentHeight: (mobileSettingsLoader.item ? mobileSettingsLoader.item.implicitHeight : 0) + units.dp(32)
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        Loader {
                            id: mobileSettingsLoader
                            active: !printDialog.wideLayout
                            x: units.dp(16)
                            y: units.dp(12)
                            width: mobileSettingsFlickable.width - units.dp(32)
                            sourceComponent: settingsFormComponent
                        }
                    }
                }

                // Crisp divider line along the bottom of mobileTopPanel
                Rectangle {
                    width: parent.width
                    height: 1
                    color: printDialog.dividerColor
                }
            }
        }

        // Circular Save/Print FAB straddling the bottom-right divider edge (like Android Print Preview, styled in Morph blue)
        Item {
            id: mobileFabContainer
            visible: !printDialog.wideLayout
            z: 30
            width: units.dp(54)
            height: units.dp(54)
            anchors.right: parent.right
            anchors.rightMargin: units.dp(14)
            y: mobileTopPanel.height - height / 2

            // Soft circular drop shadow
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: units.dp(4)
                width: units.dp(48)
                height: units.dp(48)
                radius: units.dp(24)
                color: printDialog.darkTheme ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0, 0, 0, 0.24)
            }

            Rectangle {
                id: mobileFabButton
                objectName: "printDialog.mobileFabButton"
                anchors.centerIn: parent
                width: units.dp(48)
                height: units.dp(48)
                radius: units.dp(24)
                color: {
                    if (!printDialog.canSubmit) {
                        return Qt.rgba(printDialog.accentBlue.r, printDialog.accentBlue.g, printDialog.accentBlue.b, 0.45);
                    }
                    if (mobileFabMa.pressed) {
                        return Qt.darker(printDialog.accentBlue, 1.15);
                    }
                    if (mobileFabMa.containsMouse) {
                        return Qt.lighter(printDialog.accentBlue, 1.07);
                    }
                    return printDialog.accentBlue;
                }
                border.width: 1
                border.color: Qt.darker(printDialog.accentBlue, 1.18)

                Icon {
                    anchors.centerIn: parent
                    width: units.dp(22)
                    height: units.dp(22)
                    name: printDialog.isSaveAsPdf ? "save" : "document-print"
                    color: "#FFFFFF"
                    visible: !printDialog.busy
                }

                ActivityIndicator {
                    anchors.centerIn: parent
                    running: printDialog.busy
                    visible: printDialog.busy
                }

                MouseArea {
                    id: mobileFabMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: printDialog.canSubmit ? Qt.PointingHandCursor : Qt.ArrowCursor
                    enabled: printDialog.canSubmit
                    onClicked: printDialog.submitJob()
                }
            }
        }

        // Mobile Destination Dropdown Popup
        Rectangle {
            id: mobileDestMenu
            objectName: "printDialog.mobileDestinationMenu"
            visible: !printDialog.wideLayout && printDialog.mobileDestMenuOpen
            z: 40
            x: units.dp(12)
            y: units.dp(46)
            width: Math.min(card.width - units.dp(24), units.dp(320))
            height: Math.min(destMenuCol.implicitHeight + units.dp(8), Math.round(card.height * 0.5))
            radius: units.dp(6)
            color: printDialog.mobileSurfaceBg
            border.width: 1
            border.color: printDialog.dividerColor
            clip: true

            Flickable {
                anchors.fill: parent
                anchors.margins: units.dp(4)
                contentWidth: width
                contentHeight: destMenuCol.implicitHeight
                clip: true

                Column {
                    id: destMenuCol
                    width: parent.width
                    spacing: units.dp(2)

                    Repeater {
                        model: printDialog.destinationOptions

                        Rectangle {
                            width: destMenuCol.width
                            height: units.dp(42)
                            radius: units.dp(4)
                            readonly property bool isSelected: index === printDialog.selectedDestinationIndex
                            color: destItemMa.pressed
                                ? (printDialog.darkTheme ? "#3F464E" : "#DCEAF6")
                                : (isSelected ? (printDialog.darkTheme ? "#2B4D69" : "#E5F1FB")
                                              : (destItemMa.containsMouse ? (printDialog.darkTheme ? "#3A3F45" : "#F3F5F8") : "transparent"))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: units.dp(10)
                                anchors.rightMargin: units.dp(10)
                                spacing: units.dp(8)

                                Icon {
                                    width: units.dp(16)
                                    height: units.dp(16)
                                    name: modelData.isSaveAsPdf ? "save" : "document-print"
                                    color: isSelected ? printDialog.accentBlue : printDialog.textSecondary
                                    Layout.alignment: Qt.AlignVCenter
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    text: modelData.displayName
                                    textSize: Label.Small
                                    font.weight: isSelected ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                    color: printDialog.textPrimary
                                }

                                Icon {
                                    visible: isSelected
                                    width: units.dp(14)
                                    height: units.dp(14)
                                    name: "tick"
                                    color: printDialog.accentBlue
                                    Layout.alignment: Qt.AlignVCenter
                                }
                            }

                            MouseArea {
                                id: destItemMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    printDialog.selectedDestinationIndex = index;
                                    printDialog.mobileDestMenuOpen = false;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
