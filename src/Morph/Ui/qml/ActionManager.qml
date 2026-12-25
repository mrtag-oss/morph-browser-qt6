import QtQuick

QtObject {
    id: actionManager
    property list<Action> actions
    signal quit()
}
