import QtQuick
import Morph.Ui 1.0

/*
 * Responsive grid that computes column count and spacing from available width.
 */
Item {
    id: responsiveGrid

    property int minimumHorizontalSpacing: units.gu(0.5)
    property int maximumNumberOfColumns: 6
    readonly property int columns: gridView.columns
    property alias verticalSpacing: gridView.verticalSpacing
    readonly property alias margins: gridView.margin
    property int delegateWidth: units.gu(13.5)
    property int delegateHeight: units.gu(16)
    property alias model: gridView.model
    property alias delegate: gridView.delegate
    readonly property int cellWidth: gridView.cellWidth
    readonly property int cellHeight: gridView.cellHeight
    property alias interactive: gridView.interactive
    readonly property alias flicking: gridView.flicking
    readonly property alias moving: gridView.moving
    readonly property alias pressDelay: gridView.pressDelay
    property alias highlightIndex: gridView.highlightIndex
    readonly property alias currentItem: gridView.currentItem
    readonly property alias count: gridView.count

    function contentHeightForRows(rows) {
        return rows * cellHeight + verticalSpacing
    }

    GridView {
        id: gridView
        objectName: "responsiveGridViewGrid"

        anchors {
            fill: parent
            leftMargin: margin / 2 + horizontalSpacing / 2
            rightMargin: margin / 2 - horizontalSpacing / 2
            topMargin: verticalSpacing
        }

        clip: count > 0 && parent.height !== responsiveGrid.contentHeightForRows(Math.ceil(count / Math.max(1, columns)))

        function pixelToGU(value) {
            return Math.floor(value / units.gu(1))
        }

        function spacingForColumns(cols) {
            var spacingGU = pixelToGU(allocatableHorizontalSpace / (cols + 1))
            return Math.max(minimumHorizontalSpacing, units.gu(spacingGU))
        }

        function columnsForSpacing(spacing) {
            return Math.max(1, Math.floor(parent.width / (delegateWidth + spacing)))
        }

        property int columns: Math.min(columnsForSpacing(minimumHorizontalSpacing), maximumNumberOfColumns)
        property real allocatableHorizontalSpace: Math.max(0, parent.width - columns * delegateWidth)
        property real horizontalSpacing: spacingForColumns(columns)
        property real verticalSpacing: horizontalSpacing
        property int margin: Math.max(0, Math.floor(allocatableHorizontalSpace - columns * horizontalSpacing))
        property int highlightIndex: -1

        cellWidth: delegateWidth + horizontalSpacing
        cellHeight: delegateHeight + verticalSpacing

        onHighlightIndexChanged: {
            if (highlightIndex !== -1) {
                currentIndex = highlightIndex
            }
        }
    }
}
