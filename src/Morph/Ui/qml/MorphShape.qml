import QtQuick
import QtQuick.Effects

Item {
    id: shapeRoot

    enum Aspect {
        Flat = 0,
        Inset = 1,
        DropShadow = 2
    }

    enum FillMode {
        Stretch = 0,
        PreserveAspectFit = 1,
        PreserveAspectCrop = 2,
        Pad = 3
    }

    enum HAlignment {
        AlignLeft = 0,
        AlignHCenter = 1,
        AlignRight = 2
    }

    enum VAlignment {
        AlignTop = 0,
        AlignVCenter = 1,
        AlignBottom = 2
    }

    property int aspect: MorphShape.Flat
    property alias backgroundColor: bgRect.color
    property alias color: bgRect.color
    property alias border: borderOverlay.border
    property Item source: null
    property alias image: shapeRoot.source
    property int sourceFillMode: MorphShape.PreserveAspectCrop
    property int sourceHorizontalAlignment: MorphShape.AlignHCenter
    property int sourceVerticalAlignment: MorphShape.AlignVCenter
    property var radius: "medium"

    readonly property real _resolvedRadius: {
        if (typeof radius === "number") return radius;
        if (radius === "large") return 8;
        if (radius === "small") return 3;
        return 6;
    }

    function _syncSourceProps() {
        if (!source) return;
        source.parent = sourceHost;
        source.anchors.fill = sourceHost;
        if (source.hasOwnProperty("fillMode")) {
            switch (sourceFillMode) {
            case MorphShape.PreserveAspectFit:  source.fillMode = Image.PreserveAspectFit; break;
            case MorphShape.PreserveAspectCrop: source.fillMode = Image.PreserveAspectCrop; break;
            case MorphShape.Pad:                source.fillMode = Image.Pad; break;
            case MorphShape.Stretch:
            default:                            source.fillMode = Image.Stretch; break;
            }
        }
        if (source.hasOwnProperty("horizontalAlignment")) {
            switch (sourceHorizontalAlignment) {
            case MorphShape.AlignLeft:  source.horizontalAlignment = Image.AlignLeft; break;
            case MorphShape.AlignRight: source.horizontalAlignment = Image.AlignRight; break;
            case MorphShape.AlignHCenter:
            default:                    source.horizontalAlignment = Image.AlignHCenter; break;
            }
        }
        if (source.hasOwnProperty("verticalAlignment")) {
            switch (sourceVerticalAlignment) {
            case MorphShape.AlignTop:    source.verticalAlignment = Image.AlignTop; break;
            case MorphShape.AlignBottom: source.verticalAlignment = Image.AlignBottom; break;
            case MorphShape.AlignVCenter:
            default:                     source.verticalAlignment = Image.AlignVCenter; break;
            }
        }
        if (source.hasOwnProperty("smooth")) source.smooth = true;
        if (source.hasOwnProperty("mipmap")) source.mipmap = true;
    }

    onSourceChanged: _syncSourceProps()
    onSourceFillModeChanged: _syncSourceProps()
    onSourceHorizontalAlignmentChanged: _syncSourceProps()
    onSourceVerticalAlignmentChanged: _syncSourceProps()

    Rectangle {
        id: bgRect
        anchors.fill: parent
        z: -2
        color: theme.palette.normal.foreground
        radius: shapeRoot._resolvedRadius
    }

    Item {
        id: sourceHost
        anchors.fill: parent
        anchors.margins: 1
        z: -1
        clip: true
        visible: !maskedSource.visible
    }

    Rectangle {
        id: roundedMask
        anchors.fill: sourceHost
        radius: Math.max(0, shapeRoot._resolvedRadius - 1)
        color: "#FFFFFF"
        visible: false
        layer.enabled: true
        layer.smooth: true
    }

    MultiEffect {
        id: maskedSource
        anchors.fill: sourceHost
        z: -1
        visible: shapeRoot.source !== null && shapeRoot._resolvedRadius > 0
        source: sourceHost
        maskEnabled: true
        maskSource: roundedMask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
    }

    Rectangle {
        id: borderOverlay
        anchors.fill: parent
        z: 2
        color: "transparent"
        radius: shapeRoot._resolvedRadius
        border.width: 1
        border.color: shapeRoot.aspect === MorphShape.DropShadow
            ? (theme.dark ? "#585858" : "#B8BEC6")
            : (theme.dark ? "#4A4A4A" : "#D4D8DE")
    }
}
