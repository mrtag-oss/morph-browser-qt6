import QtQuick
import QtQml.Models
import QtQuick.Window
import Morph.Ui 1.0
import "TabsBar" as LocalTabs

// Pure Qt 6 Fusion TabsBar with full drag-and-drop reorder & cross-window detach support
Item {
    id: tabsBar

    implicitWidth: units.gu(60)
    implicitHeight: 34

    property color color: theme.dark ? "#222222" : "#DCDCDC"
    property color backgroundColor: theme.palette.normal.background
    property color foregroundColor: theme.palette.normal.backgroundText
    property color contourColor: theme.palette.normal.base
    property color actionColor: theme.palette.normal.backgroundText
    property color highlightColor: theme.palette.selected.background
    property var model
    property list<Action> actions
    property bool dimmed: false

    readonly property alias dragAndDrop: dragAndDropImpl

    LocalTabs.DragAndDropSettings {
        id: dragAndDropImpl
    }

    property string fallbackIcon: ""
    property Component windowFactory: null
    property var windowFactoryProperties: ({})
    property bool __execDragActive: false
    property bool overlayDragPreferred: false
    property bool __overlayDragActive: false
    property var __overlayDraggedTabObj: null
    property int __overlayDraggedIndex: -1
    property var overlayDragBeginHandler: null
    property var overlayDragMoveHandler: null
    property var overlayDragEndHandler: null
    property var overlayDragCancelHandler: null

    signal contextMenu(var tabDelegate, int index)

    function iconNameFromModelItem(modelItem, index) { return ""; }
    function iconSourceFromModelItem(modelItem, index) { return ""; }
    function titleFromModelItem(modelItem) { return modelItem ? modelItem.title : ""; }

    Rectangle {
        anchors.fill: parent
        color: tabsBar.color
    }

    LocalTabs.TabStepper {
        id: leftStepper
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        layoutDirection: Qt.LeftToRight
        foregroundColor: tabsBar.foregroundColor
        contourColor: tabsBar.contourColor
        highlightColor: tabsBar.highlightColor
        counter: tabs.indexFirstVisibleItem
        active: tabs.overflow
        onClicked: {
            var nextInvisibleItem = tabs.indexFirstVisibleItem - 1;
            tabs.animatedPositionAtIndex(nextInvisibleItem);
        }
    }

    LocalTabs.TabStepper {
        id: rightStepper
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: actionsRow.left
        layoutDirection: Qt.RightToLeft
        foregroundColor: tabsBar.foregroundColor
        contourColor: tabsBar.contourColor
        highlightColor: tabsBar.highlightColor
        counter: tabs.count - tabs.indexLastVisibleItem - 1
        active: tabs.overflow
        onClicked: {
            var nextInvisibleItem = tabs.indexLastVisibleItem + 1;
            tabs.animatedPositionAtIndex(nextInvisibleItem);
        }
    }

    ListView {
        id: tabs
        anchors {
            top: parent.top
            bottom: parent.bottom
            left: tabs.overflow ? leftStepper.right : parent.left
            leftMargin: tabs.overflow ? 0 : 6
            right: tabs.overflow ? rightStepper.left : actionsRow.left
        }
        interactive: false
        objectName: "tabListView"
        orientation: ListView.Horizontal
        clip: true
        highlightMoveDuration: 120

        NumberAnimation { id: scrollAnimation; target: tabs; property: "contentX" }

        function animatedPositionAtIndex(index) {
            scrollAnimation.running = false;
            var pos = tabs.contentX;
            tabs.positionViewAtIndex(index, ListView.Contain);
            var destPos = tabs.contentX;
            scrollAnimation.from = pos;
            scrollAnimation.to = destPos;
            scrollAnimation.running = true;
        }

        property int indexFirstVisibleItem: indexAt(contentX + 1, height / 2)
        property int indexLastVisibleItem: indexAt(contentX + width - 1, height / 2)
        property real minimumTabWidth: 120
        property int maximumTabsCount: Math.max(1, Math.floor((tabsBar.width - actionsRow.width - 8) / minimumTabWidth))
        property real availableWidth: Math.max(120, tabsBar.width - actionsRow.width - 8)
        property real maximumTabWidth: tabs.count > 0 ? (availableWidth / tabs.count) : availableWidth
        property bool overflow: tabs.count > maximumTabsCount

        displaced: Transition {
            NumberAnimation { property: "x"; duration: 120 }
        }

        currentIndex: tabsBar.model ? tabsBar.model.selectedIndex : -1
        model: tabsBar.model
        delegate: MouseArea {
            id: tabMouseArea
            objectName: "tabDelegate"

            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            width: tab.width
            height: tab.height
            drag {
                target: (tabs.count > 1 || dragAndDrop.enabled) && (tab.isFocused || tabMouseArea.pressed) ? tab : null
                axis: dragAndDrop.enabled ? Drag.XAndYAxis : Drag.XAxis
                minimumX: tab.isDragged ? -tab.width / 2 : -Infinity
                maximumX: tab.isDragged ? tabs.width - tab.width / 2 : Infinity
            }
            z: tab.isFocused ? 1 : 0

            readonly property int tabIndex: index
            readonly property var thisTab: tab.thisTab
            readonly property var thisWindow: dragAndDrop.thisWindow
            property var _pressedTabObj: null
            property bool _suppressReorderAfterOverlay: false

            Binding {
                target: tabsBar
                property: "selectedTabX"
                value: tabs.x + tab.x + (tab.isDragged ? 0 : tabMouseArea.x - tabs.contentX)
                when: tab.isFocused
            }
            Binding {
                target: tabsBar
                property: "selectedTabWidth"
                value: tab.width
                when: tab.isFocused
            }
            NumberAnimation {
                id: resetVerticalAnimation
                target: tab
                duration: 200
                property: "y"
                to: 0
            }

            onPressed: function(mouse) {
                tabMouseArea._pressedTabObj = tabsBar.model ? tabsBar.model.get(index) : tab.thisTab;
                tabMouseArea._suppressReorderAfterOverlay = false;
                if (tabsBar.__overlayDragActive) {
                    tabsBar.__overlayDragActive = false;
                    tabsBar.__overlayDraggedTabObj = null;
                    tabsBar.__overlayDraggedIndex = -1;
                    if (tabsBar.overlayDragCancelHandler) {
                        tabsBar.overlayDragCancelHandler();
                    }
                }
                if (mouse.button === Qt.LeftButton) {
                    if (typeof tabsBar.model.selectTabImmediate === "function") {
                        tabsBar.model.selectTabImmediate(index);
                    } else {
                        tabsBar.model.selectTab(index);
                    }
                } else if (mouse.button === Qt.RightButton) {
                    tabsBar.contextMenu(tabMouseArea, index);
                } else if (mouse.button === Qt.MiddleButton) {
                    tabsBar.model.removeTab(index);
                }
            }
            onReleased: function(mouse) {
                resetVerticalAnimation.start();
                if (tabsBar.__overlayDragActive) {
                    var draggedObj = tabsBar.__overlayDraggedTabObj || tab.thisTab;
                    var releaseIdx = (draggedObj && tabsBar.model && typeof tabsBar.model.indexOf === "function")
                        ? tabsBar.model.indexOf(draggedObj)
                        : tabsBar.__overlayDraggedIndex;
                    if (releaseIdx < 0) releaseIdx = index;
                    var endPos = tabMouseArea.mapToItem(tabsBar, mouse.x, mouse.y);
                    tabsBar.__overlayDragActive = false;
                    tabsBar.__overlayDraggedTabObj = null;
                    tabsBar.__overlayDraggedIndex = -1;
                    if (tabsBar.overlayDragEndHandler) {
                        tabsBar.overlayDragEndHandler(endPos.x, endPos.y, releaseIdx, draggedObj);
                    } else if (releaseIdx >= 0 && tabsBar.model && tabsBar.model.count > 1 && dragAndDrop.detachTabHandler) {
                        dragAndDrop.detachTabHandler(releaseIdx);
                    }
                }
            }
            onCanceled: {
                resetVerticalAnimation.start();
                if (tabsBar.__overlayDragActive) {
                    tabsBar.__overlayDragActive = false;
                    tabsBar.__overlayDraggedTabObj = null;
                    tabsBar.__overlayDraggedIndex = -1;
                    if (tabsBar.overlayDragCancelHandler) {
                        tabsBar.overlayDragCancelHandler();
                    }
                }
            }
            onWheel: function(wheel) {
                if (wheel.angleDelta.y >= 0) {
                    tabsBar.model.selectTab(tabsBar.model.selectedIndex - 1);
                } else {
                    tabsBar.model.selectTab(tabsBar.model.selectedIndex + 1);
                }
            }

            hoverEnabled: true

            LocalTabs.Tab {
                id: tab
                objectName: "tabItem"

                anchors.left: tabMouseArea.left
                implicitWidth: Math.min(240, tabs.availableWidth / 2)
                width: tabs.overflow ? (tabs.availableWidth / tabs.maximumTabsCount) : Math.min(tabs.maximumTabWidth, implicitWidth)
                height: tabs.height

                readonly property var thisTab: tabsBar.model ? tabsBar.model.get(index) : null
                readonly property var thisWindow: dragAndDrop.thisWindow

                property bool isDragged: tabMouseArea.drag.active
                Drag.active: tab.isDragged && !tabsBar.__overlayDragActive
                Drag.source: tabMouseArea
                Drag.hotSpot.x: width / 2
                Drag.hotSpot.y: height / 2

                states: State {
                    name: "dragging"
                    when: tab.isDragged
                    ParentChange { target: tab; parent: tabs }
                    AnchorChanges { target: tab; anchors.left: undefined }
                }
                transitions: Transition {
                    from: "dragging"
                    ParentAnimation {
                        NumberAnimation { property: "x"; duration: 120; easing.type: Easing.OutCubic }
                    }
                    AnchorAnimation { duration: 120; easing.type: Easing.OutCubic }
                }

                fallbackIcon: tabsBar.fallbackIcon
                iconName: tabsBar.iconNameFromModelItem(typeof(modelData) === "undefined" ? model : modelData, index)
                iconSource: tabsBar.iconSourceFromModelItem(typeof(modelData) === "undefined" ? model : modelData, index)
                isHovered: tabMouseArea.containsMouse
                isFocused: tabsBar.model && tabsBar.model.selectedIndex == index
                isBeforeFocusedTab: tabsBar.model && index == tabsBar.model.selectedIndex - 1
                title: tabsBar.titleFromModelItem(typeof(modelData) === "undefined" ? model : modelData)
                outsideColor: tabsBar.color
                backgroundColor: tabsBar.backgroundColor
                foregroundColor: tabsBar.foregroundColor
                contourColor: tabsBar.contourColor
                actionColor: tabsBar.actionColor
                highlightColor: tabsBar.highlightColor
                onClose: tabsBar.model.removeTab(index)
            }

            LocalTabs.DragHelper {
                id: dragHelper
                expectedAction: dragAndDrop.expectedAction
                mimeType: dragAndDrop.mimeType
                previewBorderWidth: dragAndDrop.previewBorderWidth
                previewSize: dragAndDrop.previewSize
                previewTopCrop: dragAndDrop.previewTopCrop
                previewUrl: dragAndDrop.previewUrlFromIndex(index)
                source: tab
            }

            onPositionChanged: function(mouse) {
                var pullOutCrossed = (mouse.buttons & Qt.LeftButton) && (mouse.y > height * 1.5 || mouse.y < -height * 0.6);
                if (!dragAndDrop.enabled || (!tabMouseArea.drag.active && !tabsBar.__overlayDragActive && !pullOutCrossed) || tabsBar.__execDragActive) {
                    return;
                }

                if (tabsBar.__overlayDragActive) {
                    if (mouse.y >= -height * 0.45 && mouse.y <= height * 1.15) {
                        tabsBar.__overlayDragActive = false;
                        tabsBar.__overlayDraggedTabObj = null;
                        tabsBar.__overlayDraggedIndex = -1;
                        tabMouseArea._suppressReorderAfterOverlay = true;
                        if (tabsBar.overlayDragCancelHandler) {
                            tabsBar.overlayDragCancelHandler();
                        }
                        return;
                    }
                    var curOverlayIdx = (tabsBar.__overlayDraggedTabObj && tabsBar.model && typeof tabsBar.model.indexOf === "function")
                        ? tabsBar.model.indexOf(tabsBar.__overlayDraggedTabObj)
                        : tabsBar.__overlayDraggedIndex;
                    if (curOverlayIdx < 0) curOverlayIdx = index;
                    tabsBar.__overlayDraggedIndex = curOverlayIdx;
                    if (tabsBar.overlayDragMoveHandler) {
                        var movePos = tabMouseArea.mapToItem(tabsBar, mouse.x, mouse.y);
                        tabsBar.overlayDragMoveHandler(movePos.x, movePos.y, curOverlayIdx, tabsBar.__overlayDraggedTabObj || tab.thisTab);
                    }
                    return;
                }

                tab.y = Math.abs(tab.y) > dragAndDrop.maxYDiff ? (tab.y > 0 ? 1 : -1) * dragAndDrop.maxYDiff : tab.y;

                var inStripVertically = (mouse.y >= -height * 0.45 && mouse.y <= height * 1.25);
                if (inStripVertically && !pullOutCrossed && !tabMouseArea._suppressReorderAfterOverlay && tabs.count > 1 && tabsBar.model && typeof tabsBar.model.moveTab === "function") {
                    var draggedModelObj = tabMouseArea._pressedTabObj || tab.thisTab;
                    var curIdx = (draggedModelObj && typeof tabsBar.model.indexOf === "function")
                        ? tabsBar.model.indexOf(draggedModelObj)
                        : tabMouseArea.tabIndex;
                    if (curIdx >= 0) {
                        var slotW = tab.width;
                        var centerX = tab.x + slotW * 0.5 + tabs.contentX - tabs.originX;
                        var hysteresis = Math.min(16, slotW * 0.15);
                        if (curIdx > 0 && centerX < curIdx * slotW - hysteresis) {
                            tabsBar.model.moveTab(curIdx, curIdx - 1);
                            if (curIdx - 1 === tabs.indexFirstVisibleItem) {
                                tabs.animatedPositionAtIndex(Math.max(0, tabs.indexFirstVisibleItem - 1));
                            }
                        } else if (curIdx + 1 < tabs.count && centerX > (curIdx + 1) * slotW + hysteresis) {
                            tabsBar.model.moveTab(curIdx, curIdx + 1);
                            if (curIdx + 1 === tabs.indexLastVisibleItem) {
                                tabs.animatedPositionAtIndex(Math.min(tabs.count - 1, tabs.indexLastVisibleItem + 1));
                            }
                        }
                    }
                }

                if (mouse.y > height * 1.5 || mouse.y < -height * 0.6) {
                    if (tabsBar.overlayDragPreferred) {
                        var overlayTabObj = tabMouseArea._pressedTabObj || tab.thisTab;
                        var overlayIdx = (tabsBar.model && typeof tabsBar.model.indexOf === "function")
                            ? tabsBar.model.indexOf(overlayTabObj)
                            : index;
                        if (overlayIdx < 0) overlayIdx = index;
                        resetVerticalAnimation.start();
                        tabsBar.__overlayDragActive = true;
                        tabsBar.__overlayDraggedTabObj = overlayTabObj;
                        tabsBar.__overlayDraggedIndex = overlayIdx;
                        if (tabsBar.overlayDragBeginHandler) {
                            var beginPos = tabMouseArea.mapToItem(tabsBar, mouse.x, mouse.y);
                            tabsBar.overlayDragBeginHandler(tab, overlayIdx, beginPos.x, beginPos.y);
                        }
                        return;
                    }

                    tabsBar.__execDragActive = true;
                    var draggedTabObj = tabMouseArea._pressedTabObj || tab.thisTab;
                    var currentIdx = (tabsBar.model && typeof tabsBar.model.indexOf === "function")
                        ? tabsBar.model.indexOf(draggedTabObj)
                        : index;
                    if (currentIdx < 0) currentIdx = index;

                    resetVerticalAnimation.start();

                    var payload = dragAndDrop.payloadForIndex ? dragAndDrop.payloadForIndex(currentIdx) : currentIdx;
                    var dropAction = dragAndDrop.execDragHandler
                        ? dragAndDrop.execDragHandler(tab, currentIdx, payload, dragHelper)
                        : dragHelper.execDrag(payload);

                    var latestIdx = (draggedTabObj && tabsBar.model && typeof tabsBar.model.indexOf === "function")
                        ? tabsBar.model.indexOf(draggedTabObj)
                        : currentIdx;

                    tabsBar.__execDragActive = false;

                    if (dropAction === Qt.MoveAction) {
                        if (latestIdx >= 0) {
                            if (typeof tabsBar.model.removeMovedTab === "function") {
                                tabsBar.model.removeMovedTab(latestIdx);
                            } else {
                                tabsBar.model.removeTabWithoutDestroying(latestIdx);
                            }
                        }
                    } else if (dropAction === Qt.CopyAction) {
                        // Moved/cancelled inside the same window
                    } else if (dropAction === Qt.IgnoreAction) {
                        if (latestIdx >= 0 && tabsBar.model && tabsBar.model.count > 1) {
                            if (dragAndDrop.detachTabHandler) {
                                dragAndDrop.detachTabHandler(latestIdx);
                            } else if (windowFactory) {
                                var win = windowFactory.createObject(null, windowFactoryProperties);
                                win.model.addExistingTab(draggedTabObj);
                                win.model.selectTab(win.model.count - 1);
                                win.show();
                                tabsBar.model.removeTabWithoutDestroying(latestIdx);
                            }
                        }
                    }
                }
            }
        }
    }

    property real selectedTabX: 0
    property real selectedTabWidth: 0

    Rectangle {
        id: bottomContourLeft
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: MathUtils.clamp(selectedTabX, leftStepper.width, parent.width - (actionsRow.width + rightStepper.width))
        height: 1
        color: tabsBar.contourColor
    }

    Rectangle {
        id: bottomContourRight
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: MathUtils.clamp(parent.width - selectedTabX - selectedTabWidth, actionsRow.width + rightStepper.width, parent.width - leftStepper.width)
        height: 1
        color: tabsBar.contourColor
    }

    Row {
        id: actionsRow
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right

        Repeater {
            id: actionsRepeater
            model: tabsBar.actions

            LocalTabs.TabButton {
                objectName: modelData ? modelData.objectName : ""
                iconColor: tabsBar.actionColor
                iconName: (modelData && modelData.iconName) ? modelData.iconName : ""
                iconSource: (modelData && modelData.iconName) ? "" : (modelData ? modelData.iconSource : "")
                onClicked: if (modelData) modelData.trigger()
                leftMargin: index === 0 ? 4 : 2
                rightMargin: index === actionsRepeater.count - 1 ? 6 : 2
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: backgroundColor
        opacity: 0.35
        visible: !Window.active || (dimmed && !dropArea.containsDrag)
    }

    Rectangle {
        id: dropInsertIndicator
        z: 5
        visible: dropArea.containsDrag && dropArea.externalInsertIndex >= 0
        width: 3
        height: parent.height - 4
        anchors.verticalCenter: parent.verticalCenter
        color: theme.palette.normal.focus
        x: {
            if (dropArea.externalInsertIndex < 0) return 0;
            var itemW = tabs.overflow
                ? (tabs.availableWidth / Math.max(1, tabs.maximumTabsCount))
                : Math.min(tabs.maximumTabWidth, Math.min(240, tabs.availableWidth / 2));
            var rawX = tabs.x + dropArea.externalInsertIndex * itemW - tabs.contentX;
            return Math.max(tabs.x, Math.min(tabs.x + tabs.width - width, rawX));
        }
    }

    DropArea {
        id: dropArea
        anchors.fill: parent
        keys: [dragAndDrop.mimeType]

        property int externalInsertIndex: -1
        property bool currentDragInternal: false

        function indexFromDropX(dropX) {
            if (tabs.count <= 0) return 0;
            var itemW = tabs.overflow
                ? (tabs.availableWidth / Math.max(1, tabs.maximumTabsCount))
                : Math.min(tabs.maximumTabWidth, Math.min(240, tabs.availableWidth / 2));
            if (!(itemW > 0)) return tabs.count;
            var localX = dropX - tabs.x + tabs.contentX;
            var idx = Math.floor((localX + itemW / 2) / itemW);
            return Math.max(0, Math.min(tabs.count, idx));
        }

        function isKnownSameWindow(evt) {
            return !!(evt && evt.source && evt.source.thisWindow && evt.source.thisWindow === dragAndDrop.thisWindow);
        }

        onEntered: function(drag) {
            if (dragAndDrop.thisWindow) {
                dragAndDrop.thisWindow.raise();
                dragAndDrop.thisWindow.requestActivate();
            }
            currentDragInternal = isKnownSameWindow(drag);
            externalInsertIndex = currentDragInternal ? -1 : indexFromDropX(drag.x);
        }
        onExited: {
            currentDragInternal = false;
            externalInsertIndex = -1;
        }
        onPositionChanged: function(drag) {
            if (isKnownSameWindow(drag)) {
                currentDragInternal = true;
                externalInsertIndex = -1;
            } else {
                currentDragInternal = false;
                externalInsertIndex = indexFromDropX(drag.x);
            }
        }
        onDropped: function(drop) {
            var insertIdx = indexFromDropX(drop.x);
            currentDragInternal = false;
            externalInsertIndex = -1;

            var payload = dragAndDrop.extractPayloadFromDrop ? dragAndDrop.extractPayloadFromDrop(drop) : ({});
            var sameWindow = isKnownSameWindow(drop)
                || (payload && payload.sourcePid === dragAndDrop.currentPid
                    && payload.sourceWindowId && dragAndDrop.windowInstanceId
                    && payload.sourceWindowId === dragAndDrop.windowInstanceId);

            if (sameWindow) {
                var curIdx = -1;
                if (drop.source && drop.source.thisTab && typeof tabsBar.model.indexOf === "function") {
                    curIdx = tabsBar.model.indexOf(drop.source.thisTab);
                } else if (payload && payload.tabIndex !== undefined) {
                    curIdx = payload.tabIndex;
                }
                if (curIdx >= 0 && insertIdx !== curIdx && tabs.count > 1) {
                    var targetPos = Math.min(tabs.count - 1, insertIdx > curIdx ? insertIdx - 1 : insertIdx);
                    if (targetPos !== curIdx) {
                        tabsBar.model.moveTab(curIdx, targetPos);
                    }
                }
                drop.accept(Qt.CopyAction);
                return;
            }

            if (dragAndDrop.handleExternalDrop) {
                if (dragAndDrop.handleExternalDrop(payload, drop, insertIdx)) {
                    drop.accept(Qt.MoveAction);
                }
                return;
            }

            if (drop.source && drop.source.thisTab) {
                tabsBar.model.addExistingTab(drop.source.thisTab, insertIdx);
                drop.accept(Qt.MoveAction);
            }
        }
    }
}
