pragma Singleton
import QtQuick
QtObject {
    property var currentDownloads: []
    readonly property string downloadIdPrefixOfCurrentSession: new Date().getTime().toString()
}
