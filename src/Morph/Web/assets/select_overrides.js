/*
 * Pure Qt 6 HTML <select> dropdown override for Morph Browser.
 * Works in both offscreen morph-tab-host and local WebEngineView modes,
 * on desktop (anchored dropdown) and mobile (touch-friendly sheet),
 * including <optgroup>, disabled options, Shadow DOM, labels, and iframes.
 */
(function() {
    if (window.__morphSelectOverrideInstalled) {
        return;
    }
    if (window.location && window.location.protocol === "chrome-extension:") {
        return;
    }
    window.__morphSelectOverrideInstalled = true;

    var selectOpen = false;
    var armedSelect = null;

    function isPopupSelect(el) {
        if (!el || el.nodeType !== 1 || el.tagName !== "SELECT") {
            return false;
        }
        if (el.disabled || el.multiple) {
            return false;
        }
        // Inline scrollable listboxes (<select size="2+">) render in-page and should not open a popup
        var sizeAttr = el.getAttribute("size");
        var sizeVal = sizeAttr ? parseInt(sizeAttr, 10) : 0;
        if (!isNaN(sizeVal) && sizeVal > 1) {
            return false;
        }
        return true;
    }

    function findPopupSelectFromEvent(evt) {
        if (!evt) {
            return null;
        }
        var path = (typeof evt.composedPath === "function") ? evt.composedPath() : null;
        if (path && path.length > 0) {
            for (var i = 0; i < path.length; ++i) {
                var node = path[i];
                if (!node || node.nodeType !== 1) {
                    continue;
                }
                if (node.tagName === "SELECT") {
                    return isPopupSelect(node) ? node : null;
                }
                if (node.tagName === "LABEL" && node.control && isPopupSelect(node.control)) {
                    return node.control;
                }
            }
        }
        var cur = evt.target;
        while (cur && cur.nodeType === 1) {
            if (cur.tagName === "SELECT") {
                return isPopupSelect(cur) ? cur : null;
            }
            if (cur.tagName === "LABEL" && cur.control && isPopupSelect(cur.control)) {
                return cur.control;
            }
            cur = cur.parentElement;
        }
        return null;
    }

    function computeTopViewportRect(el) {
        try {
            var r = el.getBoundingClientRect();
            var x = r.left;
            var y = r.top;
            var w = r.width;
            var h = r.height;
            var win = window;
            var guard = 0;
            while (win && win !== win.top && guard < 10) {
                guard++;
                var frame = win.frameElement;
                if (!frame) {
                    break;
                }
                var fr = frame.getBoundingClientRect();
                var cs = win.parent.getComputedStyle(frame);
                var bl = cs ? (parseFloat(cs.borderLeftWidth) || 0) : 0;
                var bt = cs ? (parseFloat(cs.borderTopWidth) || 0) : 0;
                var pl = cs ? (parseFloat(cs.paddingLeft) || 0) : 0;
                var pt = cs ? (parseFloat(cs.paddingTop) || 0) : 0;
                x += fr.left + bl + pl;
                y += fr.top + bt + pt;
                win = win.parent;
            }
            return { x: Math.round(x), y: Math.round(y), w: Math.round(w), h: Math.round(h) };
        } catch (e) {
            return { x: 0, y: 0, w: 0, h: 0 };
        }
    }

    function collectSelectItems(select) {
        var items = [];
        var children = select.children;
        for (var i = 0; i < children.length; ++i) {
            var child = children[i];
            if (!child || child.nodeType !== 1) {
                continue;
            }
            if (child.hidden) {
                continue;
            }
            if (child.tagName === "OPTGROUP") {
                var groupDisabled = !!child.disabled;
                var groupLabel = (child.label || "").trim();
                if (groupLabel.length > 0) {
                    items.push({
                        kind: "group",
                        label: groupLabel,
                        disabled: groupDisabled
                    });
                }
                var opts = child.children;
                for (var j = 0; j < opts.length; ++j) {
                    var opt = opts[j];
                    if (opt && opt.tagName === "OPTION" && !opt.hidden) {
                        items.push({
                            kind: "option",
                            index: opt.index,
                            label: (opt.label || opt.textContent || "").trim(),
                            disabled: groupDisabled || !!opt.disabled,
                            indented: true
                        });
                    }
                }
            } else if (child.tagName === "OPTION") {
                items.push({
                    kind: "option",
                    index: child.index,
                    label: (child.label || child.textContent || "").trim(),
                    disabled: !!child.disabled,
                    indented: false
                });
            }
        }
        return items;
    }

    function openCustomSelect(select) {
        if (selectOpen || !isPopupSelect(select)) {
            return;
        }
        var items = collectSelectItems(select);
        if (items.length === 0) {
            return;
        }

        selectOpen = true;
        var payload = {
            selectedIndex: select.selectedIndex,
            rect: computeTopViewportRect(select),
            items: items
        };

        var result = null;
        try {
            result = window.prompt("XX-MORPH-SELECT-OVERRIDE-XX", JSON.stringify(payload));
        } catch (e) {
            result = null;
        } finally {
            selectOpen = false;
        }

        if (result !== null && result !== undefined && String(result).length > 0) {
            var idx = parseInt(String(result), 10);
            if (!isNaN(idx) && idx >= 0 && idx < select.options.length && !select.options[idx].disabled) {
                if (select.selectedIndex !== idx) {
                    try {
                        var desc = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "selectedIndex");
                        if (desc && typeof desc.set === "function") {
                            desc.set.call(select, idx);
                        } else {
                            select.selectedIndex = idx;
                        }
                    } catch (err) {
                        select.selectedIndex = idx;
                    }
                    try {
                        select.dispatchEvent(new Event("input", { bubbles: true, composed: true }));
                    } catch (e1) {}
                    try {
                        select.dispatchEvent(new Event("change", { bubbles: true }));
                    } catch (e2) {}
                }
            }
        }
    }

    document.addEventListener("mousedown", function(evt) {
        if (evt.defaultPrevented || evt.button !== 0) {
            return;
        }
        var select = findPopupSelectFromEvent(evt);
        if (!select) {
            armedSelect = null;
            return;
        }
        // Suppress Chromium's native offscreen/Wayland <select> popup
        evt.preventDefault();
        try {
            select.focus();
        } catch (e) {}
        armedSelect = select;
    }, false);

    document.addEventListener("click", function(evt) {
        if (evt.defaultPrevented || evt.button !== 0) {
            armedSelect = null;
            return;
        }
        var select = findPopupSelectFromEvent(evt);
        var target = (select && (!armedSelect || armedSelect === select)) ? select : null;
        armedSelect = null;
        if (!target) {
            return;
        }
        evt.preventDefault();
        // Defer past mouse release so Qt's popup overlay does not receive a stray release event
        setTimeout(function() {
            openCustomSelect(target);
        }, 0);
    }, false);

    window.addEventListener("mouseup", function() {
        if (armedSelect) {
            setTimeout(function() {
                armedSelect = null;
            }, 0);
        }
    }, true);

    document.addEventListener("keydown", function(evt) {
        if (evt.defaultPrevented) {
            return;
        }
        var select = findPopupSelectFromEvent(evt);
        if (!select && document.activeElement && isPopupSelect(document.activeElement)) {
            select = document.activeElement;
        }
        if (!select) {
            return;
        }
        var key = evt.key;
        var shouldOpen = (key === " " || key === "Spacebar" || key === "Enter" || key === "F4"
                          || (evt.altKey && (key === "ArrowDown" || key === "ArrowUp")));
        if (shouldOpen) {
            evt.preventDefault();
            setTimeout(function() {
                openCustomSelect(select);
            }, 0);
        }
    }, false);
})();
