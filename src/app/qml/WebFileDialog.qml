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
import Morph.Ui 1.0
import webbrowsercommon.private 0.1

/**
 * Pure Qt 6 in-window file/folder chooser rendered inside the active
 * QQuickWindow overlay (zero secondary Wayland xdg_toplevel / xdg_popup
 * surfaces, preventing Lomiri/qtmir/Mir ChildWindowTree crashes).
 *
 * Supports:
 *   mode 0 = FileModeOpen (single existing file)
 *   mode 1 = FileModeOpenMultiple (multi-file)
 *   mode 2 = FileModeUploadFolder (single or multi-folder)
 *   mode 3 = FileModeSave (save file path)
 */
PopupBase {
    id: root
    objectName: "webFileDialog"

    z: 20500
    autoClose: false
    grabDismissAreaEvents: true
    __dimBackground: true
    __dimBackgroundColor: Qt.rgba(0, 0, 0, 0.45)

    // Input configuration
    property int mode: 0
    property string defaultFileName: ""
    property var acceptedMimeTypes: []

    // Resolved configuration
    property string dialogTitle: i18n.tr("Open File")
    property string acceptButtonLabel: i18n.tr("Open")
    property bool multiSelect: false
    property bool directoriesOnly: false
    property bool isSave: false
    property var sidebarEntries: []
    property var filterEntries: []
    property int activeFilterIndex: 0

    // Directory & view state
    property string currentDirectory: ""
    property string parentDirectory: ""
    property var breadcrumbs: []
    property var directoryEntries: []
    property bool showHidden: false
    property string sortBy: "name"
    property bool sortDescending: false
    property var backHistory: []
    property var forwardHistory: []
    property string statusError: ""

    // Selection state
    property var selectedMap: ({})
    property int selectedCount: 0
    property int selectedSelectableCount: 0
    property int anchorRow: -1
    property int currentRow: -1
    property int hoveredRow: -1
    property bool androidSelectMode: false
    property bool filterMenuOpen: false
    property bool newFolderBarOpen: false
    property bool pathEditMode: false

    // Compatibility/introspection properties
    readonly property int fileMode: mode
    readonly property var nameFilters: {
        var out = [];
        for (var i = 0; i < filterEntries.length; ++i) {
            out.push(filterEntries[i].label || "");
        }
        return out;
    }
    readonly property bool compactLayout: dialogCard.width < 560
    readonly property int rowHeight: compactLayout ? 40 : 30

    property bool __decisionMade: false
    property bool __initialized: false

    signal accepted(var files)
    signal rejected()

    readonly property bool darkTheme: theme.dark
    readonly property color bgCard: darkTheme ? "#232629" : "#F5F6F8"
    readonly property color bgSurface: darkTheme ? "#1B1E20" : "#FFFFFF"
    readonly property color bgSidebar: darkTheme ? "#1F2225" : "#ECEFF3"
    readonly property color bgHeader: darkTheme ? "#2A2E32" : "#F0F2F5"
    readonly property color borderColor: darkTheme ? "#3F454C" : "#CFD5DD"
    readonly property color subtleBorder: darkTheme ? "#31363B" : "#E3E7EC"
    readonly property color textPrimary: darkTheme ? "#F1F3F5" : "#15171A"
    readonly property color textSecondary: darkTheme ? "#A6B0BA" : "#5B6570"
    readonly property color hoverFill: darkTheme ? "#263647" : "#E5F3FF"
    readonly property color selectedFill: darkTheme ? "#214366" : "#CCE8FF"
    readonly property color selectedBorder: darkTheme ? "#3D7AB8" : "#99D1FF"
    readonly property color selectedHoverFill: darkTheme ? "#28507A" : "#BDE0FF"
    readonly property color accentBlue: "#0078D7"

    function isSelectableEntry(entry) {
        if (!entry) return false;
        return directoriesOnly ? !!entry.isDir : !entry.isDir;
    }

    function activeGlobs() {
        if (directoriesOnly || activeFilterIndex < 0 || activeFilterIndex >= filterEntries.length) {
            return [];
        }
        var f = filterEntries[activeFilterIndex];
        return (f && f.globs) ? f.globs : [];
    }

    function computeSelectedCount(mapObj) {
        var c = 0;
        for (var k in mapObj) {
            if (Object.prototype.hasOwnProperty.call(mapObj, k) && mapObj[k]) {
                c++;
            }
        }
        return c;
    }

    function applySelectionMap(nextMap, syncFileName) {
        selectedMap = nextMap;
        selectedCount = computeSelectedCount(nextMap);
        var selSelectable = 0;
        for (var i = 0; i < directoryEntries.length; ++i) {
            var e = directoryEntries[i];
            if (e && nextMap[e.path] && isSelectableEntry(e)) {
                selSelectable++;
            }
        }
        selectedSelectableCount = selSelectable;
        if (androidSelectMode && selectedSelectableCount === 0 && !viewportMouse.pressActive) {
            androidSelectMode = false;
        }
        if (syncFileName !== false) {
            syncFileNameFieldFromSelection();
        }
    }

    function clearSelection() {
        applySelectionMap({}, true);
        anchorRow = -1;
        currentRow = -1;
        if (androidSelectMode) {
            androidSelectMode = false;
        }
    }

    function getSelectedPaths() {
        var paths = [];
        for (var i = 0; i < directoryEntries.length; ++i) {
            var e = directoryEntries[i];
            if (e && selectedMap[e.path]) {
                paths.push(e.path);
            }
        }
        return paths;
    }

    function getSelectedSelectablePaths() {
        var paths = [];
        for (var i = 0; i < directoryEntries.length; ++i) {
            var e = directoryEntries[i];
            if (e && selectedMap[e.path] && isSelectableEntry(e)) {
                paths.push(e.path);
            }
        }
        return paths;
    }

    function getSelectedNames() {
        var names = [];
        for (var i = 0; i < directoryEntries.length; ++i) {
            var e = directoryEntries[i];
            if (e && selectedMap[e.path]) {
                names.push(e.name);
            }
        }
        return names;
    }

    function findRowByName(name) {
        for (var i = 0; i < directoryEntries.length; ++i) {
            if (directoryEntries[i] && directoryEntries[i].name === name) {
                return i;
            }
        }
        return -1;
    }

    function rowRectInViewport(rowIndex) {
        if (rowIndex < 0 || rowIndex >= directoryEntries.length) {
            return Qt.rect(0, 0, 0, 0);
        }
        var y = rowIndex * rowHeight - fileList.contentY;
        return Qt.rect(0, y, fileList.width, rowHeight);
    }

    function syncFileNameFieldFromSelection() {
        if (isSave) {
            var selFiles = getSelectedSelectablePaths();
            if (selFiles.length === 1) {
                var row = -1;
                for (var i = 0; i < directoryEntries.length; ++i) {
                    if (directoryEntries[i].path === selFiles[0]) {
                        row = i;
                        break;
                    }
                }
                if (row >= 0) {
                    fileNameField.text = directoryEntries[row].name;
                }
            }
            return;
        }
        var selNames = [];
        for (var j = 0; j < directoryEntries.length; ++j) {
            var e = directoryEntries[j];
            if (e && selectedMap[e.path] && isSelectableEntry(e)) {
                selNames.push(e.name);
            }
        }
        if (directoriesOnly) {
            // Mirror QFileDialog directory behavior: clear fileNameField unless
            // exactly one child folder is highlighted.
            fileNameField.text = (selNames.length === 1) ? selNames[0] : "";
        } else if (selNames.length === 1) {
            fileNameField.text = selNames[0];
        } else if (selNames.length > 1) {
            var quoted = [];
            for (var k = 0; k < selNames.length; ++k) {
                quoted.push("\"" + selNames[k] + "\"");
            }
            fileNameField.text = quoted.join(" ");
        } else {
            fileNameField.text = "";
        }
    }

    function setDirectory(dirPath, recordHistory) {
        if (!dirPath || dirPath.length === 0) {
            return;
        }
        var prevDir = currentDirectory;
        var res = BrowserUtils.listDirectoryEntries(
            dirPath,
            activeGlobs(),
            directoriesOnly,
            showHidden,
            sortBy,
            sortDescending
        );
        if (!res || !res.path) {
            return;
        }
        if (recordHistory !== false && prevDir && prevDir.length > 0 && prevDir !== res.path) {
            var nextBack = backHistory.slice(0);
            nextBack.push(prevDir);
            if (nextBack.length > 40) {
                nextBack.shift();
            }
            backHistory = nextBack;
            forwardHistory = [];
        }
        currentDirectory = res.path;
        parentDirectory = res.parentPath || "";
        breadcrumbs = res.breadcrumbs || [];
        directoryEntries = res.entries || [];
        statusError = "";
        filterMenuOpen = false;
        pathEditMode = false;
        hoveredRow = -1;
        anchorRow = -1;
        currentRow = -1;
        androidSelectMode = false;
        viewportMouse.cancelMarquee(false);
        applySelectionMap({}, !isSave);
        fileList.contentY = 0;
    }

    function refreshDirectory() {
        if (currentDirectory.length > 0) {
            setDirectory(currentDirectory, false);
        }
    }

    function goBack() {
        if (backHistory.length === 0) return;
        var nextBack = backHistory.slice(0);
        var target = nextBack.pop();
        var nextFwd = forwardHistory.slice(0);
        if (currentDirectory.length > 0) {
            nextFwd.push(currentDirectory);
        }
        backHistory = nextBack;
        forwardHistory = nextFwd;
        setDirectory(target, false);
    }

    function goForward() {
        if (forwardHistory.length === 0) return;
        var nextFwd = forwardHistory.slice(0);
        var target = nextFwd.pop();
        var nextBack = backHistory.slice(0);
        if (currentDirectory.length > 0) {
            nextBack.push(currentDirectory);
        }
        forwardHistory = nextFwd;
        backHistory = nextBack;
        setDirectory(target, false);
    }

    function goUp() {
        if (parentDirectory && parentDirectory.length > 0 && parentDirectory !== currentDirectory) {
            setDirectory(parentDirectory, true);
        }
    }

    function selectRow(rowIndex) {
        if (rowIndex < 0 || rowIndex >= directoryEntries.length) {
            return;
        }
        var e = directoryEntries[rowIndex];
        var next = {};
        next[e.path] = true;
        currentRow = rowIndex;
        anchorRow = rowIndex;
        applySelectionMap(next, true);
    }

    function selectRowRange(r1, r2, keepExisting) {
        if (directoryEntries.length === 0) return;
        var lo = Math.max(0, Math.min(r1, r2));
        var hi = Math.min(directoryEntries.length - 1, Math.max(r1, r2));
        var next = keepExisting ? Object.assign({}, selectedMap) : {};
        for (var r = lo; r <= hi; ++r) {
            var e = directoryEntries[r];
            if (!e) continue;
            if (multiSelect && !isSelectableEntry(e)) continue;
            next[e.path] = true;
        }
        applySelectionMap(next, true);
    }

    function selectAllSelectable() {
        if (!multiSelect) return;
        var next = {};
        for (var i = 0; i < directoryEntries.length; ++i) {
            var e = directoryEntries[i];
            if (e && isSelectableEntry(e)) {
                next[e.path] = true;
            }
        }
        applySelectionMap(next, true);
    }

    function toggleSort(columnKey) {
        if (sortBy === columnKey) {
            sortDescending = !sortDescending;
        } else {
            sortBy = columnKey;
            sortDescending = false;
        }
        refreshDirectory();
    }

    function finishAccepted(files) {
        if (__decisionMade) return;
        __decisionMade = true;
        root.accepted(files);
        PopupUtils.close(root);
    }

    function rejectDialog() {
        if (__decisionMade) return;
        __decisionMade = true;
        root.rejected();
        PopupUtils.close(root);
    }

    function acceptSelection() {
        if (__decisionMade) return;
        statusError = "";

        var typed = fileNameField.text ? fileNameField.text.trim() : "";

        // If user selected a single folder in Open / OpenMultiple / Save mode
        // and did not type a different filename, enter that folder.
        if (!directoriesOnly) {
            var allSel = getSelectedPaths();
            if (allSel.length === 1) {
                var selRow = -1;
                for (var i = 0; i < directoryEntries.length; ++i) {
                    if (directoryEntries[i].path === allSel[0]) {
                        selRow = i;
                        break;
                    }
                }
                if (selRow >= 0 && directoryEntries[selRow].isDir &&
                    (typed.length === 0 || typed === directoryEntries[selRow].name)) {
                    setDirectory(directoryEntries[selRow].path, true);
                    return;
                }
            }
            // If user typed a subdirectory name or absolute existing directory path
            if (typed.length > 0 && typed.indexOf("\"") === -1) {
                var matchDirRow = findRowByName(typed);
                if (matchDirRow >= 0 && directoryEntries[matchDirRow].isDir) {
                    setDirectory(directoryEntries[matchDirRow].path, true);
                    return;
                }
            }
        }

        var chosenPaths = getSelectedSelectablePaths();
        var resolved = BrowserUtils.resolveWebFileDialogSelection(
            mode,
            currentDirectory,
            chosenPaths,
            typed
        );
        if (resolved && resolved.length > 0) {
            finishAccepted(resolved);
        } else {
            statusError = isSave
                ? i18n.tr("Enter a valid file name.")
                : (directoriesOnly
                    ? i18n.tr("Select a folder to upload.")
                    : i18n.tr("Select a file to open."));
        }
    }

    function confirmCreateNewFolder() {
        var nm = newFolderField.text ? newFolderField.text.trim() : "";
        if (nm.length === 0) {
            statusError = i18n.tr("Enter a folder name.");
            return;
        }
        var created = BrowserUtils.createSubdirectory(currentDirectory, nm);
        if (!created || created.length === 0) {
            statusError = i18n.tr("Could not create folder \"%1\".").arg(nm);
            return;
        }
        newFolderField.text = "";
        newFolderBarOpen = false;
        setDirectory(created, true);
    }

    function initializeDialog() {
        if (__initialized) return;
        __initialized = true;
        var cfg = BrowserUtils.prepareWebFileDialog(mode, defaultFileName || "", acceptedMimeTypes || []);
        dialogTitle = cfg.title || i18n.tr("Open File");
        acceptButtonLabel = cfg.acceptLabel || i18n.tr("Open");
        multiSelect = !!cfg.multiSelect;
        directoriesOnly = !!cfg.directoriesOnly;
        isSave = !!cfg.isSave;
        sidebarEntries = cfg.sidebar || [];
        filterEntries = cfg.filters || [];
        activeFilterIndex = 0;
        backHistory = [];
        forwardHistory = [];
        setDirectory(cfg.startDir || "", false);
        if (cfg.preselectedName && cfg.preselectedName.length > 0) {
            fileNameField.text = cfg.preselectedName;
            var r = findRowByName(cfg.preselectedName);
            if (r >= 0) {
                selectRow(r);
            }
        }
    }

    Component.onCompleted: initializeDialog()

    Component.onDestruction: {
        if (!__decisionMade) {
            __decisionMade = true;
            root.rejected();
        }
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape) {
            event.accepted = true;
            if (filterMenuOpen) {
                filterMenuOpen = false;
            } else if (newFolderBarOpen) {
                newFolderBarOpen = false;
            } else if (pathEditMode) {
                pathEditMode = false;
            } else if (viewportMouse.marqueeActive) {
                viewportMouse.cancelMarquee(true);
            } else if (androidSelectMode) {
                clearSelection();
            } else {
                rejectDialog();
            }
            return;
        }
        if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_A) {
            if (!fileNameField.activeFocus && !pathEditField.activeFocus && !newFolderField.activeFocus && multiSelect) {
                event.accepted = true;
                selectAllSelectable();
                return;
            }
        }
        if (event.modifiers & Qt.AltModifier) {
            if (event.key === Qt.Key_Left) {
                event.accepted = true;
                goBack();
                return;
            }
            if (event.key === Qt.Key_Right) {
                event.accepted = true;
                goForward();
                return;
            }
            if (event.key === Qt.Key_Up) {
                event.accepted = true;
                goUp();
                return;
            }
        }
        if (event.key === Qt.Key_Backspace && !fileNameField.activeFocus && !pathEditField.activeFocus && !newFolderField.activeFocus) {
            event.accepted = true;
            goUp();
            return;
        }
        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) &&
            !pathEditField.activeFocus && !newFolderField.activeFocus) {
            event.accepted = true;
            acceptSelection();
            return;
        }
    }

    // Centered modal card inside the browser window
    Rectangle {
        id: dialogCard
        objectName: "webFileDialog.card"
        width: Math.min(820, Math.max(300, (root.parent ? root.parent.width : 820) - 24))
        height: Math.min(560, Math.max(320, (root.parent ? root.parent.height : 560) - 24))
        anchors.centerIn: parent
        radius: 8
        color: root.bgCard
        border.width: 1
        border.color: root.borderColor
        clip: true

        // Absorb clicks on card background so they never dismiss or leak to page
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: function(mouse) {
                if (root.filterMenuOpen) {
                    root.filterMenuOpen = false;
                }
                mouse.accepted = true;
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // 1. Title header
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: root.bgHeader

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 8
                    spacing: 8

                    Icon {
                        name: root.directoriesOnly ? "folder" : (root.isSave ? "save-as" : "document-open")
                        width: 18
                        height: 18
                        color: root.accentBlue
                    }

                    Label {
                        objectName: "webFileDialog.titleLabel"
                        Layout.fillWidth: true
                        text: root.dialogTitle
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        color: root.textPrimary
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        objectName: "webFileDialog.closeButton"
                        width: 28
                        height: 28
                        radius: 4
                        color: closeBtnArea.containsMouse ? (root.darkTheme ? "#3A3F45" : "#E1E5EA") : "transparent"

                        Icon {
                            anchors.centerIn: parent
                            name: "close"
                            width: 14
                            height: 14
                            color: root.textSecondary
                        }

                        MouseArea {
                            id: closeBtnArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.rejectDialog()
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: root.subtleBorder
                }
            }

            // 2. Navigation & breadcrumb toolbar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: root.bgCard

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 6

                    // Back / Forward / Up
                    Repeater {
                        model: [
                            { objName: "webFileDialog.backButton", icon: "back", enabled: root.backHistory.length > 0, act: "back" },
                            { objName: "webFileDialog.forwardButton", icon: "next", enabled: root.forwardHistory.length > 0, act: "forward" },
                            { objName: "webFileDialog.upButton", icon: "up", enabled: root.parentDirectory.length > 0, act: "up" }
                        ]
                        delegate: Rectangle {
                            objectName: modelData.objName
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            radius: 4
                            color: navArea.containsMouse && modelData.enabled
                                   ? (root.darkTheme ? "#363B40" : "#E1E6EC")
                                   : "transparent"
                            opacity: modelData.enabled ? 1.0 : 0.35

                            Icon {
                                anchors.centerIn: parent
                                name: modelData.icon
                                width: 15
                                height: 15
                                color: root.textPrimary
                            }

                            MouseArea {
                                id: navArea
                                anchors.fill: parent
                                enabled: modelData.enabled
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (modelData.act === "back") root.goBack();
                                    else if (modelData.act === "forward") root.goForward();
                                    else root.goUp();
                                }
                            }
                        }
                    }

                    // Path breadcrumb bar / editable path input
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30
                        radius: 4
                        color: root.bgSurface
                        border.width: 1
                        border.color: root.pathEditMode ? root.accentBlue : root.borderColor
                        clip: true

                        Flickable {
                            id: breadcrumbFlick
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 28
                            visible: !root.pathEditMode
                            contentWidth: breadcrumbRow.implicitWidth
                            contentHeight: height
                            flickableDirection: Flickable.HorizontalFlick
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true

                            onContentWidthChanged: {
                                if (contentWidth > width) {
                                    contentX = contentWidth - width;
                                } else {
                                    contentX = 0;
                                }
                            }

                            Row {
                                id: breadcrumbRow
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2

                                Repeater {
                                    model: root.breadcrumbs
                                    delegate: Row {
                                        spacing: 2
                                        anchors.verticalCenter: parent.verticalCenter

                                        Label {
                                            visible: index > 1
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: "/"
                                            font.pixelSize: 12
                                            color: root.textSecondary
                                        }

                                        Rectangle {
                                            height: 22
                                            width: crumbLabel.implicitWidth + 10
                                            radius: 3
                                            color: crumbArea.containsMouse ? root.hoverFill : "transparent"

                                            Label {
                                                id: crumbLabel
                                                anchors.centerIn: parent
                                                text: modelData.label
                                                font.pixelSize: 12
                                                font.weight: index === root.breadcrumbs.length - 1 ? Font.DemiBold : Font.Normal
                                                color: root.textPrimary
                                            }

                                            MouseArea {
                                                id: crumbArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.setDirectory(modelData.path, true)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Click empty right area or edit icon to edit path directly
                        Rectangle {
                            visible: !root.pathEditMode
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.rightMargin: 2
                            width: 24
                            height: 24
                            radius: 3
                            color: editPathArea.containsMouse ? (root.darkTheme ? "#363B40" : "#E1E6EC") : "transparent"

                            Icon {
                                anchors.centerIn: parent
                                name: "edit"
                                width: 13
                                height: 13
                                color: root.textSecondary
                            }

                            MouseArea {
                                id: editPathArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    pathEditField.text = root.currentDirectory;
                                    root.pathEditMode = true;
                                    pathEditField.forceActiveFocus();
                                    pathEditField.selectAll();
                                }
                            }
                        }

                        TextField {
                            id: pathEditField
                            objectName: "webFileDialog.pathField"
                            anchors.fill: parent
                            visible: root.pathEditMode
                            font.pixelSize: 12
                            onAccepted: {
                                var target = text ? text.trim() : "";
                                root.pathEditMode = false;
                                if (target.length > 0) {
                                    root.setDirectory(target, true);
                                }
                            }
                        }
                    }

                    // New Folder button
                    Rectangle {
                        objectName: "webFileDialog.newFolderButton"
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        radius: 4
                        color: root.newFolderBarOpen
                               ? root.selectedFill
                               : (newFolderBtnArea.containsMouse ? (root.darkTheme ? "#363B40" : "#E1E6EC") : "transparent")

                        Icon {
                            anchors.centerIn: parent
                            name: "add"
                            width: 15
                            height: 15
                            color: root.textPrimary
                        }

                        MouseArea {
                            id: newFolderBtnArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.newFolderBarOpen = !root.newFolderBarOpen;
                                if (root.newFolderBarOpen) {
                                    newFolderField.text = "";
                                    newFolderField.forceActiveFocus();
                                }
                            }
                        }
                    }

                    // Show Hidden toggle
                    Rectangle {
                        objectName: "webFileDialog.hiddenButton"
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        radius: 4
                        color: root.showHidden
                               ? root.selectedFill
                               : (hiddenBtnArea.containsMouse ? (root.darkTheme ? "#363B40" : "#E1E6EC") : "transparent")

                        Icon {
                            anchors.centerIn: parent
                            name: root.showHidden ? "shown" : "hidden"
                            width: 15
                            height: 15
                            color: root.showHidden ? root.accentBlue : root.textSecondary
                        }

                        MouseArea {
                            id: hiddenBtnArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.showHidden = !root.showHidden;
                                root.refreshDirectory();
                            }
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: root.subtleBorder
                }
            }

            // Optional inline New Folder bar (no popup window!)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: root.newFolderBarOpen ? 40 : 0
                visible: root.newFolderBarOpen
                color: root.bgHeader
                clip: true

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Label {
                        text: i18n.tr("New folder:")
                        font.pixelSize: 12
                        color: root.textPrimary
                    }

                    TextField {
                        id: newFolderField
                        objectName: "webFileDialog.newFolderField"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        placeholderText: i18n.tr("Folder name")
                        font.pixelSize: 12
                        onAccepted: root.confirmCreateNewFolder()
                    }

                    Button {
                        text: i18n.tr("Create")
                        Layout.preferredHeight: 28
                        onClicked: root.confirmCreateNewFolder()
                    }

                    Button {
                        text: i18n.tr("Cancel")
                        Layout.preferredHeight: 28
                        onClicked: root.newFolderBarOpen = false
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: root.subtleBorder
                }
            }

            // Compact mobile horizontal sidebar chips (when narrow)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: root.compactLayout && root.sidebarEntries.length > 0 ? 38 : 0
                visible: root.compactLayout && root.sidebarEntries.length > 0
                color: root.bgSidebar

                Flickable {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    contentWidth: chipRow.implicitWidth
                    contentHeight: height
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    Row {
                        id: chipRow
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Repeater {
                            model: root.sidebarEntries
                            delegate: Rectangle {
                                height: 26
                                width: chipContent.implicitWidth + 16
                                radius: 13
                                color: root.currentDirectory === modelData.path
                                       ? root.selectedFill
                                       : (chipArea.containsMouse ? root.hoverFill : root.bgSurface)
                                border.width: 1
                                border.color: root.currentDirectory === modelData.path ? root.selectedBorder : root.subtleBorder

                                Row {
                                    id: chipContent
                                    anchors.centerIn: parent
                                    spacing: 5

                                    Icon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        name: modelData.icon || "folder"
                                        width: 13
                                        height: 13
                                        color: root.currentDirectory === modelData.path ? root.accentBlue : root.textSecondary
                                    }

                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.label
                                        font.pixelSize: 12
                                        color: root.textPrimary
                                    }
                                }

                                MouseArea {
                                    id: chipArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.setDirectory(modelData.path, true)
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: root.subtleBorder
                }
            }

            // 3. Main split area (Sidebar + File List)
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Desktop sidebar
                Rectangle {
                    objectName: "webFileDialog.sidebar"
                    visible: !root.compactLayout
                    Layout.preferredWidth: 162
                    Layout.fillHeight: true
                    color: root.bgSidebar

                    ListView {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 2
                        clip: true
                        model: root.sidebarEntries

                        delegate: Rectangle {
                            width: ListView.view ? ListView.view.width : 150
                            height: 30
                            radius: 5
                            color: root.currentDirectory === modelData.path
                                   ? root.selectedFill
                                   : (sideArea.containsMouse ? root.hoverFill : "transparent")
                            border.width: root.currentDirectory === modelData.path ? 1 : 0
                            border.color: root.selectedBorder

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                Icon {
                                    name: modelData.icon || "folder"
                                    width: 15
                                    height: 15
                                    color: root.currentDirectory === modelData.path ? root.accentBlue : root.textSecondary
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    font.pixelSize: 12
                                    font.weight: root.currentDirectory === modelData.path ? Font.DemiBold : Font.Normal
                                    color: root.textPrimary
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: sideArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.setDirectory(modelData.path, true)
                            }
                        }
                    }

                    Rectangle {
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        width: 1
                        color: root.subtleBorder
                    }
                }

                // Right file view pane (header + list + overlays)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: root.bgSurface

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        // Column headers
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 28
                            color: root.bgHeader

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 12
                                spacing: 6

                                // Name column header
                                Item {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: i18n.tr("Name") + (root.sortBy === "name" ? (root.sortDescending ? " ▼" : " ▲") : "")
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: root.textSecondary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.toggleSort("name")
                                    }
                                }

                                // Size column header
                                Item {
                                    visible: !root.compactLayout
                                    Layout.preferredWidth: 78
                                    Layout.fillHeight: true
                                    Label {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: i18n.tr("Size") + (root.sortBy === "size" ? (root.sortDescending ? " ▼" : " ▲") : "")
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: root.textSecondary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.toggleSort("size")
                                    }
                                }

                                // Type column header
                                Item {
                                    visible: !root.compactLayout && dialogCard.width >= 680
                                    Layout.preferredWidth: 112
                                    Layout.fillHeight: true
                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: i18n.tr("Type") + (root.sortBy === "type" ? (root.sortDescending ? " ▼" : " ▲") : "")
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: root.textSecondary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.toggleSort("type")
                                    }
                                }

                                // Modified column header
                                Item {
                                    visible: !root.compactLayout
                                    Layout.preferredWidth: 122
                                    Layout.fillHeight: true
                                    Label {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: i18n.tr("Date Modified") + (root.sortBy === "modified" ? (root.sortDescending ? " ▼" : " ▲") : "")
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: root.textSecondary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.toggleSort("modified")
                                    }
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.subtleBorder
                            }
                        }

                        // File ListView + Selection Viewport Overlay
                        Item {
                            id: listViewport
                            objectName: "webFileDialog.listViewport"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            ListView {
                                id: fileList
                                objectName: "webFileDialog.fileList"
                                anchors.fill: parent
                                clip: true
                                interactive: false
                                boundsBehavior: Flickable.StopAtBounds
                                model: root.directoryEntries

                                delegate: Rectangle {
                                    id: rowItem
                                    width: fileList.width
                                    height: root.rowHeight
                                    readonly property bool isRowSelected: !!root.selectedMap[modelData.path]
                                    readonly property bool isRowHovered: root.hoveredRow === index
                                    readonly property bool isRowSelectable: root.isSelectableEntry(modelData)

                                    color: isRowSelected
                                           ? (isRowHovered ? root.selectedHoverFill : root.selectedFill)
                                           : (isRowHovered ? root.hoverFill : "transparent")

                                    Rectangle {
                                        visible: rowItem.isRowSelected || rowItem.isRowHovered
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        height: 1
                                        color: rowItem.isRowSelected ? root.selectedBorder : root.selectedFill
                                    }
                                    Rectangle {
                                        visible: rowItem.isRowSelected || rowItem.isRowHovered
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: 1
                                        color: rowItem.isRowSelected ? root.selectedBorder : root.selectedFill
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 14
                                        spacing: 6

                                        // Android circular checkbox in long-press multi-select mode
                                        Item {
                                            visible: root.androidSelectMode
                                            Layout.preferredWidth: 20
                                            Layout.preferredHeight: 20

                                            Rectangle {
                                                visible: rowItem.isRowSelectable
                                                anchors.centerIn: parent
                                                width: 16
                                                height: 16
                                                radius: 8
                                                color: rowItem.isRowSelected ? root.accentBlue : Qt.rgba(1, 1, 1, root.darkTheme ? 0.12 : 0.88)
                                                border.width: rowItem.isRowSelected ? 0 : 1.4
                                                border.color: root.darkTheme ? "#9AA4AE" : "#7A7A7A"

                                                Label {
                                                    visible: rowItem.isRowSelected
                                                    anchors.centerIn: parent
                                                    text: "✓"
                                                    font.pixelSize: 10
                                                    font.bold: true
                                                    color: "#FFFFFF"
                                                }
                                            }
                                        }

                                        Icon {
                                            name: modelData.iconName || (modelData.isDir ? "folder" : "file")
                                            width: 16
                                            height: 16
                                            color: modelData.isDir ? "#D99626" : root.textSecondary
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            font.pixelSize: 12
                                            color: root.textPrimary
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            visible: !root.compactLayout
                                            Layout.preferredWidth: 78
                                            horizontalAlignment: Text.AlignRight
                                            text: modelData.sizeText || ""
                                            font.pixelSize: 11
                                            color: root.textSecondary
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            visible: !root.compactLayout && dialogCard.width >= 680
                                            Layout.preferredWidth: 112
                                            text: modelData.typeText || ""
                                            font.pixelSize: 11
                                            color: root.textSecondary
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            visible: !root.compactLayout
                                            Layout.preferredWidth: 122
                                            horizontalAlignment: Text.AlignRight
                                            text: modelData.modifiedText || ""
                                            font.pixelSize: 11
                                            color: root.textSecondary
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                            }

                            // Empty directory indicator
                            Label {
                                visible: root.directoryEntries.length === 0
                                anchors.centerIn: parent
                                text: root.directoriesOnly
                                      ? i18n.tr("No subfolders here — click \"%1\" to choose this folder").arg(root.acceptButtonLabel)
                                      : i18n.tr("No matching files in this folder")
                                font.pixelSize: 13
                                color: root.textSecondary
                            }

                            // Unified Windows Marquee + Android Long-Press + Double-Click MouseArea
                            MouseArea {
                                id: viewportMouse
                                objectName: "webFileDialog.viewportMouse"
                                anchors.fill: parent
                                anchors.rightMargin: listScrollbar.visible ? 12 : 0
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton

                                property bool pressActive: false
                                property bool marqueeActive: false
                                property bool longPressTriggered: false
                                property bool longPressDragActive: false
                                property bool eatNextRelease: false
                                property int pressRow: -1
                                property real pressX: 0
                                property real pressY: 0
                                property real originContentX: 0
                                property real originContentY: 0
                                property real lastX: 0
                                property real lastY: 0
                                property int pressModifiers: 0
                                property var preDragSelection: ({})
                                property double lastClickTime: 0
                                property int lastClickRow: -1
                                property real lastClickX: -1000
                                property real lastClickY: -1000

                                function rowAtViewportY(vpY) {
                                    var contentYPos = vpY + fileList.contentY;
                                    if (contentYPos < 0) return -1;
                                    var r = Math.floor(contentYPos / root.rowHeight);
                                    if (r < 0 || r >= root.directoryEntries.length) return -1;
                                    return r;
                                }

                                function maxContentY() {
                                    return Math.max(0, fileList.contentHeight - fileList.height);
                                }

                                function updateMarquee(vpX, vpY) {
                                    var originVpY = originContentY - fileList.contentY;
                                    var x1 = Math.min(originContentX, vpX);
                                    var x2 = Math.max(originContentX, vpX);
                                    var y1 = Math.min(originVpY, vpY);
                                    var y2 = Math.max(originVpY, vpY);

                                    var clampedX1 = Math.max(0, Math.min(listViewport.width, x1));
                                    var clampedX2 = Math.max(0, Math.min(listViewport.width, x2));
                                    var clampedY1 = Math.max(0, Math.min(listViewport.height, y1));
                                    var clampedY2 = Math.max(0, Math.min(listViewport.height, y2));

                                    marqueeRect.x = clampedX1;
                                    marqueeRect.y = clampedY1;
                                    marqueeRect.width = Math.max(0, clampedX2 - clampedX1);
                                    marqueeRect.height = Math.max(0, clampedY2 - clampedY1);
                                    marqueeRect.visible = (marqueeRect.width > 0 && marqueeRect.height > 0);

                                    var contentTop = Math.min(originContentY, vpY + fileList.contentY);
                                    var contentBottom = Math.max(originContentY, vpY + fileList.contentY);
                                    var hit = {};
                                    for (var r = 0; r < root.directoryEntries.length; ++r) {
                                        var e = root.directoryEntries[r];
                                        if (!e || !root.isSelectableEntry(e)) continue;
                                        var rTop = r * root.rowHeight;
                                        var rBot = rTop + root.rowHeight;
                                        if (rBot > contentTop && rTop < contentBottom) {
                                            hit[e.path] = true;
                                        }
                                    }

                                    var finalMap = {};
                                    if (pressModifiers & Qt.ControlModifier) {
                                        finalMap = Object.assign({}, preDragSelection);
                                        for (var k in hit) {
                                            if (Object.prototype.hasOwnProperty.call(hit, k)) {
                                                if (finalMap[k]) delete finalMap[k];
                                                else finalMap[k] = true;
                                            }
                                        }
                                    } else if ((pressModifiers & Qt.ShiftModifier) || root.androidSelectMode) {
                                        finalMap = Object.assign({}, preDragSelection);
                                        for (var k2 in hit) {
                                            if (Object.prototype.hasOwnProperty.call(hit, k2)) {
                                                finalMap[k2] = true;
                                            }
                                        }
                                    } else {
                                        finalMap = hit;
                                    }
                                    root.applySelectionMap(finalMap, true);
                                }

                                function updateLongPressSwipe(vpY) {
                                    if (pressRow < 0 || root.directoryEntries.length === 0) return;
                                    var clampedY = Math.max(2, Math.min(listViewport.height - 2, vpY));
                                    var curR = rowAtViewportY(clampedY);
                                    if (curR < 0) {
                                        curR = (vpY < 0) ? 0 : (root.directoryEntries.length - 1);
                                    }
                                    var lo = Math.min(pressRow, curR);
                                    var hi = Math.max(pressRow, curR);
                                    var swipeMap = Object.assign({}, preDragSelection);
                                    for (var r = lo; r <= hi; ++r) {
                                        var e = root.directoryEntries[r];
                                        if (e && root.isSelectableEntry(e)) {
                                            swipeMap[e.path] = true;
                                        }
                                    }
                                    root.applySelectionMap(swipeMap, true);
                                }

                                function cancelMarquee(restorePrevious) {
                                    autoScrollTimer.stop();
                                    longPressTimer.stop();
                                    if (restorePrevious && marqueeActive) {
                                        root.applySelectionMap(Object.assign({}, preDragSelection), true);
                                    }
                                    pressActive = false;
                                    marqueeActive = false;
                                    longPressTriggered = false;
                                    longPressDragActive = false;
                                    marqueeRect.visible = false;
                                    if (root.androidSelectMode && root.selectedCount === 0) {
                                        root.androidSelectMode = false;
                                    }
                                }

                                function activateRow(rowIndex) {
                                    if (rowIndex < 0 || rowIndex >= root.directoryEntries.length) return;
                                    var e = root.directoryEntries[rowIndex];
                                    if (!e) return;
                                    if (e.isDir) {
                                        root.setDirectory(e.path, true);
                                    } else {
                                        root.selectRow(rowIndex);
                                        root.acceptSelection();
                                    }
                                }

                                onExited: root.hoveredRow = -1

                                onWheel: function(wheel) {
                                    var delta = wheel.pixelDelta.y !== 0
                                                ? wheel.pixelDelta.y
                                                : (wheel.angleDelta.y / 120.0) * (root.rowHeight * 3);
                                    var nextY = fileList.contentY - delta;
                                    fileList.contentY = Math.max(0, Math.min(maxContentY(), nextY));
                                    wheel.accepted = true;
                                }

                                onPressed: function(mouse) {
                                    root.filterMenuOpen = false;
                                    root.pathEditMode = false;
                                    root.forceActiveFocus();
                                    eatNextRelease = false;

                                    var r = rowAtViewportY(mouse.y);
                                    var nowMs = Date.now();
                                    var isDouble = (r >= 0 && r === lastClickRow &&
                                                    (nowMs - lastClickTime) <= 450 &&
                                                    Math.abs(mouse.x - lastClickX) <= 16 &&
                                                    Math.abs(mouse.y - lastClickY) <= 16);

                                    if (isDouble && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                                        longPressTimer.stop();
                                        cancelMarquee(false);
                                        lastClickTime = 0;
                                        lastClickRow = -1;
                                        var dblEntry = root.directoryEntries[r];
                                        if (root.multiSelect && root.androidSelectMode) {
                                            if (!root.isSelectableEntry(dblEntry) && dblEntry.isDir) {
                                                root.androidSelectMode = false;
                                                activateRow(r);
                                                eatNextRelease = true;
                                                return;
                                            } else if (root.isSelectableEntry(dblEntry)) {
                                                var tMap = Object.assign({}, root.selectedMap);
                                                if (tMap[dblEntry.path]) delete tMap[dblEntry.path];
                                                else tMap[dblEntry.path] = true;
                                                root.anchorRow = r;
                                                root.currentRow = r;
                                                root.applySelectionMap(tMap, true);
                                                eatNextRelease = true;
                                                return;
                                            }
                                        }
                                        activateRow(r);
                                        eatNextRelease = true;
                                        return;
                                    }

                                    lastClickTime = nowMs;
                                    lastClickRow = r;
                                    lastClickX = mouse.x;
                                    lastClickY = mouse.y;

                                    pressActive = true;
                                    marqueeActive = false;
                                    longPressTriggered = false;
                                    longPressDragActive = false;
                                    pressRow = r;
                                    pressX = mouse.x;
                                    pressY = mouse.y;
                                    lastX = mouse.x;
                                    lastY = mouse.y;
                                    originContentX = mouse.x;
                                    originContentY = mouse.y + fileList.contentY;
                                    pressModifiers = mouse.modifiers;
                                    preDragSelection = Object.assign({}, root.selectedMap);
                                    longPressTimer.stop();

                                    if (r < 0) {
                                        if (!(pressModifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                                            root.clearSelection();
                                            preDragSelection = {};
                                        }
                                        return;
                                    }

                                    var entry = root.directoryEntries[r];
                                    root.currentRow = r;

                                    if (!root.multiSelect) {
                                        root.selectRow(r);
                                        return;
                                    }

                                    if (pressModifiers & Qt.ShiftModifier) {
                                        var aRow = (root.anchorRow >= 0 && root.anchorRow < root.directoryEntries.length)
                                                   ? root.anchorRow
                                                   : r;
                                        root.selectRowRange(aRow, r, !!(pressModifiers & Qt.ControlModifier));
                                    } else if (pressModifiers & Qt.ControlModifier) {
                                        var cMap = Object.assign({}, root.selectedMap);
                                        if (cMap[entry.path]) delete cMap[entry.path];
                                        else cMap[entry.path] = true;
                                        root.anchorRow = r;
                                        root.applySelectionMap(cMap, true);
                                    } else if (root.androidSelectMode) {
                                        if (root.isSelectableEntry(entry)) {
                                            var aMap = Object.assign({}, root.selectedMap);
                                            if (aMap[entry.path]) delete aMap[entry.path];
                                            else aMap[entry.path] = true;
                                            root.anchorRow = r;
                                            root.applySelectionMap(aMap, true);
                                        }
                                    } else {
                                        var sMap = {};
                                        sMap[entry.path] = true;
                                        root.anchorRow = r;
                                        root.applySelectionMap(sMap, true);
                                        if (root.isSelectableEntry(entry)) {
                                            longPressTimer.start();
                                        }
                                    }
                                }

                                onPositionChanged: function(mouse) {
                                    root.hoveredRow = rowAtViewportY(mouse.y);
                                    if (!pressActive) return;
                                    lastX = mouse.x;
                                    lastY = mouse.y;
                                    var dist = Math.abs(mouse.x - pressX) + Math.abs(mouse.y - pressY);

                                    if (!root.multiSelect) {
                                        // Smooth vertical drag-scroll in single-select mode
                                        if (dist >= 10) {
                                            var dy = mouse.y - pressY;
                                            fileList.contentY = Math.max(0, Math.min(maxContentY(), originContentY - pressY - dy));
                                        }
                                        return;
                                    }

                                    if (longPressTriggered) {
                                        if (!longPressDragActive && dist >= 6) {
                                            longPressDragActive = true;
                                            autoScrollTimer.start();
                                        }
                                        if (longPressDragActive) {
                                            updateLongPressSwipe(mouse.y);
                                        }
                                        return;
                                    }

                                    if (!marqueeActive && dist >= 5) {
                                        longPressTimer.stop();
                                        marqueeActive = true;
                                        autoScrollTimer.start();
                                    }
                                    if (marqueeActive) {
                                        updateMarquee(mouse.x, mouse.y);
                                    }
                                }

                                onReleased: function(mouse) {
                                    if (eatNextRelease) {
                                        eatNextRelease = false;
                                        return;
                                    }
                                    if (!pressActive) return;
                                    longPressTimer.stop();
                                    cancelMarquee(false);
                                }

                                onDoubleClicked: function(mouse) {
                                    if (eatNextRelease) {
                                        return;
                                    }
                                    if (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) {
                                        return;
                                    }
                                    var r = rowAtViewportY(mouse.y);
                                    if (r < 0 || r >= root.directoryEntries.length) {
                                        return;
                                    }
                                    var dblEntry = root.directoryEntries[r];
                                    if (root.multiSelect && root.androidSelectMode) {
                                        if (!root.isSelectableEntry(dblEntry) && dblEntry.isDir) {
                                            root.androidSelectMode = false;
                                            activateRow(r);
                                        } else if (root.isSelectableEntry(dblEntry)) {
                                            var tMap = Object.assign({}, root.selectedMap);
                                            if (tMap[dblEntry.path]) delete tMap[dblEntry.path];
                                            else tMap[dblEntry.path] = true;
                                            root.anchorRow = r;
                                            root.currentRow = r;
                                            root.applySelectionMap(tMap, true);
                                        }
                                        return;
                                    }
                                    activateRow(r);
                                }

                                onCanceled: cancelMarquee(false)
                            }

                            Timer {
                                id: longPressTimer
                                interval: 450
                                repeat: false
                                onTriggered: {
                                    if (!viewportMouse.pressActive || viewportMouse.marqueeActive || !root.multiSelect) {
                                        return;
                                    }
                                    var r = viewportMouse.pressRow;
                                    if (r < 0 || r >= root.directoryEntries.length) return;
                                    var e = root.directoryEntries[r];
                                    if (!root.isSelectableEntry(e)) return;
                                    viewportMouse.longPressTriggered = true;
                                    var next = Object.assign({}, viewportMouse.preDragSelection);
                                    next[e.path] = true;
                                    viewportMouse.preDragSelection = Object.assign({}, next);
                                    root.anchorRow = r;
                                    root.androidSelectMode = true;
                                    root.applySelectionMap(next, true);
                                }
                            }

                            Timer {
                                id: autoScrollTimer
                                interval: 20
                                repeat: true
                                onTriggered: {
                                    if (!viewportMouse.marqueeActive && !viewportMouse.longPressDragActive) {
                                        stop();
                                        return;
                                    }
                                    var dy = 0;
                                    if (viewportMouse.lastY < 0) {
                                        dy = Math.max(-24, Math.min(-4, viewportMouse.lastY / 2 - 4));
                                    } else if (viewportMouse.lastY > listViewport.height) {
                                        dy = Math.min(24, Math.max(4, (viewportMouse.lastY - listViewport.height) / 2 + 4));
                                    }
                                    if (dy !== 0) {
                                        var before = fileList.contentY;
                                        fileList.contentY = Math.max(0, Math.min(viewportMouse.maxContentY(), before + dy));
                                        if (fileList.contentY !== before) {
                                            if (viewportMouse.longPressDragActive) {
                                                viewportMouse.updateLongPressSwipe(viewportMouse.lastY);
                                            } else {
                                                viewportMouse.updateMarquee(viewportMouse.lastX, viewportMouse.lastY);
                                            }
                                        }
                                    }
                                }
                            }

                            // Windows blue marquee rectangle
                            Rectangle {
                                id: marqueeRect
                                objectName: "webFileDialog.marqueeRect"
                                visible: false
                                z: 20
                                color: Qt.rgba(0 / 255, 120 / 255, 215 / 255, 56 / 255)
                                border.width: 1
                                border.color: Qt.rgba(0 / 255, 120 / 255, 215 / 255, 225 / 255)
                            }

                            // Vertical scrollbar track + thumb
                            Item {
                                id: listScrollbar
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.right: parent.right
                                width: 12
                                z: 25
                                visible: fileList.contentHeight > fileList.height

                                readonly property real maxScroll: Math.max(1, fileList.contentHeight - fileList.height)
                                readonly property real thumbH: Math.max(28, (fileList.height / Math.max(1, fileList.contentHeight)) * height)
                                readonly property real thumbY: (fileList.contentY / maxScroll) * Math.max(0, height - thumbH)

                                Rectangle {
                                    x: 3
                                    y: listScrollbar.thumbY + 2
                                    width: 6
                                    height: Math.max(24, listScrollbar.thumbH - 4)
                                    radius: 3
                                    color: sbDrag.pressed || sbDrag.containsMouse
                                           ? (root.darkTheme ? "#7D8790" : "#8B95A1")
                                           : (root.darkTheme ? "#565E66" : "#BCC4CE")
                                }

                                MouseArea {
                                    id: sbDrag
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    property real dragOffset: 0
                                    onPressed: function(mouse) {
                                        if (mouse.y >= listScrollbar.thumbY && mouse.y <= listScrollbar.thumbY + listScrollbar.thumbH) {
                                            dragOffset = mouse.y - listScrollbar.thumbY;
                                        } else {
                                            dragOffset = listScrollbar.thumbH / 2;
                                            updateFromY(mouse.y);
                                        }
                                    }
                                    onPositionChanged: function(mouse) {
                                        if (pressed) updateFromY(mouse.y);
                                    }
                                    function updateFromY(my) {
                                        var track = Math.max(1, listScrollbar.height - listScrollbar.thumbH);
                                        var ratio = Math.max(0, Math.min(1, (my - dragOffset) / track));
                                        fileList.contentY = ratio * listScrollbar.maxScroll;
                                    }
                                }
                            }

                            // Floating Android multi-select pill bar
                            Rectangle {
                                id: androidSelectBar
                                objectName: "webFileDialog.androidSelectBar"
                                visible: root.androidSelectMode && root.multiSelect
                                z: 30
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 12
                                height: 34
                                width: Math.min(parent.width - 16, androidBarRow.implicitWidth + 18)
                                radius: 17
                                color: Qt.rgba(32 / 255, 33 / 255, 36 / 255, 0.93)
                                border.width: 1
                                border.color: Qt.rgba(1, 1, 1, 0.16)

                                Row {
                                    id: androidBarRow
                                    anchors.centerIn: parent
                                    spacing: 6

                                    Label {
                                        objectName: "webFileDialog.androidSelectCount"
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "✓ " + root.selectedSelectableCount
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        color: "#FFFFFF"
                                        leftPadding: 4
                                        rightPadding: 4
                                    }

                                    Rectangle {
                                        objectName: "webFileDialog.androidSelectAllButton"
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 24
                                        width: selAllTxt.implicitWidth + 18
                                        radius: 11
                                        color: selAllArea.containsMouse ? root.accentBlue : Qt.rgba(1, 1, 1, 0.13)

                                        Label {
                                            id: selAllTxt
                                            anchors.centerIn: parent
                                            text: i18n.tr("Select all")
                                            font.pixelSize: 12
                                            color: "#FFFFFF"
                                        }

                                        MouseArea {
                                            id: selAllArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.selectAllSelectable()
                                        }
                                    }

                                    Rectangle {
                                        objectName: "webFileDialog.androidSelectClearButton"
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 24
                                        width: 26
                                        radius: 11
                                        color: clrArea.containsMouse ? root.accentBlue : Qt.rgba(1, 1, 1, 0.13)

                                        Label {
                                            anchors.centerIn: parent
                                            text: "✕"
                                            font.pixelSize: 12
                                            color: "#FFFFFF"
                                        }

                                        MouseArea {
                                            id: clrArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.clearSelection()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 4. Footer: File name, Filter dropdown, Status error, Cancel/Accept
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: footerCol.implicitHeight + 18
                color: root.bgHeader

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: root.subtleBorder
                }

                ColumnLayout {
                    id: footerCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            text: root.directoriesOnly ? i18n.tr("Folder:") : i18n.tr("File name:")
                            font.pixelSize: 12
                            color: root.textPrimary
                        }

                        TextField {
                            id: fileNameField
                            objectName: "webFileDialog.fileNameField"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 30
                            font.pixelSize: 12
                            placeholderText: root.directoriesOnly
                                             ? i18n.tr("Current folder or selected folders")
                                             : (root.isSave ? i18n.tr("Enter file name") : i18n.tr("Select file(s)"))
                            onAccepted: root.acceptSelection()
                        }

                        // Filter selector button (in-card overlay dropdown, ZERO xdg_popup!)
                        Rectangle {
                            id: filterBtn
                            objectName: "webFileDialog.filterButton"
                            visible: !root.directoriesOnly && root.filterEntries.length > 0
                            Layout.preferredWidth: root.compactLayout ? 120 : 196
                            Layout.preferredHeight: 30
                            radius: 4
                            color: root.bgSurface
                            border.width: 1
                            border.color: root.filterMenuOpen ? root.accentBlue : root.borderColor

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 6
                                spacing: 4

                                Label {
                                    Layout.fillWidth: true
                                    text: (root.activeFilterIndex >= 0 && root.activeFilterIndex < root.filterEntries.length)
                                          ? root.filterEntries[root.activeFilterIndex].label
                                          : i18n.tr("All files (*)")
                                    font.pixelSize: 11
                                    color: root.textPrimary
                                    elide: Text.ElideRight
                                }

                                Icon {
                                    name: "dropdown-menu"
                                    width: 12
                                    height: 12
                                    color: root.textSecondary
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.filterMenuOpen = !root.filterMenuOpen
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            objectName: "webFileDialog.statusLabel"
                            Layout.fillWidth: true
                            text: root.statusError.length > 0
                                  ? root.statusError
                                  : (root.multiSelect
                                     ? (root.selectedSelectableCount > 0
                                        ? i18n.tr("%1 selected").arg(root.selectedSelectableCount)
                                        : (root.directoriesOnly ? root.currentDirectory : ""))
                                     : "")
                            font.pixelSize: 11
                            color: root.statusError.length > 0 ? "#D93025" : root.textSecondary
                            elide: Text.ElideMiddle
                        }

                        Rectangle {
                            id: cancelButton
                            objectName: "webFileDialog.cancelButton"
                            Layout.preferredHeight: 32
                            Layout.preferredWidth: Math.max(88, cancelBtnLabel.implicitWidth + 28)
                            radius: 4
                            color: cancelBtnArea.pressed
                                   ? (root.darkTheme ? "#3A4047" : "#D6DCE3")
                                   : (cancelBtnArea.containsMouse
                                      ? (root.darkTheme ? "#32373D" : "#E3E7EC")
                                      : root.bgSurface)
                            border.width: 1
                            border.color: root.borderColor

                            Label {
                                id: cancelBtnLabel
                                anchors.centerIn: parent
                                text: i18n.tr("Cancel")
                                font.pixelSize: 13
                                color: root.textPrimary
                            }

                            MouseArea {
                                id: cancelBtnArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.rejectDialog()
                            }
                        }

                        Rectangle {
                            id: acceptButton
                            objectName: "webFileDialog.acceptButton"
                            Layout.preferredHeight: 32
                            Layout.preferredWidth: Math.max(92, acceptBtnLabel.implicitWidth + 28)
                            radius: 4
                            readonly property bool canAccept: root.directoriesOnly
                                                              || root.selectedSelectableCount > 0
                                                              || (fileNameField.text && fileNameField.text.trim().length > 0)
                                                              || root.selectedCount === 1
                            color: !canAccept
                                   ? (root.darkTheme ? "#3A3F45" : "#C5CCD6")
                                   : (acceptBtnArea.pressed ? "#005EA8" : (acceptBtnArea.containsMouse ? "#106EBE" : root.accentBlue))

                            Label {
                                id: acceptBtnLabel
                                anchors.centerIn: parent
                                text: root.acceptButtonLabel
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: acceptButton.canAccept ? "#FFFFFF" : root.textSecondary
                            }

                            MouseArea {
                                id: acceptBtnArea
                                anchors.fill: parent
                                enabled: acceptButton.canAccept
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.acceptSelection()
                            }
                        }
                    }
                }
            }
        }

        // In-card Filter dropdown overlay (ZERO Wayland xdg_popup!)
        Rectangle {
            id: filterDropdown
            objectName: "webFileDialog.filterDropdown"
            visible: root.filterMenuOpen && root.filterEntries.length > 0
            z: 100
            width: Math.max(filterBtn.width, 220)
            height: Math.min(180, root.filterEntries.length * 30 + 8)
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 82
            radius: 5
            color: root.bgSurface
            border.width: 1
            border.color: root.borderColor

            ListView {
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                model: root.filterEntries

                delegate: Rectangle {
                    width: ListView.view ? ListView.view.width : 200
                    height: 30
                    radius: 4
                    color: index === root.activeFilterIndex
                           ? root.selectedFill
                           : (fItemArea.containsMouse ? root.hoverFill : "transparent")

                    Label {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        verticalAlignment: Text.AlignVCenter
                        text: modelData.label
                        font.pixelSize: 12
                        color: root.textPrimary
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        id: fItemArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.activeFilterIndex = index;
                            root.filterMenuOpen = false;
                            root.refreshDirectory();
                        }
                    }
                }
            }
        }
    }
}
