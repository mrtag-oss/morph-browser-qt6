import QtQuick

FocusScope {
    id: popRoot

    property Item caller: null
    property bool autoClose: true
    property bool grabDismissAreaEvents: true
    property bool __closeOnDismissAreaPress: true
    property real contentWidth: 260
    property real contentHeight: 0
    property bool callerMargin: false

    default property alias contents: bodyHost.data
    readonly property alias __foreground: card

    anchors.fill: parent ? parent : undefined
    visible: false
    z: 19000

    function show() {
        visible = true;
        reposition();
    }

    function hide() {
        visible = false;
    }

    function open() { show(); }
    function close() { hide(); }

    function reposition() {
        if (!popRoot.parent) {
            return;
        }
        var pw = popRoot.parent.width;
        var ph = popRoot.parent.height;
        var cw = card.width;
        var ch = card.height;
        if (caller && caller.parent) {
            var pt = caller.mapToItem(popRoot.parent, 0, 0);
            var targetX = pt.x + (caller.width - cw) / 2;
            var targetY = pt.y + caller.height + 4;
            if (targetY + ch > ph - 8) {
                targetY = pt.y - ch - 4;
            }
            card.x = Math.max(8, Math.min(pw - cw - 8, targetX));
            card.y = Math.max(8, Math.min(ph - ch - 8, targetY));
        } else {
            card.x = Math.max(8, (pw - cw) / 2);
            card.y = Math.max(8, (ph - ch) / 2);
        }
    }

    MouseArea {
        anchors.fill: parent
        visible: popRoot.autoClose
        acceptedButtons: Qt.AllButtons
        onPressed: function(mouse) {
            if (popRoot.autoClose) {
                PopupUtils.close(popRoot);
            }
            mouse.accepted = popRoot.grabDismissAreaEvents;
        }
    }

    Rectangle {
        id: card
        width: Math.min(Math.max(120, popRoot.contentWidth), Math.max(120, (popRoot.parent ? popRoot.parent.width : 600) - 16))
        height: Math.min(Math.max(36, popRoot.contentHeight > 0 ? popRoot.contentHeight : bodyHost.childrenRect.height),
                         Math.max(100, (popRoot.parent ? popRoot.parent.height : 500) - 16))
        radius: 4
        color: theme.palette.normal.overlay
        border.width: 1
        border.color: theme.dark ? "#585858" : "#B0B0B0"
        clip: true

        function show() { popRoot.visible = true; popRoot.reposition(); }
        function hide() { popRoot.visible = false; }

        onWidthChanged: popRoot.reposition()
        onHeightChanged: popRoot.reposition()

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }

        Item {
            id: bodyHost
            anchors.fill: parent
        }
    }
}
