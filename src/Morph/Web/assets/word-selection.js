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

// ==UserScript==
// @run-at document-start
// ==/UserScript==

// Narrow-window (mobile-style) text selection behavior for web content:
// Active ONLY in narrow windows (both Mobile and Desktop modes); wide windows
// always keep standard desktop text selection regardless of mode.
// 1. Suppress accidental text selection while dragging/swiping across text or
//    double-tapping/double-clicking in narrow windows.
// 2. Select the word under the cursor/finger on press-and-hold (long press),
//    while still allowing short clicks, double-tap page actions, and scrollbar dragging.



(function () {
    if (window.location && window.location.protocol === "chrome-extension:") {
        return;
    }
    if (window.__morphWordSelectionInstalled) {
        return;
    }

    window.__morphWordSelectionInstalled = true;
    window.__morphMouseTrackerInstalled = true;
    window.__morphMouseDown = false;
    window.__morphMouseTimer = null;

    function isMobileSelectionMode() {
        if (typeof window.__morphMobileSelection === "boolean") {
            return window.__morphMobileSelection;
        }
        try {
            if (window.top && window.top !== window &&
                typeof window.top.__morphMobileSelection === "boolean") {
                return window.top.__morphMobileSelection;
            }
        } catch (e) { }
        return false;
    }

    function isDesktopMode() {
        return !isMobileSelectionMode();
    }

    var LONG_PRESS_MS = 450;
    var MOVE_SLOP_PX = 8;
    var GLYPH_PAD_X = 8;
    var GLYPH_PAD_Y = 6;
    var WORD_CHAR_RE = /[\p{L}\p{N}_]/u;

    var state = {
        active: false,
        source: "",       // "mouse" | "touch"
        startX: 0,
        startY: 0,
        lastX: 0,
        lastY: 0,
        moved: false,
        longPressed: false,
        suppressClick: false,
        timerId: null,
        inputEl: null,
        isDragBlock: false,
        multiClickBlock: false,
        multiClickTimerId: null,
        pressSeq: 0,
        lastTouchEndMs: 0,
        lastTapTime: 0,
        lastTapX: 0,
        lastTapY: 0,
        startScrollX: 0,
        startScrollY: 0,
        scrollBaselines: null
    };

    var cachedSegmenter = null;
    var cachedLang = null;

    function getSegmenter() {
        var lang = (document.documentElement && document.documentElement.lang) ||
            navigator.language || "";
        if (cachedSegmenter && cachedLang === lang) {
            return cachedSegmenter;
        }
        if (typeof Intl !== "undefined" && typeof Intl.Segmenter === "function") {
            try {
                cachedSegmenter = new Intl.Segmenter(lang || undefined, { granularity: "word" });
                cachedLang = lang;
                return cachedSegmenter;
            } catch (e) { }
        }
        return null;
    }

    function findWordBounds(str, idx) {
        if (!str || idx < 0 || idx >= str.length) {
            return null;
        }
        var seg = getSegmenter();
        if (seg) {
            try {
                for (var s of seg.segment(str)) {
                    if (s.index <= idx && idx < s.index + s.segment.length) {
                        return s.isWordLike ? { start: s.index, end: s.index + s.segment.length } : null;
                    }
                }
            } catch (e) { }
        }
        if (!WORD_CHAR_RE.test(str[idx])) {
            return null;
        }
        var start = idx;
        while (start > 0 && WORD_CHAR_RE.test(str[start - 1])) {
            start--;
        }
        var end = idx + 1;
        while (end < str.length && WORD_CHAR_RE.test(str[end])) {
            end++;
        }
        return { start: start, end: end };
    }

    function isContentEditableTarget(node) {
        var el = (node && node.nodeType === 3) ? node.parentElement : node;
        return !!(el && el.nodeType === 1 && el.isContentEditable);
    }

    function isTextInput(el) {
        if (!el || el.nodeType !== 1) {
            return false;
        }
        if (el.tagName === "TEXTAREA") {
            return !el.disabled;
        }
        if (el.tagName === "INPUT") {
            if (el.disabled) {
                return false;
            }
            var t = (el.type || "text").toLowerCase();
            return t === "text" || t === "search" || t === "url" ||
                t === "email" || t === "tel" || t === "number";
        }
        return false;
    }

    function isNonSelectableControl(el) {
        var cur = el;
        while (cur && cur.nodeType === 1) {
            var tag = cur.tagName;
            if (tag === "BUTTON" || tag === "SELECT" || tag === "OPTION" ||
                tag === "VIDEO" || tag === "AUDIO" || tag === "CANVAS") {
                return true;
            }
            if (tag === "INPUT" && !isTextInput(cur)) {
                return true;
            }
            if (cur.getAttribute && cur.getAttribute("role") === "button") {
                return true;
            }
            try {
                var cs = window.getComputedStyle(cur);
                if (cs && (cs.userSelect === "none" || cs.webkitUserSelect === "none")) {
                    return true;
                }
            } catch (e) { }
            cur = cur.parentElement;
        }
        return false;
    }

    function isOnElementScrollbar(el, clientX, clientY) {
        if (!document.documentElement) {
            return false;
        }
        if (clientX >= document.documentElement.clientWidth ||
            clientY >= document.documentElement.clientHeight ||
            clientX < 0 || clientY < 0) {
            return true;
        }
        var cur = el;
        while (cur && cur.nodeType === 1 && cur !== document.documentElement) {
            try {
                if (cur.clientWidth > 0 && cur.clientHeight > 0 &&
                    (cur.scrollWidth > cur.clientWidth || cur.scrollHeight > cur.clientHeight)) {
                    var r = cur.getBoundingClientRect();
                    var vertBar = clientX >= r.left + cur.clientLeft + cur.clientWidth;
                    var horizBar = clientY >= r.top + cur.clientTop + cur.clientHeight;
                    if (vertBar || horizBar) {
                        return true;
                    }
                }
            } catch (e) { }
            cur = cur.parentElement;
        }
        return false;
    }

    function deepestElementFromPoint(x, y) {
        var el = document.elementFromPoint(x, y);
        while (el && el.shadowRoot && typeof el.shadowRoot.elementFromPoint === "function") {
            var inner = el.shadowRoot.elementFromPoint(x, y);
            if (!inner || inner === el) {
                break;
            }
            el = inner;
        }
        return el;
    }

    function pointNearRect(x, y, r, padX, padY) {
        return r && r.width > 0 && r.height > 0 &&
            x >= r.left - padX && x <= r.right + padX &&
            y >= r.top - padY && y <= r.bottom + padY;
    }

    function findFirstTextNode(el) {
        if (!el) {
            return null;
        }
        var walker = document.createTreeWalker(el, NodeFilter.SHOW_TEXT, null, false);
        return walker.nextNode();
    }

    var NON_TEXT_INLINE_TAGS = {
        BR: 1, HR: 1, WBR: 1, IMG: 1, SVG: 1, OBJECT: 1, EMBED: 1,
        INPUT: 1, TEXTAREA: 1, SELECT: 1, BUTTON: 1, VIDEO: 1, AUDIO: 1,
        CANVAS: 1, IFRAME: 1
    };

    function isInlineElement(el) {
        if (!el || el.nodeType !== 1 || NON_TEXT_INLINE_TAGS[el.tagName]) {
            return false;
        }
        try {
            var cs = window.getComputedStyle(el);
            return (cs.display === "inline" || cs.display === "contents") &&
                cs.visibility !== "hidden";
        } catch (e) {
            return false;
        }
    }

    function findBlockContainer(node) {
        var cur = node.nodeType === 1 ? node : node.parentElement;
        while (cur && cur.parentElement && isInlineElement(cur)) {
            cur = cur.parentElement;
        }
        return cur || document.body || document.documentElement;
    }

    function edgeTextInInline(root, forward) {
        for (var c = forward ? root.firstChild : root.lastChild; c; c = forward ? c.nextSibling : c.previousSibling) {
            if (c.nodeType === 3) {
                return c;
            }
            if (c.nodeType === 1) {
                if (!isInlineElement(c)) {
                    return null;
                }
                var nested = edgeTextInInline(c, forward);
                if (nested !== undefined) {
                    return nested;
                }
            }
        }
        return undefined;
    }

    function adjacentInlineTextNode(node, block, forward) {
        var cur = node;
        while (cur && cur !== block) {
            var sib = forward ? cur.nextSibling : cur.previousSibling;
            while (sib) {
                if (sib.nodeType === 3) {
                    return sib;
                }
                if (sib.nodeType === 1) {
                    if (!isInlineElement(sib)) {
                        return null;
                    }
                    var found = edgeTextInInline(sib, forward);
                    if (found !== undefined) {
                        return found;
                    }
                }
                sib = forward ? sib.nextSibling : sib.previousSibling;
            }
            cur = cur.parentNode;
            if (!cur || cur === block || !isInlineElement(cur)) {
                return null;
            }
        }
        return null;
    }

    function extendWordAcrossInlineSiblings(node, startOff, endOff) {
        var rangeStartNode = node;
        var rangeStartOff = startOff;
        var rangeEndNode = node;
        var rangeEndOff = endOff;

        var block = findBlockContainer(node);
        if (!block) {
            return { startNode: rangeStartNode, startOff: rangeStartOff, endNode: rangeEndNode, endOff: rangeEndOff };
        }

        if (startOff === 0) {
            var prev = adjacentInlineTextNode(node, block, false);
            while (prev) {
                var pStr = prev.nodeValue || "";
                if (!pStr.length) {
                    prev = adjacentInlineTextNode(prev, block, false);
                    continue;
                }
                if (WORD_CHAR_RE.test(pStr[pStr.length - 1])) {
                    var pBounds = findWordBounds(pStr, pStr.length - 1);
                    if (pBounds) {
                        rangeStartNode = prev;
                        rangeStartOff = pBounds.start;
                        if (pBounds.start === 0) {
                            prev = adjacentInlineTextNode(prev, block, false);
                            continue;
                        }
                    }
                }
                break;
            }
        }

        var strLen = (node.nodeValue || "").length;
        if (endOff === strLen) {
            var next = adjacentInlineTextNode(node, block, true);
            while (next) {
                var nStr = next.nodeValue || "";
                if (!nStr.length) {
                    next = adjacentInlineTextNode(next, block, true);
                    continue;
                }
                if (WORD_CHAR_RE.test(nStr[0])) {
                    var nBounds = findWordBounds(nStr, 0);
                    if (nBounds) {
                        rangeEndNode = next;
                        rangeEndOff = nBounds.end;
                        if (nBounds.end === nStr.length) {
                            next = adjacentInlineTextNode(next, block, true);
                            continue;
                        }
                    }
                }
                break;
            }
        }

        return {
            startNode: rangeStartNode,
            startOff: rangeStartOff,
            endNode: rangeEndNode,
            endOff: rangeEndOff
        };
    }

    function isNearSingleLineInputText(inputEl, clientX) {
        if (!inputEl || inputEl.tagName !== "INPUT") {
            return true;
        }
        try {
            var val = inputEl.value || "";
            var cs = window.getComputedStyle(inputEl);
            var r = inputEl.getBoundingClientRect();
            var padLeft = parseFloat(cs.paddingLeft) || 0;
            var borderLeft = parseFloat(cs.borderLeftWidth) || 0;
            var canvas = isNearSingleLineInputText._canvas || (isNearSingleLineInputText._canvas = document.createElement("canvas"));
            var ctx = canvas.getContext("2d");
            if (!ctx) {
                return true;
            }
            ctx.font = cs.font || ((cs.fontWeight || "normal") + " " + (cs.fontSize || "16px") + " " + (cs.fontFamily || "sans-serif"));
            var textWidth = ctx.measureText(val).width;
            var textRight = r.left + borderLeft + padLeft - (inputEl.scrollLeft || 0) + textWidth;
            return clientX <= textRight + 14;
        } catch (e) {
            return true;
        }
    }

    function selectWordAtPoint(x, y) {
        var topEl = deepestElementFromPoint(x, y);
        if (!topEl) {
            return false;
        }
        if (isOnElementScrollbar(topEl, x, y) || isNonSelectableControl(topEl)) {
            return false;
        }

        if (isTextInput(topEl)) {
            try {
                var val = topEl.value || "";
                if (!val.length || !isNearSingleLineInputText(topEl, x)) {
                    return false;
                }
                var pos = typeof topEl.selectionStart === "number" ? topEl.selectionStart : 0;
                var wb = findWordBounds(val, pos) || (pos > 0 ? findWordBounds(val, pos - 1) : null);
                if (!wb) {
                    return false;
                }
                topEl.focus();
                topEl.setSelectionRange(wb.start, wb.end);
                return true;
            } catch (e) {
                return false;
            }
        }

        var node = null;
        var off = 0;
        if (document.caretRangeFromPoint) {
            var caretRange = document.caretRangeFromPoint(x, y);
            if (caretRange) {
                node = caretRange.startContainer;
                off = caretRange.startOffset;
            }
        } else if (document.caretPositionFromPoint) {
            var caretPos = document.caretPositionFromPoint(x, y);
            if (caretPos) {
                node = caretPos.offsetNode;
                off = caretPos.offset;
            }
        }
        if (!node) {
            return false;
        }

        if (node.nodeType === 1) {
            var childAfter = node.childNodes[off] || null;
            var childBefore = off > 0 ? node.childNodes[off - 1] : null;
            var cand = childAfter || childBefore;
            if (cand && cand.nodeType === 1) {
                cand = findFirstTextNode(cand);
            }
            if (!cand || cand.nodeType !== 3) {
                return false;
            }
            off = (cand === childBefore) ? (cand.nodeValue || "").length : 0;
            node = cand;
        }
        if (node.nodeType !== 3) {
            return false;
        }

        var str = node.nodeValue || "";
        if (!str.length) {
            return false;
        }

        var candidates = [];
        if (off < str.length) {
            candidates.push(off);
        }
        if (off > 0) {
            candidates.push(off - 1);
        }

        var chosenWb = null;
        for (var i = 0; i < candidates.length; i++) {
            var c = candidates[i];
            var wbText = findWordBounds(str, c);
            if (!wbText) {
                continue;
            }
            var charRange = document.createRange();
            charRange.setStart(node, c);
            charRange.setEnd(node, Math.min(str.length, c + 1));
            var charRect = charRange.getBoundingClientRect();
            if (pointNearRect(x, y, charRect, GLYPH_PAD_X, GLYPH_PAD_Y)) {
                chosenWb = wbText;
                break;
            }
        }
        if (!chosenWb) {
            return false;
        }

        var full = extendWordAcrossInlineSiblings(node, chosenWb.start, chosenWb.end);
        var sel = window.getSelection();
        if (!sel) {
            return false;
        }
        var range = document.createRange();
        range.setStart(full.startNode, full.startOff);
        range.setEnd(full.endNode, full.endOff);
        sel.removeAllRanges();
        sel.addRange(range);
        return !sel.isCollapsed;
    }

    function clearPressTimer() {
        if (state.timerId !== null) {
            clearTimeout(state.timerId);
            state.timerId = null;
        }
    }

    function resetMouseDownFlag() {
        window.__morphMouseDown = false;
        if (window.__morphMouseTimer) {
            clearTimeout(window.__morphMouseTimer);
            window.__morphMouseTimer = null;
        }
    }

    function setMouseDownFlagWithTimeout(ms) {
        window.__morphMouseDown = true;
        if (window.__morphMouseTimer) {
            clearTimeout(window.__morphMouseTimer);
        }
        window.__morphMouseTimer = setTimeout(resetMouseDownFlag, ms);
    }

    function collapseInputSelectionIfBlocked(targetEl) {
        var el = targetEl || state.inputEl;
        if (!state.isDragBlock || !el || state.longPressed) {
            return;
        }
        try {
            if (typeof el.selectionStart === "number" &&
                typeof el.selectionEnd === "number" &&
                el.selectionEnd > el.selectionStart) {
                var pos = (el.selectionDirection === "backward") ? el.selectionStart : el.selectionEnd;
                el.setSelectionRange(pos, pos);
            }
        } catch (e) { }
    }

    function clearExistingSelectionOnTap(target) {
        if (isTextInput(target)) {
            try {
                if (typeof target.selectionStart === "number" &&
                    typeof target.selectionEnd === "number" &&
                    target.selectionEnd > target.selectionStart) {
                    var pos = target.selectionStart;
                    target.setSelectionRange(pos, pos);
                }
            } catch (e) { }
            return;
        }
        try {
            var activeEl = document.activeElement;
            if (isTextInput(activeEl) &&
                typeof activeEl.selectionStart === "number" &&
                typeof activeEl.selectionEnd === "number" &&
                activeEl.selectionEnd > activeEl.selectionStart) {
                var aPos = activeEl.selectionEnd;
                activeEl.setSelectionRange(aPos, aPos);
            }
            var sel = window.getSelection();
            if (sel && !sel.isCollapsed) {
                sel.removeAllRanges();
            }
        } catch (e) { }
    }

    function captureScrollBaselines(deepEl) {
        state.startScrollX = window.scrollX || window.pageXOffset || 0;
        state.startScrollY = window.scrollY || window.pageYOffset || 0;
        var list = [];
        var cur = deepEl;
        while (cur && cur.nodeType === 1 && cur !== document.documentElement) {
            if (!isTextInput(cur) && (cur.scrollHeight > cur.clientHeight || cur.scrollWidth > cur.clientWidth)) {
                list.push({ el: cur, left: cur.scrollLeft, top: cur.scrollTop });
            }
            cur = cur.parentElement;
        }
        state.scrollBaselines = list;
    }

    function clearMultiClickTimer() {
        if (state.multiClickTimerId !== null) {
            clearTimeout(state.multiClickTimerId);
            state.multiClickTimerId = null;
        }
    }

    function armMultiClickBlock(targetEl) {
        clearMultiClickTimer();
        state.multiClickBlock = true;
        if (isTextInput(targetEl)) {
            state.inputEl = targetEl;
        }
        state.multiClickTimerId = setTimeout(function () {
            state.multiClickTimerId = null;
            state.multiClickBlock = false;
        }, 450);
    }

    function collapseMultiClickSelection(targetEl) {
        if (isDesktopMode() || state.longPressed) {
            return;
        }
        var candidates = [targetEl, state.inputEl, document.activeElement];
        for (var i = 0; i < candidates.length; i++) {
            var el = candidates[i];
            if (isTextInput(el)) {
                try {
                    if (typeof el.selectionStart === "number" &&
                        typeof el.selectionEnd === "number" &&
                        el.selectionEnd > el.selectionStart) {
                        var pos = (el.selectionDirection === "backward") ? el.selectionStart : el.selectionEnd;
                        el.setSelectionRange(pos, pos);
                    }
                } catch (e) { }
            }
        }
        try {
            var sel = window.getSelection();
            if (sel && !sel.isCollapsed) {
                var inEditable = isContentEditableTarget(sel.anchorNode) || isContentEditableTarget(sel.focusNode);
                if (inEditable) {
                    sel.collapseToEnd();
                } else {
                    sel.removeAllRanges();
                }
            }
        } catch (e) { }
    }

    function scheduleMultiClickCollapse(targetEl, seq) {
        collapseMultiClickSelection(targetEl);
        if (typeof queueMicrotask === "function") {
            queueMicrotask(function () {
                if (state.pressSeq === seq && state.multiClickBlock && !state.longPressed) {
                    collapseMultiClickSelection(targetEl);
                }
            });
        }
        setTimeout(function () {
            if (state.pressSeq === seq && state.multiClickBlock && !state.longPressed) {
                collapseMultiClickSelection(targetEl);
            }
        }, 0);
        setTimeout(function () {
            if (state.pressSeq === seq && state.multiClickBlock && !state.longPressed) {
                collapseMultiClickSelection(targetEl);
            }
        }, 40);
    }

    function scheduleLongPress() {
        clearPressTimer();
        if (isDesktopMode()) {
            return;
        }
        state.timerId = setTimeout(function () {
            state.timerId = null;
            if (isDesktopMode() || !state.active || state.moved) {
                return;
            }
            clearMultiClickTimer();
            state.multiClickBlock = false;
            if (selectWordAtPoint(state.lastX, state.lastY)) {
                state.longPressed = true;
                state.suppressClick = true;
                resetMouseDownFlag();
            }
        }, LONG_PRESS_MS);
    }

    function resetStateForDesktopMode() {
        clearPressTimer();
        clearMultiClickTimer();
        state.active = false;
        state.isDragBlock = false;
        state.multiClickBlock = false;
        state.longPressed = false;
        state.suppressClick = false;
        state.inputEl = null;
        resetMouseDownFlag();
    }

    window.__morphSetMobileSelection = function (enabled) {
        var flag = !!enabled;
        window.__morphMobileSelection = flag;
        if (!flag) {
            resetStateForDesktopMode();
        }
        try {
            var frames = window.frames;
            for (var i = 0; frames && i < frames.length; ++i) {
                try {
                    if (frames[i] && typeof frames[i].__morphSetMobileSelection === "function") {
                        frames[i].__morphSetMobileSelection(flag);
                    } else if (frames[i]) {
                        frames[i].__morphMobileSelection = flag;
                    }
                } catch (fe) { }
            }
        } catch (e) { }
    };

    // Recovery for rich-text editors (e.g. Google Keep) that render a focusable
    // host with explicit contenteditable="false" and flip it to "true" in a
    // focus listener attached after async JS hydration. Clicking the host before
    // hydration leaves it as document.activeElement with contenteditable="false";
    // later clicks (or programmatic .focus()) do not emit a new focus event, so
    // the field stays non-editable and double-clicks highlight its empty <br>.
    var earlyDisabledCeEl = null;
    var earlyDisabledCeTimer = null;

    function findFocusableDisabledCeHost(node) {
        var cur = (node && node.nodeType === 3) ? node.parentElement : node;
        while (cur && cur.nodeType === 1) {
            if (cur.isContentEditable) {
                return null;
            }
            if (cur.getAttribute && cur.getAttribute("contenteditable") === "false" &&
                typeof cur.tabIndex === "number" && cur.tabIndex >= 0) {
                if (cur.parentElement && cur.parentElement.isContentEditable) {
                    return null;
                }
                return cur;
            }
            cur = cur.parentElement;
        }
        return null;
    }

    function clearEmptyDisabledCeSelection(ceHost) {
        try {
            if (!ceHost || !ceHost.isConnected || ceHost.getAttribute("contenteditable") !== "false") {
                return;
            }
            if ((ceHost.textContent || "").trim().length > 0) {
                return;
            }
            var sel = window.getSelection();
            if (sel && !sel.isCollapsed && (sel.toString() || "").trim().length === 0) {
                if ((sel.anchorNode && ceHost.contains(sel.anchorNode)) ||
                    (sel.focusNode && ceHost.contains(sel.focusNode))) {
                    sel.removeAllRanges();
                }
            }
        } catch (e) { }
    }

    function retryEarlyDisabledCeFocus() {
        var el = earlyDisabledCeEl;
        if (!el || !el.isConnected) {
            earlyDisabledCeEl = null;
            return;
        }
        if (el.getAttribute("contenteditable") !== "false") {
            earlyDisabledCeEl = null;
            return;
        }
        if (document.activeElement === el) {
            clearEmptyDisabledCeSelection(el);
            try {
                el.blur();
                el.focus();
            } catch (e) { }
            if (el.getAttribute("contenteditable") !== "false") {
                earlyDisabledCeEl = null;
            }
        }
    }

    function scheduleEarlyDisabledCeRetry(ceHost) {
        earlyDisabledCeEl = ceHost;
        if (earlyDisabledCeTimer !== null) {
            clearTimeout(earlyDisabledCeTimer);
            earlyDisabledCeTimer = null;
        }
        var postCompleteRetries = 0;
        var totalAttempts = 0;
        function step() {
            earlyDisabledCeTimer = null;
            if (!earlyDisabledCeEl || !earlyDisabledCeEl.isConnected ||
                document.activeElement !== earlyDisabledCeEl ||
                earlyDisabledCeEl.getAttribute("contenteditable") !== "false") {
                earlyDisabledCeEl = null;
                return;
            }
            retryEarlyDisabledCeFocus();
            totalAttempts++;
            if (document.readyState === "complete") {
                postCompleteRetries++;
            }
            if (earlyDisabledCeEl && totalAttempts < 40 && postCompleteRetries < 3) {
                earlyDisabledCeTimer = setTimeout(step, 350);
            } else {
                earlyDisabledCeEl = null;
            }
        }
        earlyDisabledCeTimer = setTimeout(step, 350);
    }

    window.addEventListener("load", function () {
        if (earlyDisabledCeEl) {
            retryEarlyDisabledCeFocus();
            setTimeout(retryEarlyDisabledCeFocus, 350);
        }
    }, false);

    window.addEventListener("mousedown", function (e) {
        if (e.button === 0) {
            var disabledCeHost = findFocusableDisabledCeHost(e.target);
            if (disabledCeHost) {
                clearEmptyDisabledCeSelection(disabledCeHost);
                var isEmptyHost = (disabledCeHost.textContent || "").trim().length === 0;
                if (document.activeElement === disabledCeHost && (isEmptyHost || (e.detail || 1) === 1)) {
                    try { disabledCeHost.blur(); } catch (err) { }
                }
                if (document.readyState !== "complete") {
                    scheduleEarlyDisabledCeRetry(disabledCeHost);
                }
            }
        }
        if (isDesktopMode()) {
            resetStateForDesktopMode();
            return;
        }
        clearPressTimer();
        if (e.button !== 0) {
            return;
        }

        var detail = e.detail || 1;
        var deepEl = deepestElementFromPoint(e.clientX, e.clientY) || e.target;

        // Ignore synthetic single-click mouse events shortly after touch interaction,
        // but still suppress selection on double-click/multi-click events (detail >= 2).
        if (Date.now() - state.lastTouchEndMs < 600 && detail < 2) {
            return;
        }

        state.suppressClick = false;
        state.pressSeq++;
        if (isOnElementScrollbar(deepEl, e.clientX, e.clientY) || e.shiftKey) {
            state.active = false;
            state.isDragBlock = false;
            state.longPressed = false;
            state.inputEl = null;
            return;
        }

        var now = Date.now();
        var isRapidDouble = (detail >= 2) ||
            (now - state.lastTapTime < 500 &&
             Math.hypot(e.clientX - state.lastTapX, e.clientY - state.lastTapY) < 40);
        state.lastTapTime = now;
        state.lastTapX = e.clientX;
        state.lastTapY = e.clientY;

        clearExistingSelectionOnTap(deepEl);

        if (isRapidDouble) {
            state.active = true;
            state.source = "mouse";
            state.startX = e.clientX;
            state.startY = e.clientY;
            state.lastX = e.clientX;
            state.lastY = e.clientY;
            state.moved = false;
            state.longPressed = false;
            state.isDragBlock = true;
            state.inputEl = isTextInput(deepEl) ? deepEl : null;
            armMultiClickBlock(deepEl);
            scheduleMultiClickCollapse(deepEl, state.pressSeq);
            captureScrollBaselines(deepEl);
            scheduleLongPress();
            return;
        }

        clearMultiClickTimer();
        state.multiClickBlock = false;
        state.active = true;
        state.source = "mouse";
        state.startX = e.clientX;
        state.startY = e.clientY;
        state.lastX = e.clientX;
        state.lastY = e.clientY;
        state.moved = false;
        state.longPressed = false;
        state.isDragBlock = !isContentEditableTarget(deepEl);
        state.inputEl = isTextInput(deepEl) ? deepEl : null;
        captureScrollBaselines(deepEl);

        scheduleLongPress();
    }, true);

    window.addEventListener("mousemove", function (e) {
        if (isDesktopMode()) {
            if (state.active || state.isDragBlock || window.__morphMouseDown) {
                resetStateForDesktopMode();
            }
            return;
        }
        if (e.buttons === 0) {
            if (state.active && state.source === "mouse") {
                clearPressTimer();
                state.active = false;
                state.isDragBlock = false;
                state.inputEl = null;
            }
            resetMouseDownFlag();
            return;
        }
        if (window.__morphMouseDown) {
            setMouseDownFlagWithTimeout(300);
        }
        if (!state.active || state.source !== "mouse") {
            return;
        }

        state.lastX = e.clientX;
        state.lastY = e.clientY;

        if (!state.longPressed) {
            collapseInputSelectionIfBlocked();
            if (!state.moved && Math.hypot(e.clientX - state.startX, e.clientY - state.startY) > MOVE_SLOP_PX) {
                state.moved = true;
                clearPressTimer();
            }
        }
    }, true);

    window.addEventListener("mouseup", function (e) {
        if (isDesktopMode()) {
            resetStateForDesktopMode();
            return;
        }
        if (e.button !== 0 || state.source !== "mouse") {
            if (e.button === 0) {
                resetMouseDownFlag();
            }
            return;
        }
        clearPressTimer();
        var seq = state.pressSeq;
        var blockedInput = (state.isDragBlock && !state.longPressed) ? state.inputEl : null;
        collapseInputSelectionIfBlocked(blockedInput);
        if (state.multiClickBlock && !state.longPressed) {
            collapseMultiClickSelection(blockedInput);
        }
        state.active = false;
        resetMouseDownFlag();
        if (blockedInput && typeof queueMicrotask === "function") {
            queueMicrotask(function () {
                if (state.pressSeq === seq) {
                    collapseInputSelectionIfBlocked(blockedInput);
                }
            });
        }
        setTimeout(function () {
            if (state.pressSeq === seq) {
                collapseInputSelectionIfBlocked(blockedInput);
                state.isDragBlock = false;
                state.inputEl = null;
                state.suppressClick = false;
            }
        }, 0);
    }, true);

    window.addEventListener("touchstart", function (e) {
        if (isDesktopMode()) {
            resetStateForDesktopMode();
            return;
        }
        if (!e.touches || e.touches.length !== 1) {
            clearPressTimer();
            state.active = false;
            return;
        }
        var t = e.touches[0];
        var deepEl = deepestElementFromPoint(t.clientX, t.clientY) || e.target;
        var now = Date.now();
        var isDoubleTap = (now - state.lastTapTime < 500 &&
            Math.hypot(t.clientX - state.lastTapX, t.clientY - state.lastTapY) < 40);
        state.lastTapTime = now;
        state.lastTapX = t.clientX;
        state.lastTapY = t.clientY;
        state.suppressClick = false;
        state.pressSeq++;
        state.active = true;
        state.source = "touch";
        state.startX = t.clientX;
        state.startY = t.clientY;
        state.lastX = t.clientX;
        state.lastY = t.clientY;
        state.moved = false;
        state.longPressed = false;
        state.isDragBlock = isDoubleTap;
        state.inputEl = isTextInput(deepEl) ? deepEl : null;
        if (isDoubleTap) {
            armMultiClickBlock(deepEl);
            scheduleMultiClickCollapse(deepEl, state.pressSeq);
        } else {
            clearMultiClickTimer();
            state.multiClickBlock = false;
        }
        captureScrollBaselines(deepEl);

        scheduleLongPress();
    }, { capture: true, passive: true });

    window.addEventListener("touchmove", function (e) {
        if (!state.active || state.source !== "touch") {
            return;
        }
        if (!e.touches || e.touches.length !== 1) {
            state.moved = true;
            clearPressTimer();
            return;
        }
        var t = e.touches[0];
        state.lastX = t.clientX;
        state.lastY = t.clientY;
        if (!state.moved && Math.hypot(t.clientX - state.startX, t.clientY - state.startY) > MOVE_SLOP_PX) {
            state.moved = true;
            clearPressTimer();
        }
    }, { capture: true, passive: true });

    function endTouch() {
        state.lastTouchEndMs = Date.now();
        clearPressTimer();
        if (state.source === "touch") {
            var seq = state.pressSeq;
            state.active = false;
            state.inputEl = null;
            setTimeout(function () {
                if (state.pressSeq === seq) {
                    state.suppressClick = false;
                }
            }, 400);
        }
    }

    window.addEventListener("touchend", endTouch, { capture: true, passive: true });
    window.addEventListener("touchcancel", endTouch, { capture: true, passive: true });

    window.addEventListener("scroll", function (e) {
        if (!state.active || state.longPressed) {
            return;
        }
        var tgt = e ? e.target : null;
        if (tgt && isTextInput(tgt)) {
            return;
        }
        var scrolled = false;
        if (!tgt || tgt === document || tgt === document.documentElement || tgt === document.body || tgt === window) {
            var curX = window.scrollX || window.pageXOffset || 0;
            var curY = window.scrollY || window.pageYOffset || 0;
            if (Math.abs(curX - state.startScrollX) > 2 || Math.abs(curY - state.startScrollY) > 2) {
                scrolled = true;
            }
        } else if (state.scrollBaselines) {
            for (var i = 0; i < state.scrollBaselines.length; i++) {
                var b = state.scrollBaselines[i];
                if (b.el === tgt) {
                    if (Math.abs(tgt.scrollLeft - b.left) > 2 || Math.abs(tgt.scrollTop - b.top) > 2) {
                        scrolled = true;
                    }
                    break;
                }
            }
        }
        if (scrolled) {
            state.moved = true;
            clearPressTimer();
        }
    }, { capture: true, passive: true });

    window.addEventListener("blur", function (e) {
        if (e.target !== window) {
            return;
        }
        clearPressTimer();
        state.active = false;
        state.isDragBlock = false;
        state.inputEl = null;
        resetMouseDownFlag();
    }, false);

    window.addEventListener("contextmenu", function () {
        clearPressTimer();
        state.active = false;
        state.isDragBlock = false;
        state.inputEl = null;
        resetMouseDownFlag();
    }, true);

    window.addEventListener("dblclick", function (e) {
        if (isDesktopMode() || state.longPressed) {
            return;
        }
        var deepEl = deepestElementFromPoint(e.clientX, e.clientY) || e.target;
        armMultiClickBlock(deepEl);
        scheduleMultiClickCollapse(deepEl, state.pressSeq);
    }, true);

    document.addEventListener("selectionchange", function () {
        var ae = document.activeElement;
        if (ae && ae.getAttribute && ae.getAttribute("contenteditable") === "false" &&
            typeof ae.tabIndex === "number" && ae.tabIndex >= 0) {
            clearEmptyDisabledCeSelection(ae);
        }
        if (isDesktopMode()) {
            return;
        }
        if (state.multiClickBlock && !state.longPressed) {
            collapseMultiClickSelection(state.inputEl);
            return;
        }
        collapseInputSelectionIfBlocked();
    }, true);

    document.addEventListener("selectstart", function (e) {
        if (isDesktopMode()) {
            return;
        }
        if (state.multiClickBlock || (state.isDragBlock && !isContentEditableTarget(e.target))) {
            e.preventDefault();
        }
    }, true);

    window.addEventListener("dragstart", function (e) {
        if (isDesktopMode()) {
            return;
        }
        if (state.longPressed) {
            e.preventDefault();
        }
    }, true);

    window.addEventListener("click", function (e) {
        if (isDesktopMode()) {
            state.suppressClick = false;
            return;
        }
        if (state.suppressClick) {
            state.suppressClick = false;
            e.preventDefault();
            e.stopPropagation();
            e.stopImmediatePropagation();
        }
    }, true);
})();
