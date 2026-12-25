import QtQuick
import QtQuick.Controls as QQC2

QQC2.ScrollBar {
    id: sb
    property Flickable flickableItem: null
    property int align: Qt.AlignTrailing

    parent: flickableItem ? flickableItem : sb.parent
    orientation: (align === Qt.AlignTop || align === Qt.AlignBottom) ? Qt.Horizontal : Qt.Vertical
    policy: QQC2.ScrollBar.AsNeeded
    Accessible.ignored: !visible

    anchors.top: orientation === Qt.Vertical ? parent.top : (align === Qt.AlignTop ? parent.top : undefined)
    anchors.bottom: orientation === Qt.Vertical ? parent.bottom : (align === Qt.AlignBottom ? parent.bottom : undefined)
    anchors.right: orientation === Qt.Horizontal ? parent.right : (align !== Qt.AlignLeading ? parent.right : undefined)
    anchors.left: orientation === Qt.Horizontal ? parent.left : (align === Qt.AlignLeading ? parent.left : undefined)

    Component.onCompleted: {
        if (flickableItem) {
            if (orientation === Qt.Vertical) {
                flickableItem.QQC2.ScrollBar.vertical = sb;
            } else {
                flickableItem.QQC2.ScrollBar.horizontal = sb;
            }
        }
    }
    onFlickableItemChanged: {
        if (flickableItem) {
            if (orientation === Qt.Vertical) {
                flickableItem.QQC2.ScrollBar.vertical = sb;
            } else {
                flickableItem.QQC2.ScrollBar.horizontal = sb;
            }
        }
    }
}
