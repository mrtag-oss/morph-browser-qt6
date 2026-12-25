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

(function () {
    if (window.location && window.location.protocol === "chrome-extension:") {
        return;
    }
    if (window.__morphScrollbarThemeInstalled) {
        return;
    }
    window.__morphScrollbarThemeInstalled = true;

    if (typeof window.__morphDesktopMode !== "boolean") {
        var initUa = navigator.userAgent || "";
        window.__morphDesktopMode = !(initUa.includes("Mobile") || initUa.includes("like Android"));
    }

    function isDesktopMode() {
        return !!window.__morphDesktopMode;
    }

    var STYLE_ID = "__morph_scrollbar_style";
    var HOST_ID = "__morph_mobile_scrollbar_host";
    var HIDE_DELAY_MS = 850;

    var SELECTION_CSS =
        "::selection {background-color: rgba(125, 198, 248, 0.82) !important; color: #000000 !important;}";

    var DESKTOP_CSS =
        "::-webkit-scrollbar {width: 12px;height: 12px;}" +
        "::-webkit-scrollbar-track {border-radius: 0px;}" +
        "::-webkit-scrollbar-thumb {background: rgba(0, 0, 0, 0.4);border-radius: 10px;}" +
        "::-webkit-scrollbar-thumb:hover {background: rgba(0, 0, 0, 0.6);} " +
        SELECTION_CSS;

    var MOBILE_CSS =
        "html, body, * {scrollbar-width: none !important;}" +
        "::-webkit-scrollbar {display: none !important;width: 0 !important;height: 0 !important;} " +
        SELECTION_CSS;

    var styleNode = null;
    var hostEl = null;
    var thumbV = null;
    var thumbH = null;
    var vHideTimer = null;
    var hHideTimer = null;
    var pendingRaf = 0;
    var pendingTarget = null;
    var lastPosMap = (typeof WeakMap !== "undefined") ? new WeakMap() : null;
    var docLastTop = 0;
    var docLastLeft = 0;

    function ensureStyleNode() {
        if (styleNode && styleNode.parentNode) {
            return styleNode;
        }
        styleNode = document.getElementById(STYLE_ID);
        if (!styleNode) {
            styleNode = document.createElement("style");
            styleNode.id = STYLE_ID;
            styleNode.type = "text/css";
        }
        var target = document.head || document.documentElement;
        if (target && styleNode.parentNode !== target) {
            target.appendChild(styleNode);
        }
        return styleNode;
    }

    function hideIndicatorsImmediate() {
        if (vHideTimer !== null) {
            clearTimeout(vHideTimer);
            vHideTimer = null;
        }
        if (hHideTimer !== null) {
            clearTimeout(hHideTimer);
            hHideTimer = null;
        }
        if (pendingRaf) {
            cancelAnimationFrame(pendingRaf);
            pendingRaf = 0;
        }
        pendingTarget = null;
        if (thumbV) {
            thumbV.classList.remove("visible");
        }
        if (thumbH) {
            thumbH.classList.remove("visible");
        }
    }

    function ensureOverlayHost() {
        if (hostEl && hostEl.parentNode === document.documentElement && thumbV && thumbH) {
            return true;
        }
        if (!document.documentElement) {
            return false;
        }
        var existing = document.getElementById(HOST_ID);
        if (existing && existing.parentNode) {
            existing.parentNode.removeChild(existing);
        }
        hostEl = document.createElement("div");
        hostEl.id = HOST_ID;
        hostEl.setAttribute("aria-hidden", "true");
        hostEl.style.cssText =
            "all: initial !important;" +
            "position: fixed !important;" +
            "left: 0 !important;" +
            "top: 0 !important;" +
            "width: 0 !important;" +
            "height: 0 !important;" +
            "overflow: visible !important;" +
            "pointer-events: none !important;" +
            "z-index: 2147483647 !important;";

        var shadow = hostEl.attachShadow({ mode: "open" });
        var shadowStyle = document.createElement("style");
        shadowStyle.textContent =
            ".thumb {" +
            "  position: fixed;" +
            "  left: 0;" +
            "  top: 0;" +
            "  pointer-events: none;" +
            "  box-sizing: border-box;" +
            "  border-radius: 999px;" +
            "  background: rgba(96, 102, 112, 0.72);" +
            "  box-shadow: 0 0 0 1px rgba(255, 255, 255, 0.35);" +
            "  opacity: 0;" +
            "  visibility: hidden;" +
            "  will-change: opacity, transform;" +
            "  transition: opacity 320ms ease-in, visibility 0ms linear 320ms;" +
            "}" +
            ".thumb.visible {" +
            "  opacity: 1;" +
            "  visibility: visible;" +
            "  transition: opacity 90ms ease-out, visibility 0ms linear 0ms;" +
            "}";
        shadow.appendChild(shadowStyle);

        thumbV = document.createElement("div");
        thumbV.className = "thumb thumb-v";
        shadow.appendChild(thumbV);

        thumbH = document.createElement("div");
        thumbH.className = "thumb thumb-h";
        shadow.appendChild(thumbH);

        document.documentElement.appendChild(hostEl);
        return true;
    }

    function applyScrollbarMode(desktop) {
        if (typeof desktop === "boolean") {
            window.__morphDesktopMode = desktop;
        }
        var node = ensureStyleNode();
        if (node) {
            node.textContent = isDesktopMode() ? DESKTOP_CSS : MOBILE_CSS;
        }
        if (isDesktopMode()) {
            hideIndicatorsImmediate();
        }
    }

    window.__morphApplyScrollbarMode = applyScrollbarMode;

    function isMainDocTarget(t) {
        return !t || t === window || t === document ||
            t === document.documentElement || t === document.body;
    }

    function updateIndicatorsForTarget(target) {
        if (isDesktopMode() || !ensureOverlayHost()) {
            return;
        }

        var isMain = isMainDocTarget(target);
        var boxLeft = 0;
        var boxTop = 0;
        var boxW = window.innerWidth || 0;
        var boxH = window.innerHeight || 0;
        var scale = 1;
        var scrollTop = 0;
        var scrollLeft = 0;
        var scrollH = 0;
        var scrollW = 0;
        var viewH = 0;
        var viewW = 0;
        var prevTop = 0;
        var prevLeft = 0;

        if (isMain) {
            var se = document.scrollingElement || document.documentElement || document.body;
            if (!se) {
                return;
            }
            var vv = window.visualViewport;
            if (vv && vv.width > 0 && vv.height > 0) {
                scale = (vv.scale > 0) ? vv.scale : 1;
                boxLeft = vv.offsetLeft || 0;
                boxTop = vv.offsetTop || 0;
                boxW = vv.width;
                boxH = vv.height;
            }
            scrollTop = (typeof window.scrollY === "number" ? window.scrollY : se.scrollTop) || 0;
            scrollLeft = (typeof window.scrollX === "number" ? window.scrollX : se.scrollLeft) || 0;
            scrollH = Math.max(se.scrollHeight || 0, document.documentElement ? document.documentElement.scrollHeight : 0);
            scrollW = Math.max(se.scrollWidth || 0, document.documentElement ? document.documentElement.scrollWidth : 0);
            viewH = window.innerHeight || se.clientHeight || boxH;
            viewW = window.innerWidth || se.clientWidth || boxW;
            prevTop = docLastTop;
            prevLeft = docLastLeft;
            docLastTop = scrollTop;
            docLastLeft = scrollLeft;
        } else {
            if (!target || target.nodeType !== 1 || target.tagName === "INPUT") {
                return;
            }
            var rect = target.getBoundingClientRect();
            if (!rect || (rect.height < 60 && rect.width < 60)) {
                return;
            }
            var winW = window.innerWidth || 0;
            var winH = window.innerHeight || 0;
            var clampedLeft = Math.max(0, rect.left);
            var clampedTop = Math.max(0, rect.top);
            var clampedRight = Math.min(winW, rect.right);
            var clampedBottom = Math.min(winH, rect.bottom);
            boxLeft = clampedLeft;
            boxTop = clampedTop;
            boxW = Math.max(0, clampedRight - clampedLeft);
            boxH = Math.max(0, clampedBottom - clampedTop);
            if (boxW < 24 || boxH < 24) {
                return;
            }
            scrollTop = target.scrollTop || 0;
            scrollLeft = target.scrollLeft || 0;
            scrollH = target.scrollHeight || 0;
            scrollW = target.scrollWidth || 0;
            viewH = target.clientHeight || 0;
            viewW = target.clientWidth || 0;
            if (lastPosMap) {
                var prev = lastPosMap.get(target);
                if (prev) {
                    prevTop = prev.top;
                    prevLeft = prev.left;
                }
                lastPosMap.set(target, { top: scrollTop, left: scrollLeft });
            }
        }

        var canScrollV = scrollH > viewH + 2 && boxH > 20;
        var canScrollH = scrollW > viewW + 2 && boxW > 20;
        var movedV = Math.abs(scrollTop - prevTop) > 0.5;
        var movedH = Math.abs(scrollLeft - prevLeft) > 0.5;

        // If neither delta triggered (e.g. visualViewport pan or first event while already scrolled),
        // show the primary scrollable axis only when non-zero scroll happened.
        if (!movedV && !movedH) {
            if (canScrollV && scrollTop > 0.5) {
                movedV = true;
            } else if (canScrollH && scrollLeft > 0.5) {
                movedH = true;
            }
        }

        var thick = Math.max(2, 4 / scale);
        var pad = Math.max(2, 3 / scale);
        var minLen = Math.max(18, 36 / scale);

        if (canScrollV && movedV) {
            var trackTop = boxTop + pad;
            var trackLenV = Math.max(1, boxH - pad * 2);
            var maxScrollY = Math.max(1, scrollH - viewH);
            var ratioY = Math.max(0, Math.min(1, scrollTop / maxScrollY));
            var thumbLenV = Math.min(trackLenV, Math.max(minLen, (viewH / scrollH) * trackLenV));
            var thumbY = trackTop + ratioY * Math.max(0, trackLenV - thumbLenV);
            var thumbX = boxLeft + boxW - thick - pad;

            thumbV.style.width = thick.toFixed(2) + "px";
            thumbV.style.height = thumbLenV.toFixed(2) + "px";
            thumbV.style.transform = "translate3d(" + thumbX.toFixed(2) + "px," + thumbY.toFixed(2) + "px,0)";
            thumbV.classList.add("visible");

            if (vHideTimer !== null) {
                clearTimeout(vHideTimer);
            }
            vHideTimer = setTimeout(function () {
                vHideTimer = null;
                if (thumbV) {
                    thumbV.classList.remove("visible");
                }
            }, HIDE_DELAY_MS);
        }

        if (canScrollH && movedH) {
            var trackLeft = boxLeft + pad;
            var trackLenH = Math.max(1, boxW - pad * 2);
            var maxScrollX = Math.max(1, scrollW - viewW);
            var ratioX = Math.max(0, Math.min(1, scrollLeft / maxScrollX));
            var thumbLenH = Math.min(trackLenH, Math.max(minLen, (viewW / scrollW) * trackLenH));
            var thumbXH = trackLeft + ratioX * Math.max(0, trackLenH - thumbLenH);
            var thumbYH = boxTop + boxH - thick - pad;

            thumbH.style.width = thumbLenH.toFixed(2) + "px";
            thumbH.style.height = thick.toFixed(2) + "px";
            thumbH.style.transform = "translate3d(" + thumbXH.toFixed(2) + "px," + thumbYH.toFixed(2) + "px,0)";
            thumbH.classList.add("visible");

            if (hHideTimer !== null) {
                clearTimeout(hHideTimer);
            }
            hHideTimer = setTimeout(function () {
                hHideTimer = null;
                if (thumbH) {
                    thumbH.classList.remove("visible");
                }
            }, HIDE_DELAY_MS);
        }
    }

    function scheduleScrollUpdate(target) {
        if (isDesktopMode()) {
            return;
        }
        pendingTarget = target;
        if (pendingRaf) {
            return;
        }
        pendingRaf = requestAnimationFrame(function () {
            pendingRaf = 0;
            var t = pendingTarget;
            pendingTarget = null;
            updateIndicatorsForTarget(t);
        });
    }

    window.addEventListener("scroll", function (e) {
        if (isDesktopMode()) {
            return;
        }
        scheduleScrollUpdate(e ? e.target : document);
    }, { capture: true, passive: true });

    if (window.visualViewport) {
        window.visualViewport.addEventListener("scroll", function () {
            if (isDesktopMode()) {
                return;
            }
            scheduleScrollUpdate(document);
        }, { passive: true });
    }

    // Initialize baseline document scroll position without flashing indicator on load
    docLastTop = window.scrollY || 0;
    docLastLeft = window.scrollX || 0;
    applyScrollbarMode(isDesktopMode());
})();
