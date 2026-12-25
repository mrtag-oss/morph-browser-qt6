import QtQuick

Item {
    id: swipeArea

    enum Direction {
        Rightwards = 0,
        Leftwards = 1,
        Downwards = 2,
        Upwards = 3
    }

    property int direction: SwipeArea.Upwards
    property bool immediateRecognition: false
    property bool dragging: dragHandler.active
    property real distance: {
        if (!dragHandler.active) return 0;
        var t = dragHandler.translation;
        if (direction === SwipeArea.Upwards) return Math.max(0, -t.y);
        if (direction === SwipeArea.Downwards) return Math.max(0, t.y);
        if (direction === SwipeArea.Leftwards) return Math.max(0, -t.x);
        return Math.max(0, t.x);
    }

    signal swipeStarted()
    signal swipeEnded()

    // DragHandler never swallows simple clicks/taps, letting items underneath
    // (such as bottomEdgeHintMouseArea) receive clicks normally while still
    // recognizing upward edge swipes cleanly.
    DragHandler {
        id: dragHandler
        target: null
        enabled: swipeArea.enabled
        acceptedDevices: PointerDevice.TouchScreen
        dragThreshold: 8
        xAxis.enabled: swipeArea.direction === SwipeArea.Leftwards || swipeArea.direction === SwipeArea.Rightwards
        yAxis.enabled: swipeArea.direction === SwipeArea.Upwards || swipeArea.direction === SwipeArea.Downwards
        onActiveChanged: {
            if (active) {
                swipeArea.swipeStarted();
            } else {
                swipeArea.swipeEnded();
            }
        }
    }
}
