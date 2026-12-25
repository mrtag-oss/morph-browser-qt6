pragma Singleton
import QtQuick

QtObject {
    id: popupUtils

    function open(popup, caller, params) {
        var root = QuickUtils.rootItem(caller);
        if (!root && popup && typeof popup === "object" && popup.parent) {
            root = QuickUtils.rootItem(popup.parent);
        }

        var props = {};
        if (params && typeof params === "object") {
            for (var k in params) {
                props[k] = params[k];
            }
        }

        var obj = QuickUtils.createPopupObject(popup, caller, root, props);
        if (!obj) {
            console.error("PopupUtils.open createPopupObject failed for:", popup);
            return null;
        }
        if (typeof obj.show === "function") {
            obj.show();
        } else if (typeof obj.open === "function") {
            obj.open();
        } else {
            obj.visible = true;
        }
        return obj;
    }

    function close(popup) {
        if (!popup) {
            return;
        }
        if (typeof popup.hide === "function") {
            popup.hide();
        } else if (typeof popup.close === "function") {
            popup.close();
        } else {
            popup.visible = false;
        }
        if (typeof QuickUtils !== "undefined" && QuickUtils && typeof QuickUtils.destroyObject === "function") {
            QuickUtils.destroyObject(popup);
        } else if (typeof popup.destroy === "function") {
            Qt.callLater(function() {
                if (popup) {
                    popup.destroy();
                }
            });
        }
    }
}
