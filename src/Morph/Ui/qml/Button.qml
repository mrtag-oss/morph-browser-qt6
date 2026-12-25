import QtQuick
import QtQuick.Controls as QQC2

QQC2.Button {
    id: btn

    property color color: "transparent"
    property color strokeColor: "transparent"
    property string iconName: ""
    property url iconSource: ""
    property var _morphAction: null
    property bool activeFocusOnPress: false

    // Compat with Lomiri Button action: Action { ... }
    property alias iconPosition: btn._iconPos
    property int _iconPos: 0

    readonly property string _effectiveIconName: btn.iconName.length > 0
        ? btn.iconName
        : ((btn.action && btn.action.iconName) ? btn.action.iconName : "")
    readonly property url _effectiveIconSource: btn.iconSource.toString().length > 0
        ? btn.iconSource
        : ((btn.action && btn.action.iconSource) ? btn.action.iconSource : "")
    readonly property bool _hasCustomFill: color.a > 0.01
    readonly property bool _hasCustomStroke: strokeColor.a > 0.01
    readonly property bool _customFillIsDark: _hasCustomFill
        && (0.299 * color.r + 0.587 * color.g + 0.114 * color.b) < 0.56

    implicitHeight: Math.max(32, contentItem ? contentItem.implicitHeight + topPadding + bottomPadding : 32)
    leftPadding: 14
    rightPadding: 14
    topPadding: 6
    bottomPadding: 6
    hoverEnabled: true

    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.ignored: !visible

    // Use native Qt 6 Fusion button look by default, and clean Fusion-style tinted button when color/strokeColor is specified
    background: Rectangle {
        radius: 3
        color: {
            if (btn._hasCustomFill) {
                if (!btn.enabled) return Qt.rgba(btn.color.r, btn.color.g, btn.color.b, 0.45);
                if (btn.down) return Qt.darker(btn.color, 1.15);
                if (btn.hovered) return Qt.lighter(btn.color, 1.07);
                return btn.color;
            }
            if (btn._hasCustomStroke) {
                if (btn.down) return theme.palette.selected.background;
                if (btn.hovered) return theme.dark ? "#3F3F3F" : "#F5F5F5";
                return theme.palette.normal.foreground;
            }
            if (!btn.enabled) return theme.dark ? "#303030" : "#EAEAEA";
            if (btn.down) return theme.dark ? "#2E2E2E" : "#D6D6D6";
            if (btn.hovered) return theme.dark ? "#454545" : "#F3F3F3";
            return theme.dark ? "#3A3A3A" : "#E8E8E8";
        }
        border.width: 1
        border.color: {
            if (btn.activeFocus) return theme.palette.normal.focus;
            if (btn._hasCustomStroke) return btn.strokeColor;
            if (btn._hasCustomFill) return Qt.darker(btn.color, 1.2);
            return theme.dark ? "#585858" : "#B8B8B8";
        }
        gradient: (!btn._hasCustomFill && !btn._hasCustomStroke && !btn.down) ? fusionGrad : null

        Gradient {
            id: fusionGrad
            GradientStop { position: 0.0; color: btn.hovered ? (theme.dark ? "#4A4A4A" : "#FAFAFA") : (theme.dark ? "#404040" : "#F4F4F4") }
            GradientStop { position: 1.0; color: btn.hovered ? (theme.dark ? "#3C3C3C" : "#EAEAEA") : (theme.dark ? "#343434" : "#E0E0E0") }
        }
    }

    contentItem: Item {
        implicitWidth: contentRow.implicitWidth
        implicitHeight: contentRow.implicitHeight

        Row {
            id: contentRow
            spacing: (iconItem.visible && textLabel.visible) ? 6 : 0
            anchors.centerIn: parent

            Icon {
                id: iconItem
                visible: btn._effectiveIconName.length > 0 || btn._effectiveIconSource.toString().length > 0
                name: btn._effectiveIconName
                source: btn._effectiveIconName.length > 0 ? "" : btn._effectiveIconSource
                width: 16
                height: 16
                anchors.verticalCenter: parent.verticalCenter
                color: textLabel.color
            }

            Text {
                id: textLabel
                visible: btn.text.length > 0
                readonly property real maxTextW: Math.max(0, btn.availableWidth - (iconItem.visible ? (iconItem.width + contentRow.spacing) : 0))
                width: (btn.availableWidth > 0 && implicitWidth > maxTextW) ? maxTextW : implicitWidth
                text: btn.text
                font: btn.font
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
                color: {
                    if (!btn.enabled) return theme.palette.disabled.backgroundText;
                    if (btn._hasCustomFill) return btn._customFillIsDark ? "#FFFFFF" : "#1B1B1B";
                    return theme.palette.normal.backgroundText;
                }
            }
        }
    }
}
