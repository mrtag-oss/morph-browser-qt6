/*
 * Copyright 2026 UBports Foundation
 *
 * This file is part of morph-browser.
 *
 * morph-browser is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * morph-browser is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import QtQuick
import QtQuick.Window
import Morph.Ui 1.0
import webbrowsercommon.private 0.1
import "EditableSelectionHelper.js" as EditableSelectionHelper

Item {
    id: root
    objectName: "autoscrollOverlay"
    anchors.fill: parent
    z: 140
    visible: active || indicatorOpacity > 0.01

    property var targetWebview: null
    property string hoveredUrl: ""
    property bool eligible: true

    property bool active: false
    property bool candidatePending: false
    property real anchorX: 0
    property real anchorY: 0
    property real pointerX: 0
    property real pointerY: 0
    property bool canScrollX: false
    property bool canScrollY: false
    property bool middleHeld: false
    property bool draggedOutsideDeadzone: false

    // Chrome-style anchor visibility & active directional state
    property bool outsideDeadzone: false
    property real indicatorOpacity: (active && !outsideDeadzone) ? 1.0 : 0.0
    property real indicatorScale: (active && !outsideDeadzone) ? 1.0 : 0.82
    property real animDirX: 0
    property real animDirY: 0
    property real animSpeed: 0
    property int activeCursorCode: -1

    Behavior on indicatorOpacity {
        NumberAnimation {
            duration: (root.active && !root.outsideDeadzone) ? 85 : 65
            easing.type: Easing.OutCubic
        }
    }

    Behavior on indicatorScale {
        NumberAnimation {
            duration: (root.active && !root.outsideDeadzone) ? 95 : 65
            easing.type: Easing.OutCubic
        }
    }

    property int __reqSeq: 0
    property real __accX: 0
    property real __accY: 0
    property double __lastTickMs: 0

    readonly property real deadzone: Math.max(10, units.dp(12))

    function beginCandidate(x, y) {
        if (active) {
            stop();
            return;
        }
        if (!eligible || !targetWebview) {
            return;
        }
        if (hoveredUrl && hoveredUrl.length > 0) {
            return;
        }

        __reqSeq += 1;
        var seq = __reqSeq;
        anchorX = x;
        anchorY = y;
        pointerX = x;
        pointerY = y;
        middleHeld = true;
        draggedOutsideDeadzone = false;
        __accX = 0;
        __accY = 0;

        // PDF viewer runs inside chrome-extension:// where user JS cannot inspect
        // the extension DOM; activate immediately with smooth native wheel scroll.
        var curUrl = targetWebview.url ? targetWebview.url.toString() : "";
        if (UrlUtils.isPdfViewerExtensionUrl(curUrl)) {
            canScrollY = true;
            canScrollX = (targetWebview.zoomFactor > 1.05);
            activate();
            return;
        }

        if (typeof targetWebview.runJavaScript !== "function") {
            return;
        }
        candidatePending = true;
        var zf = (targetWebview.zoomFactor && targetWebview.zoomFactor > 0) ? targetWebview.zoomFactor : 1.0;
        targetWebview.runJavaScript(
            EditableSelectionHelper.buildAutoscrollHitTestScript(x / zf, y / zf),
            function(res) {
                if (seq !== root.__reqSeq || !root.candidatePending) {
                    return;
                }
                root.candidatePending = false;
                if (!res || !res.allow) {
                    root.middleHeld = false;
                    return;
                }
                if (!root.middleHeld && root.draggedOutsideDeadzone) {
                    return;
                }
                root.canScrollX = !!res.canX;
                root.canScrollY = !!res.canY;
                root.activate();
            }
        );
    }

    function activate() {
        candidatePending = false;
        outsideDeadzone = false;
        __accX = 0;
        __accY = 0;
        animDirX = 0;
        animDirY = 0;
        animSpeed = 0;
        __lastTickMs = Date.now();
        active = true;
        updateCursor();
        anchorCanvas.requestPaint();
    }

    function updatePointer(x, y) {
        pointerX = x;
        pointerY = y;
        if (!draggedOutsideDeadzone) {
            var dx = x - anchorX;
            var dy = y - anchorY;
            if ((dx * dx + dy * dy) > (deadzone * deadzone)) {
                draggedOutsideDeadzone = true;
            }
        }
        if (active) {
            updateCursor();
        }
    }

    function handleMiddleRelease(x, y) {
        pointerX = x;
        pointerY = y;
        var dx = x - anchorX;
        var dy = y - anchorY;
        if ((dx * dx + dy * dy) > (deadzone * deadzone)) {
            draggedOutsideDeadzone = true;
        }
        middleHeld = false;
        if (active && draggedOutsideDeadzone) {
            stop();
        }
    }

    function stop() {
        __reqSeq += 1;
        var wasActive = active;
        active = false;
        outsideDeadzone = false;
        candidatePending = false;
        middleHeld = false;
        draggedOutsideDeadzone = false;
        __accX = 0;
        __accY = 0;
        activeCursorCode = -1;
        if (wasActive) {
            BrowserUtils.clearAutoscrollCursor();
        }
    }

    function updateCursor() {
        var dx = canScrollX ? (pointerX - anchorX) : 0;
        var dy = canScrollY ? (pointerY - anchorY) : 0;
        var dist = Math.hypot(dx, dy);
        outsideDeadzone = dist > deadzone;

        // Chrome/Chromium exact cursor codes:
        // 1000=center 4-way, 1001=center V, 1002=center H
        // 1010=N (▲•), 1011=NE, 1012=E (•▶), 1013=SE, 1014=S (•▼), 1015=SW, 1016=W (◀•), 1017=NW
        var code = 1000;
        if (dist <= deadzone) {
            if (canScrollX && canScrollY) {
                code = 1000;
            } else if (canScrollY) {
                code = 1001;
            } else {
                code = 1002;
            }
        } else if (canScrollX && canScrollY) {
            // 8 angular octants (45-degree sectors) matching Chromium's AutoscrollController
            // angleDeg: 0=North, 90=East, 180=South, 270=West
            var angleDeg = (Math.atan2(dx, -dy) * 180.0 / Math.PI + 360.0) % 360.0;
            var octant = Math.round(angleDeg / 45.0) % 8;
            code = 1010 + octant;
        } else if (canScrollY) {
            code = (dy < 0) ? 1010 : 1014;
        } else {
            code = (dx > 0) ? 1012 : 1016;
        }

        if (code !== activeCursorCode) {
            activeCursorCode = code;
            BrowserUtils.setAutoscrollCursor(code);
        }
    }

    onEligibleChanged: {
        if (!eligible && (active || candidatePending)) {
            stop();
        }
    }

    Component.onDestruction: stop()

    Timer {
        id: scrollTimer
        interval: 16
        repeat: true
        running: root.active
        onTriggered: {
            if (!root.active || !root.targetWebview) {
                return;
            }
            var now = Date.now();
            var dt = (root.__lastTickMs > 0) ? ((now - root.__lastTickMs) / 1000.0) : 0.016;
            root.__lastTickMs = now;
            if (dt < 0.004) dt = 0.004;
            if (dt > 0.050) dt = 0.050;

            var dx = root.canScrollX ? (root.pointerX - root.anchorX) : 0;
            var dy = root.canScrollY ? (root.pointerY - root.anchorY) : 0;

            var vx = 0;
            var vy = 0;
            var targetDirX = 0;
            var targetDirY = 0;
            if (Math.abs(dx) > root.deadzone) {
                var effX = Math.abs(dx) - root.deadzone;
                var speedX = Math.min(4200.0, effX * 3.2 + effX * effX * 0.045);
                vx = (dx > 0 ? 1 : -1) * speedX;
                targetDirX = (dx > 0 ? 1 : -1) * Math.min(1.0, effX / 110.0);
            }
            if (Math.abs(dy) > root.deadzone) {
                var effY = Math.abs(dy) - root.deadzone;
                var speedY = Math.min(4200.0, effY * 3.2 + effY * effY * 0.045);
                vy = (dy > 0 ? 1 : -1) * speedY;
                targetDirY = (dy > 0 ? 1 : -1) * Math.min(1.0, effY / 110.0);
            }

            var targetSpeed = Math.min(1.0, Math.hypot(vx, vy) / 1400.0);
            var lerp = Math.min(1.0, dt * 18.0);
            root.animDirX += (targetDirX - root.animDirX) * lerp;
            root.animDirY += (targetDirY - root.animDirY) * lerp;
            root.animSpeed += (targetSpeed - root.animSpeed) * lerp;

            if (vx === 0 && vy === 0) {
                root.__accX = 0;
                root.__accY = 0;
                return;
            }

            root.__accX += vx * dt;
            root.__accY += vy * dt;

            var stepX = (root.__accX >= 0) ? Math.floor(root.__accX) : Math.ceil(root.__accX);
            var stepY = (root.__accY >= 0) ? Math.floor(root.__accY) : Math.ceil(root.__accY);
            if (stepX === 0 && stepY === 0) {
                return;
            }
            root.__accX -= stepX;
            root.__accY -= stepY;

            // Qt wheel convention: negative dy scrolls DOWN, negative dx scrolls RIGHT.
            var wheelX = -stepX;
            var wheelY = -stepY;
            var angleX = wheelX * 2;
            var angleY = wheelY * 2;

            if (typeof root.targetWebview.forwardWheelDeltaAt === "function") {
                root.targetWebview.forwardWheelDeltaAt(
                    root.anchorX, root.anchorY,
                    wheelX, wheelY,
                    angleX, angleY,
                    0, 0, false
                );
            } else {
                BrowserUtils.sendWheelEventAt(
                    root.targetWebview,
                    root.anchorX, root.anchorY,
                    wheelX, wheelY,
                    angleX, angleY
                );
            }
        }
    }

    // Authentic clean Chrome/Edge anchor circle at the exact middle-click point;
    // disappears cleanly while scrolling outside the deadzone so only directional arrows remain
    Canvas {
        id: anchorCanvas
        objectName: "autoscrollIndicator"
        readonly property real badgeSize: Math.round(units.dp(32))
        width: badgeSize
        height: badgeSize
        x: Math.round(Math.max(0, Math.min(Math.max(0, root.width - width), root.anchorX - width * 0.5)))
        y: Math.round(Math.max(0, Math.min(Math.max(0, root.height - height), root.anchorY - height * 0.5)))
        visible: root.indicatorOpacity > 0.01
        opacity: root.indicatorOpacity
        scale: root.indicatorScale
        transformOrigin: Item.Center
        antialiasing: true
        smooth: true

        onVisibleChanged: {
            if (visible) {
                requestPaint();
            }
        }

        Connections {
            target: root
            function onCanScrollXChanged() { if (anchorCanvas.visible) anchorCanvas.requestPaint(); }
            function onCanScrollYChanged() { if (anchorCanvas.visible) anchorCanvas.requestPaint(); }
        }

        onPaint: {
            var ctx = getContext("2d");
            ctx.reset();
            var w = width;
            var h = height;
            var cx = w * 0.5;
            var cy = h * 0.5;
            var r = Math.min(w, h) * 0.42;

            // Subtle soft shadow
            ctx.beginPath();
            ctx.arc(cx, cy + units.dp(0.6), r + units.dp(1.0), 0, Math.PI * 2);
            ctx.fillStyle = "rgba(0, 0, 0, 0.12)";
            ctx.fill();

            // Clean light circular disc with crisp dark border (matches Chrome/Edge pan icon)
            ctx.beginPath();
            ctx.arc(cx, cy, r, 0, Math.PI * 2);
            ctx.fillStyle = "rgba(255, 255, 255, 0.92)";
            ctx.fill();
            ctx.lineWidth = Math.max(1.0, units.dp(1.15));
            ctx.strokeStyle = "#3f3f3f";
            ctx.stroke();

            // Center dot
            var dotR = Math.max(1.5, r * 0.145);
            ctx.beginPath();
            ctx.arc(cx, cy, dotR, 0, Math.PI * 2);
            ctx.fillStyle = "#1a1a1a";
            ctx.fill();

            // Crisp directional triangles
            ctx.fillStyle = "#1a1a1a";
            var triTip = r * 0.72;
            var triBase = r * 0.38;
            var triHalfW = r * 0.28;

            if (root.canScrollY) {
                ctx.beginPath();
                ctx.moveTo(cx, cy - triTip);
                ctx.lineTo(cx - triHalfW, cy - triBase);
                ctx.lineTo(cx + triHalfW, cy - triBase);
                ctx.closePath();
                ctx.fill();

                ctx.beginPath();
                ctx.moveTo(cx, cy + triTip);
                ctx.lineTo(cx - triHalfW, cy + triBase);
                ctx.lineTo(cx + triHalfW, cy + triBase);
                ctx.closePath();
                ctx.fill();
            }

            if (root.canScrollX) {
                ctx.beginPath();
                ctx.moveTo(cx - triTip, cy);
                ctx.lineTo(cx - triBase, cy - triHalfW);
                ctx.lineTo(cx - triBase, cy + triHalfW);
                ctx.closePath();
                ctx.fill();

                ctx.beginPath();
                ctx.moveTo(cx + triTip, cy);
                ctx.lineTo(cx + triBase, cy - triHalfW);
                ctx.lineTo(cx + triBase, cy + triHalfW);
                ctx.closePath();
                ctx.fill();
            }
        }
    }
}
