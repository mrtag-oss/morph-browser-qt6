import QtQuick

Text {
    id: lbl

    enum TextSize {
        XxSmall = 0,
        XSmall = 1,
        Small = 2,
        Medium = 3,
        Large = 4,
        XLarge = 5
    }

    property int textSize: Label.Medium
    property var fontSize: ""

    font.pixelSize: {
        if (typeof fontSize === "string" && fontSize.length > 0) {
            switch (fontSize) {
            case "xx-small": return 10;
            case "x-small":  return 11;
            case "small":    return 13;
            case "large":    return 18;
            case "x-large":  return 22;
            case "medium":
            default:         return 14;
            }
        }
        var sz = (typeof fontSize === "number" && fontSize >= 0) ? fontSize : textSize;
        switch (sz) {
        case Label.XxSmall: return 10;
        case Label.XSmall:  return 11;
        case Label.Small:   return 13;
        case Label.Large:   return 18;
        case Label.XLarge:  return 22;
        case Label.Medium:
        default:            return 14;
        }
    }

    color: theme.palette.normal.backgroundText
}
