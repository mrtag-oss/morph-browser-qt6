import QtQuick
import QtQuick.Controls as QQC2

Item {
    id: layout

    readonly property alias title: titleLabel
    readonly property alias subtitle: subtitleLabel
    readonly property alias summary: summaryLabel
    readonly property alias mainSlot: mainSlotCol
    readonly property LayoutPadding padding: LayoutPadding {
        id: padObj
    }

    default property alias _slotChildren: slotStash.data

    anchors.left: parent ? parent.left : undefined
    anchors.right: parent ? parent.right : undefined
    implicitHeight: Math.max(44,
        Math.max(mainSlotCol.implicitHeight, leadingRow.implicitHeight, trailingRow.implicitHeight)
        + padObj.top + padObj.bottom)
    height: implicitHeight

    Item {
        id: slotStash
        visible: false
        onChildrenChanged: layout._reparentSlots()
    }

    Component.onCompleted: _reparentSlots()

    function _reparentSlots() {
        if (typeof QuickUtils === "undefined" || !QuickUtils) {
            return;
        }
        var kids = [];
        for (var i = 0; i < slotStash.children.length; ++i) {
            kids.push(slotStash.children[i]);
        }
        for (var j = 0; j < kids.length; ++j) {
            var c = kids[j];
            if (!c) continue;
            var pos = QuickUtils.slotPosition(c);
            if (pos === SlotsLayout.Leading || pos === SlotsLayout.First) {
                c.parent = leadingRow;
            } else {
                c.parent = trailingRow;
            }
            c.anchors.verticalCenter = c.parent.verticalCenter;
        }
    }

    Row {
        id: leadingRow
        anchors.left: parent.left
        anchors.leftMargin: padObj.leading
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }

    Column {
        id: mainSlotCol
        anchors.left: leadingRow.width > 0 ? leadingRow.right : parent.left
        anchors.leftMargin: leadingRow.width > 0 ? 10 : padObj.leading
        anchors.right: trailingRow.width > 0 ? trailingRow.left : parent.right
        anchors.rightMargin: trailingRow.width > 0 ? 10 : padObj.trailing
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Label {
            id: titleLabel
            width: parent.width
            textSize: Label.Medium
            elide: Text.ElideRight
            color: theme.palette.normal.backgroundText
            visible: text.length > 0
        }

        Label {
            id: subtitleLabel
            width: parent.width
            textSize: Label.Small
            elide: Text.ElideRight
            color: theme.palette.normal.backgroundSecondaryText
            visible: text.length > 0
        }

        Label {
            id: summaryLabel
            width: parent.width
            textSize: Label.XSmall
            wrapMode: Text.WordWrap
            elide: Text.ElideRight
            maximumLineCount: 2
            color: theme.palette.normal.backgroundTertiaryText
            visible: text.length > 0
        }
    }

    Row {
        id: trailingRow
        anchors.right: parent.right
        anchors.rightMargin: padObj.trailing
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }
}
