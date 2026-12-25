import QtQuick
import QtQuick.Controls as QQC2

QQC2.Action {
    id: actionObj

    enum ParameterType {
        None = 0,
        String = 1,
        Integer = 2,
        Bool = 3,
        Real = 4,
        Object = 5
    }

    property string name: ""
    property string description: ""
    property string keywords: ""
    property string iconName: ""
    property url iconSource: iconName ? ("image://morph-icon/" + iconName) : ""
    property bool visible: true
    property int parameterType: Action.None
}
