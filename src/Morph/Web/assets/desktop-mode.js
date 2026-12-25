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

// When Morph Browser is set to Desktop mode (UA without "Mobile" or "like Android"),
// modern websites (such as google.com/chrome, google docs, etc.) execute heuristics
// like "if (UA.includes('Linux') && maxTouchPoints > 0 && matchMedia('(pointer: coarse)').matches) -> Android".
// On Ubuntu Touch devices with touchscreens, this causes sites to misclassify Desktop Linux
// as Android and redirect to Google Play Store instead of serving desktop Linux content (.deb/.rpm).
//
// In Desktop mode, we:
// 1. Mask maxTouchPoints and coarse pointer so the browser presents as a true desktop Linux system.
// 2. Override window.matchMedia to prevent responsive mobile breakpoints (< 980px) from triggering.
// 3. Patch CSS media rules in stylesheets so responsive sites (e.g. OpenVK, VK, Wikipedia)
//    remain in their desktop layout even when zoomed in or on narrow screens.

(function() {
    try {
        if (window.location && window.location.protocol === "chrome-extension:") {
            return;
        }
        var ua = navigator.userAgent || "";
        var isMobile = ua.includes("Mobile") || ua.includes("like Android");
        var isDesktop = !isMobile;
        if (isDesktop) {
            try {
                Object.defineProperty(navigator, 'maxTouchPoints', {
                    get: function() { return 0; },
                    configurable: true
                });
            } catch(e) {}

            try {
                var origMatchMedia = window.matchMedia;
                if (origMatchMedia) {
                    window.matchMedia = function(q) {
                        if (q) {
                            if (q.indexOf('coarse') !== -1) {
                                return {
                                    matches: false,
                                    media: q,
                                    addListener: function(){},
                                    removeListener: function(){},
                                    addEventListener: function(){},
                                    removeEventListener: function(){}
                                };
                            }
                            if (q.indexOf('fine') !== -1) {
                                return {
                                    matches: true,
                                    media: q,
                                    addListener: function(){},
                                    removeListener: function(){},
                                    addEventListener: function(){},
                                    removeEventListener: function(){}
                                };
                            }
                            var maxM = q.match(/max-width:\s*([0-9]+)px/);
                            var minM = q.match(/min-width:\s*([0-9]+)px/);
                            if (maxM && parseInt(maxM[1], 10) < 980) {
                                if (!minM || parseInt(minM[1], 10) < parseInt(maxM[1], 10)) {
                                    return {
                                        matches: false,
                                        media: q,
                                        addListener: function(){},
                                        removeListener: function(){},
                                        addEventListener: function(){},
                                        removeEventListener: function(){}
                                    };
                                }
                            }
                            if (minM && parseInt(minM[1], 10) <= 980 && !maxM) {
                                return {
                                    matches: true,
                                    media: q,
                                    addListener: function(){},
                                    removeListener: function(){},
                                    addEventListener: function(){},
                                    removeEventListener: function(){}
                                };
                            }
                        }
                        return origMatchMedia.call(window, q);
                    };
                }
            } catch(e) {}

            function patchSheet(sheet) {
                if (!sheet) return;
                try {
                    var rules = sheet.cssRules || sheet.rules;
                    if (!rules) return;
                    for (var j = 0; j < rules.length; j++) {
                        var r = rules[j];
                        if (r.type === CSSRule.MEDIA_RULE && r.media) {
                            var txt = r.media.mediaText;
                            var maxM = txt.match(/max-width:\s*([0-9]+)px/);
                            var minM = txt.match(/min-width:\s*([0-9]+)px/);
                            if (maxM && parseInt(maxM[1], 10) < 980) {
                                if (!minM || parseInt(minM[1], 10) < parseInt(maxM[1], 10)) {
                                    r.media.mediaText = "not all";
                                    continue;
                                }
                            }
                            if (minM && parseInt(minM[1], 10) <= 980 && !maxM) {
                                r.media.mediaText = "all";
                                continue;
                            }
                        } else if (r.type === CSSRule.IMPORT_RULE && r.styleSheet) {
                            patchSheet(r.styleSheet);
                        }
                    }
                } catch(e) {}
            }

            function patchAllSheets() {
                try {
                    if (document.styleSheets) {
                        for (var i = 0; i < document.styleSheets.length; i++) {
                            patchSheet(document.styleSheets[i]);
                        }
                    }
                    var links = document.querySelectorAll('link[rel="stylesheet"]');
                    for (var l = 0; l < links.length; l++) {
                        var linkMedia = links[l].getAttribute('media');
                        if (linkMedia) {
                            var maxM = linkMedia.match(/max-width:\s*([0-9]+)px/);
                            var minM = linkMedia.match(/min-width:\s*([0-9]+)px/);
                            if (maxM && parseInt(maxM[1], 10) < 980) {
                                if (!minM || parseInt(minM[1], 10) < parseInt(maxM[1], 10)) {
                                    links[l].setAttribute('media', 'not all');
                                }
                            }
                        }
                    }
                } catch(e) {}
            }

            if (typeof window !== 'undefined') {
                window.addEventListener('DOMContentLoaded', patchAllSheets);
                window.addEventListener('load', patchAllSheets);
                setTimeout(patchAllSheets, 50);
                setTimeout(patchAllSheets, 200);
                setTimeout(patchAllSheets, 500);
                setTimeout(patchAllSheets, 1200);
                setTimeout(patchAllSheets, 2500);
            }

            try {
                var observer = new MutationObserver(function(mutations) {
                    var shouldPatch = false;
                    for (var i = 0; i < mutations.length; i++) {
                        var added = mutations[i].addedNodes;
                        for (var j = 0; j < added.length; j++) {
                            var node = added[j];
                            if (node.nodeType === 1) {
                                if (node.tagName === 'LINK' && node.rel === 'stylesheet') {
                                    node.addEventListener('load', patchAllSheets);
                                    shouldPatch = true;
                                } else if (node.tagName === 'STYLE') {
                                    shouldPatch = true;
                                }
                            }
                        }
                    }
                    if (shouldPatch) {
                        patchAllSheets();
                    }
                });

                function startObserving() {
                    if (document.documentElement) {
                        observer.observe(document.documentElement, { childList: true, subtree: true });
                    }
                }

                if (document.documentElement) {
                    startObserving();
                } else {
                    document.addEventListener('readystatechange', function onReady() {
                        if (document.documentElement) {
                            startObserving();
                            document.removeEventListener('readystatechange', onReady);
                        }
                    });
                }
            } catch(e) {}
        } else {
            // Mobile mode: ensure viewport and touchpad/touch gestures do not allow zooming out below scale 1.0,
            // preventing responsive sites from switching to desktop layout upon zoom-out.
            function enforceMobileViewport() {
                try {
                    var meta = document.querySelector('meta[name="viewport"]');
                    if (meta) {
                        var content = meta.getAttribute('content') || '';
                        if (!content.includes('minimum-scale')) {
                            meta.setAttribute('content', content + (content ? ', ' : '') + 'minimum-scale=1.0');
                        }
                    } else if (document.head) {
                        var newMeta = document.createElement('meta');
                        newMeta.name = 'viewport';
                        newMeta.content = 'width=device-width, initial-scale=1.0, minimum-scale=1.0';
                        document.head.appendChild(newMeta);
                    }
                } catch(e) {}
            }

            if (typeof window !== 'undefined') {
                window.addEventListener('DOMContentLoaded', enforceMobileViewport);
                window.addEventListener('load', enforceMobileViewport);
                setTimeout(enforceMobileViewport, 50);
                setTimeout(enforceMobileViewport, 200);
                setTimeout(enforceMobileViewport, 500);
            }

            try {
                var mobileObserver = new MutationObserver(function() {
                    enforceMobileViewport();
                });
                function startMobileObserver() {
                    if (document.head) {
                        mobileObserver.observe(document.head, { childList: true, attributes: true, subtree: true });
                    }
                }
                if (document.head) {
                    startMobileObserver();
                } else {
                    document.addEventListener('readystatechange', function onHeadReady() {
                        if (document.head) {
                            startMobileObserver();
                            document.removeEventListener('readystatechange', onHeadReady);
                        }
                    });
                }
            } catch(e) {}
        }
    } catch(e) {}
})();

