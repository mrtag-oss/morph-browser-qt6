import QtQuick

QtObject {
    id: actionList
    default property list<Action> children
    readonly property alias actions: actionList.children
}
