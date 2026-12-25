import QtQuick

FocusScope {
    id: pageRoot
    property Item header: null
    property string title: ""
    property var flickable: null

    onHeaderChanged: {
        if (header) {
            header.parent = pageRoot;
            header.anchors.top = pageRoot.top;
            header.anchors.left = pageRoot.left;
            header.anchors.right = pageRoot.right;
            header.z = 10;
        }
    }
}
