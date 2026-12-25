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

.pragma library

var editableSelectionHelperJs =
    "if (!window.__morphEditableSel || window.__morphEditableSel.v !== 1) {" +
    "  window.__morphEditableSel = (function() {" +
    "    var MIRROR_ID = '__morph_input_mirror';" +
    "    var mirrorDocs = [];" +
    "    function removeMirror(doc) {" +
    "      if (!doc) return;" +
    "      try {" +
    "        var old = doc.getElementById(MIRROR_ID);" +
    "        if (old && old.parentNode) old.parentNode.removeChild(old);" +
    "      } catch (e) {}" +
    "    }" +
    "    function clearAllMirrors(exceptDoc) {" +
    "      if (exceptDoc !== document) removeMirror(document);" +
    "      var keep = [];" +
    "      for (var i = 0; i < mirrorDocs.length; i++) {" +
    "        var d = mirrorDocs[i];" +
    "        if (!d) continue;" +
    "        if (d === exceptDoc) { if (keep.indexOf(d) < 0) keep.push(d); continue; }" +
    "        removeMirror(d);" +
    "      }" +
    "      mirrorDocs = keep;" +
    "    }" +
    "    function trackMirrorDoc(doc) {" +
    "      if (doc && mirrorDocs.indexOf(doc) < 0) mirrorDocs.push(doc);" +
    "    }" +
    "    function getActiveEditable() {" +
    "      var curDoc = document, el = curDoc.activeElement, offX = 0, offY = 0;" +
    "      for (var d = 0; d < 8 && el; d++) {" +
    "        if (el.shadowRoot && el.shadowRoot.activeElement) {" +
    "          el = el.shadowRoot.activeElement;" +
    "          continue;" +
    "        }" +
    "        if (el.tagName === 'IFRAME') {" +
    "          try {" +
    "            var fDoc = el.contentDocument;" +
    "            if (fDoc && fDoc.activeElement) {" +
    "              var fr = el.getBoundingClientRect();" +
    "              var fCs = curDoc.defaultView.getComputedStyle(el);" +
    "              offX += fr.left + (parseFloat(fCs.borderLeftWidth) || 0) + (parseFloat(fCs.paddingLeft) || 0);" +
    "              offY += fr.top + (parseFloat(fCs.borderTopWidth) || 0) + (parseFloat(fCs.paddingTop) || 0);" +
    "              curDoc = fDoc;" +
    "              el = fDoc.activeElement;" +
    "              continue;" +
    "            }" +
    "          } catch (e) {}" +
    "        }" +
    "        break;" +
    "      }" +
    "      if (!el || (el.tagName !== 'INPUT' && el.tagName !== 'TEXTAREA')) return null;" +
    "      var sStart = null, sEnd = null;" +
    "      try { sStart = el.selectionStart; sEnd = el.selectionEnd; } catch (e) {}" +
    "      if (typeof sStart !== 'number' || typeof sEnd !== 'number') return null;" +
    "      return { doc: curDoc, el: el, offX: offX, offY: offY, sStart: sStart, sEnd: sEnd };" +
    "    }" +
    "    function prepareMirror(info) {" +
    "      var doc = info.doc, el = info.el, win = doc.defaultView || window;" +
    "      clearAllMirrors(doc);" +
    "      trackMirrorDoc(doc);" +
    "      var elRect = el.getBoundingClientRect();" +
    "      var cs = win.getComputedStyle(el);" +
    "      var isTA = (el.tagName === 'TEXTAREA');" +
    "      var bTop = parseFloat(cs.borderTopWidth) || 0, bRight = parseFloat(cs.borderRightWidth) || 0;" +
    "      var bBottom = parseFloat(cs.borderBottomWidth) || 0, bLeft = parseFloat(cs.borderLeftWidth) || 0;" +
    "      var pTop = parseFloat(cs.paddingTop) || 0, pRight = parseFloat(cs.paddingRight) || 0;" +
    "      var pBottom = parseFloat(cs.paddingBottom) || 0, pLeft = parseFloat(cs.paddingLeft) || 0;" +
    "      var mirror = doc.getElementById(MIRROR_ID);" +
    "      if (!mirror) {" +
    "        mirror = doc.createElement('div');" +
    "        mirror.id = MIRROR_ID;" +
    "      }" +
    "      var s = mirror.style;" +
    "      s.all = 'initial';" +
    "      s.position = 'fixed'; s.left = '0px'; s.top = '0px';" +
    "      s.visibility = 'hidden'; s.pointerEvents = 'none'; s.zIndex = '-2147483647';" +
    "      s.margin = '0px'; s.boxSizing = 'border-box'; s.overflow = 'hidden'; s.display = 'block';" +
    "      s.width = (el.clientWidth + bLeft + bRight) + 'px';" +
    "      s.height = (el.clientHeight + bTop + bBottom) + 'px';" +
    "      s.borderStyle = 'solid'; s.borderColor = 'transparent';" +
    "      s.borderTopWidth = bTop + 'px'; s.borderRightWidth = bRight + 'px';" +
    "      s.borderBottomWidth = bBottom + 'px'; s.borderLeftWidth = bLeft + 'px';" +
    "      s.paddingTop = pTop + 'px'; s.paddingRight = pRight + 'px';" +
    "      s.paddingBottom = pBottom + 'px'; s.paddingLeft = pLeft + 'px';" +
    "      s.fontFamily = cs.fontFamily; s.fontSize = cs.fontSize; s.fontWeight = cs.fontWeight;" +
    "      s.fontStyle = cs.fontStyle; s.fontVariant = cs.fontVariant; s.fontStretch = cs.fontStretch;" +
    "      s.fontKerning = cs.fontKerning; s.fontFeatureSettings = cs.fontFeatureSettings;" +
    "      s.textRendering = cs.textRendering; s.letterSpacing = cs.letterSpacing;" +
    "      s.wordSpacing = cs.wordSpacing; s.lineHeight = cs.lineHeight;" +
    "      s.textAlign = cs.textAlign; s.textIndent = cs.textIndent; s.textTransform = cs.textTransform;" +
    "      s.direction = cs.direction; s.unicodeBidi = cs.unicodeBidi; s.tabSize = cs.tabSize;" +
    "      if (isTA) {" +
    "        var wrapAttr = (el.getAttribute('wrap') || '').toLowerCase();" +
    "        if (wrapAttr === 'off' || cs.whiteSpace === 'pre' || cs.whiteSpace === 'nowrap') {" +
    "          s.whiteSpace = 'pre'; s.overflowWrap = 'normal'; s.wordBreak = 'normal';" +
    "        } else {" +
    "          s.whiteSpace = 'pre-wrap'; s.overflowWrap = cs.overflowWrap || 'break-word'; s.wordBreak = cs.wordBreak || 'normal';" +
    "        }" +
    "      } else {" +
    "        s.whiteSpace = 'pre'; s.overflowWrap = 'normal'; s.wordBreak = 'normal';" +
    "      }" +
    "      var rawVal = el.value || '';" +
    "      var displayVal = (!isTA && (el.type || '').toLowerCase() === 'password') ? '\u2022'.repeat(rawVal.length) : rawVal;" +
    "      while (mirror.firstChild) mirror.removeChild(mirror.firstChild);" +
    "      var tNode = doc.createTextNode(displayVal);" +
    "      mirror.appendChild(tNode);" +
    "      var host = doc.documentElement || doc.body;" +
    "      if (host && mirror.parentNode !== host) host.appendChild(mirror);" +
    "      var mRect = mirror.getBoundingClientRect();" +
    "      var scaleX = el.offsetWidth > 0 ? (elRect.width / el.offsetWidth) : 1;" +
    "      var scaleY = el.offsetHeight > 0 ? (elRect.height / el.offsetHeight) : 1;" +
    "      var vAlignOffset = 0;" +
    "      if (!isTA && displayVal.length > 0) {" +
    "        var r0Range = doc.createRange();" +
    "        r0Range.setStart(tNode, 0); r0Range.setEnd(tNode, 1);" +
    "        var r0List = r0Range.getClientRects();" +
    "        var r0 = (r0List && r0List.length > 0) ? r0List[0] : r0Range.getBoundingClientRect();" +
    "        if (r0 && r0.height > 0.5) {" +
    "          var contentH = Math.max(0, el.clientHeight - pTop - pBottom);" +
    "          var curInContent = r0.top - (mRect.top + bTop + pTop);" +
    "          vAlignOffset = ((contentH - r0.height) / 2) - curInContent;" +
    "        }" +
    "      }" +
    "      var visLeftLocal = elRect.left + bLeft * scaleX;" +
    "      var visRightLocal = visLeftLocal + el.clientWidth * scaleX;" +
    "      var visTopLocal = elRect.top + bTop * scaleY;" +
    "      var visBottomLocal = visTopLocal + el.clientHeight * scaleY;" +
    "      return {" +
    "        mirror: mirror, tNode: tNode, rawLen: rawVal.length, displayVal: displayVal," +
    "        elRect: elRect, mRect: mRect, scaleX: scaleX, scaleY: scaleY, vAlignOffset: vAlignOffset," +
    "        visLeftLocal: visLeftLocal, visRightLocal: visRightLocal," +
    "        visTopLocal: visTopLocal, visBottomLocal: visBottomLocal," +
    "        visLeft: info.offX + visLeftLocal, visRight: info.offX + visRightLocal," +
    "        visTop: info.offY + visTopLocal, visBottom: info.offY + visBottomLocal," +
    "        clampX: function(val) { return Math.max(info.offX + visLeftLocal, Math.min(info.offX + visRightLocal, val)); }," +
    "        clampY: function(val) { return Math.max(info.offY + visTopLocal, Math.min(info.offY + visBottomLocal, val)); }," +
    "        mapX: function(mx) { return info.offX + elRect.left + (mx - mRect.left - (el.scrollLeft || 0)) * scaleX; }," +
    "        mapY: function(my) { return info.offY + elRect.top + (my - mRect.top - (el.scrollTop || 0) + vAlignOffset) * scaleY; }" +
    "      };" +
    "    }" +
    "    function measureSelection() {" +
    "      var info = getActiveEditable();" +
    "      if (!info || info.sEnd <= info.sStart) { clearAllMirrors(null); return null; }" +
    "      var el = info.el, doc = info.doc, rawVal = el.value || '';" +
    "      var sStart = Math.max(0, Math.min(rawVal.length, info.sStart));" +
    "      var sEnd = Math.max(sStart, Math.min(rawVal.length, info.sEnd));" +
    "      if (sEnd <= sStart) { clearAllMirrors(null); return null; }" +
    "      info.sStart = sStart; info.sEnd = sEnd;" +
    "      var m = prepareMirror(info);" +
    "      var fullR = doc.createRange();" +
    "      fullR.setStart(m.tNode, sStart); fullR.setEnd(m.tNode, sEnd);" +
    "      var rects = fullR.getClientRects();" +
    "      var firstRect = null, lastRect = null, fbFirst = null, fbLast = null;" +
    "      var minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;" +
    "      for (var i = 0; i < rects.length; i++) {" +
    "        var rr = rects[i];" +
    "        if (rr.height > 0.5) {" +
    "          if (!fbFirst) fbFirst = rr;" +
    "          fbLast = rr;" +
    "          if (rr.width > 0.5) {" +
    "            if (!firstRect) firstRect = rr;" +
    "            lastRect = rr;" +
    "            if (rr.left < minX) minX = rr.left;" +
    "            if (rr.top < minY) minY = rr.top;" +
    "            if (rr.right > maxX) maxX = rr.right;" +
    "            if (rr.bottom > maxY) maxY = rr.bottom;" +
    "          }" +
    "        }" +
    "      }" +
    "      if (!firstRect || !lastRect) {" +
    "        firstRect = fbFirst || fullR.getBoundingClientRect();" +
    "        lastRect = fbLast || firstRect;" +
    "        if (!firstRect || firstRect.height <= 0.5) return null;" +
    "        minX = firstRect.left; minY = firstRect.top; maxX = lastRect.right; maxY = lastRect.bottom;" +
    "      }" +
    "      var bx1 = m.clampX(m.mapX(minX)), by1 = m.clampY(m.mapY(minY));" +
    "      var bx2 = m.clampX(m.mapX(maxX)), by2 = m.clampY(m.mapY(maxY));" +
    "      return {" +
    "        text: rawVal.substring(sStart, sEnd)," +
    "        mouseDown: !!window.__morphMouseDown," +
    "        startX: m.clampX(m.mapX(firstRect.left))," +
    "        startY: m.clampY(m.mapY(firstRect.bottom))," +
    "        startTop: m.clampY(m.mapY(firstRect.top))," +
    "        endX: m.clampX(m.mapX(lastRect.right))," +
    "        endY: m.clampY(m.mapY(lastRect.bottom))," +
    "        endTop: m.clampY(m.mapY(lastRect.top))," +
    "        boundsX: Math.min(bx1, bx2), boundsY: Math.min(by1, by2)," +
    "        boundsW: Math.max(1, Math.abs(bx2 - bx1)), boundsH: Math.max(1, Math.abs(by2 - by1))," +
    "        isEditable: true" +
    "      };" +
    "    }" +
    "    function fallbackOffsetByScan(doc, m, vx, vy) {" +
    "      var len = m.rawLen;" +
    "      if (len === 0) return 0;" +
    "      var bestOff = 0, bestScore = Infinity;" +
    "      var step = len > 400 ? Math.ceil(len / 400) : 1;" +
    "      for (var i = 0; i < len; i += step) {" +
    "        if (m.displayVal[i] === '\\n') continue;" +
    "        var r = doc.createRange(); r.setStart(m.tNode, i); r.setEnd(m.tNode, i + 1);" +
    "        var br = r.getBoundingClientRect();" +
    "        if (br.height <= 0.5) continue;" +
    "        var cy = m.mapY((br.top + br.bottom) / 2) - (m.visTop - m.visTopLocal);" +
    "        var lx = m.mapX(br.left) - (m.visLeft - m.visLeftLocal);" +
    "        var rx = m.mapX(br.right) - (m.visLeft - m.visLeftLocal);" +
    "        var dy = Math.abs(vy - cy);" +
    "        var scL = dy * 1000 + Math.abs(vx - lx);" +
    "        var scR = dy * 1000 + Math.abs(vx - rx);" +
    "        if (scL < bestScore) { bestScore = scL; bestOff = i; }" +
    "        if (scR < bestScore) { bestScore = scR; bestOff = i + 1; }" +
    "      }" +
    "      return bestOff;" +
    "    }" +
    "    function moveBoundary(isStart, x, y) {" +
    "      var info = getActiveEditable();" +
    "      if (!info || info.sEnd <= info.sStart) return false;" +
    "      var doc = info.doc, el = info.el, m = prepareMirror(info);" +
    "      if (m.rawLen === 0) return true;" +
    "      var vx = Math.max(m.visLeftLocal + 1, Math.min(m.visRightLocal - 1, x - info.offX));" +
    "      var vy = y - info.offY;" +
    "      var allR = doc.createRange(); allR.setStart(m.tNode, 0); allR.setEnd(m.tNode, m.rawLen);" +
    "      var allB = allR.getBoundingClientRect();" +
    "      if (allB && allB.height > 0.5) {" +
    "        var tMinY = m.elRect.top + (allB.top - m.mRect.top - (el.scrollTop || 0) + m.vAlignOffset) * m.scaleY;" +
    "        var tMaxY = m.elRect.top + (allB.bottom - m.mRect.top - (el.scrollTop || 0) + m.vAlignOffset) * m.scaleY;" +
    "        vy = Math.max(Math.max(m.visTopLocal + 1, tMinY + 2), Math.min(Math.min(m.visBottomLocal - 1, tMaxY - 2), vy));" +
    "      } else {" +
    "        vy = Math.max(m.visTopLocal + 1, Math.min(m.visBottomLocal - 1, vy));" +
    "      }" +
    "      var cand = null, ms = m.mirror.style;" +
    "      var savedH = ms.height;" +
    "      try {" +
    "        ms.height = 'auto'; ms.overflow = 'visible';" +
    "        ms.left = (m.elRect.left - (el.scrollLeft || 0) * m.scaleX) + 'px';" +
    "        ms.top = (m.elRect.top + (m.vAlignOffset - (el.scrollTop || 0)) * m.scaleY) + 'px';" +
    "        if (m.scaleX !== 1 || m.scaleY !== 1) {" +
    "          ms.transformOrigin = 'top left'; ms.transform = 'scale(' + m.scaleX + ',' + m.scaleY + ')';" +
    "        }" +
    "        ms.visibility = 'visible'; ms.opacity = '0'; ms.pointerEvents = 'auto'; ms.zIndex = '2147483647';" +
    "        var caret = doc.caretRangeFromPoint ? doc.caretRangeFromPoint(vx, vy) : null;" +
    "        if (caret && caret.startContainer === m.tNode) cand = caret.startOffset;" +
    "      } finally {" +
    "        ms.visibility = 'hidden'; ms.pointerEvents = 'none'; ms.zIndex = '-2147483647';" +
    "        ms.overflow = 'hidden'; ms.height = savedH;" +
    "        ms.left = '0px'; ms.top = '0px'; ms.transform = '';" +
    "      }" +
    "      if (cand === null) cand = fallbackOffsetByScan(doc, m, vx, vy);" +
    "      try {" +
    "        el.focus();" +
    "        if (isStart) {" +
    "          var ns = Math.max(0, Math.min(info.sEnd - 1, cand));" +
    "          el.setSelectionRange(ns, info.sEnd, 'backward');" +
    "        } else {" +
    "          var ne = Math.min(m.rawLen, Math.max(info.sStart + 1, cand));" +
    "          el.setSelectionRange(info.sStart, ne, 'forward');" +
    "        }" +
    "      } catch (e) {}" +
    "      return true;" +
    "    }" +
    "    return { v: 1, measureSelection: measureSelection, moveBoundary: moveBoundary };" +
    "  })();" +
    "}";

function buildClearSelectionScript() {
    return "(function() {" +
        "var sel = window.getSelection();" +
        "if (sel) sel.removeAllRanges();" +
        "var el = document.activeElement;" +
        "if (el && (el.tagName === 'INPUT' || el.tagName === 'TEXTAREA')) {" +
        "  try {" +
        "    if (typeof el.selectionStart === 'number' && typeof el.selectionEnd === 'number' && el.selectionEnd > el.selectionStart) {" +
        "      el.setSelectionRange(el.selectionEnd, el.selectionEnd);" +
        "    }" +
        "  } catch(e) {}" +
        "}" +
        "})();";
}

function buildMoveBoundaryScript(isStart, cssX, cssY) {
    return "(function(isStart, x, y) {" +
        editableSelectionHelperJs +
        "if (window.__morphEditableSel && window.__morphEditableSel.moveBoundary(isStart, x, y)) return;" +
        "var sel = window.getSelection();" +
        "if (!sel || sel.rangeCount === 0) return;" +
        "var range = sel.getRangeAt(0);" +
        "var caret = document.caretRangeFromPoint ? document.caretRangeFromPoint(x, y) : null;" +
        "if (!caret || !caret.startContainer) return;" +
        "var newRange = range.cloneRange();" +
        "try {" +
        "  if (isStart) {" +
        "    if (newRange.comparePoint(caret.startContainer, caret.startOffset) <= 0) {" +
        "      newRange.setStart(caret.startContainer, caret.startOffset);" +
        "      sel.removeAllRanges();" +
        "      sel.addRange(newRange);" +
        "    }" +
        "  } else {" +
        "    if (newRange.comparePoint(caret.startContainer, caret.startOffset) >= 0) {" +
        "      newRange.setEnd(caret.startContainer, caret.startOffset);" +
        "      sel.removeAllRanges();" +
        "      sel.addRange(newRange);" +
        "    }" +
        "  }" +
        "} catch(e) {}" +
        "})(" + (isStart ? "true" : "false") + ", " + cssX + ", " + cssY + ");";
}

function buildMeasureSelectionScript() {
    return "(function() {" +
        "if (!document.getElementById('__morph_sel_css')) {" +
        "  var st = document.createElement('style');" +
        "  st.id = '__morph_sel_css';" +
        "  st.textContent = '::selection { background-color: rgba(125, 198, 248, 0.82) !important; color: #000000 !important; }';" +
        "  if (document.head || document.documentElement) (document.head || document.documentElement).appendChild(st);" +
        "}" +
        "if (!window.__morphMouseTrackerInstalled) {" +
        "  window.__morphMouseTrackerInstalled = true;" +
        "  window.__morphMouseDown = false;" +
        "  window.__morphMouseTimer = null;" +
        "  var resetDown = function() {" +
        "    window.__morphMouseDown = false;" +
        "    if (window.__morphMouseTimer) { clearTimeout(window.__morphMouseTimer); window.__morphMouseTimer = null; }" +
        "  };" +
        "  var markDown = function() {" +
        "    window.__morphMouseDown = true;" +
        "    if (window.__morphMouseTimer) clearTimeout(window.__morphMouseTimer);" +
        "    window.__morphMouseTimer = setTimeout(resetDown, 400);" +
        "  };" +
        "  window.addEventListener('mousedown', markDown, true);" +
        "  window.addEventListener('mousemove', function(e) {" +
        "    if (e.buttons === 0) resetDown();" +
        "    else if (window.__morphMouseDown) {" +
        "      if (window.__morphMouseTimer) clearTimeout(window.__morphMouseTimer);" +
        "      window.__morphMouseTimer = setTimeout(resetDown, 300);" +
        "    }" +
        "  }, true);" +
        "  window.addEventListener('mouseup', resetDown, true);" +
        "  window.addEventListener('touchstart', markDown, true);" +
        "  window.addEventListener('touchend', resetDown, true);" +
        "  window.addEventListener('touchcancel', resetDown, true);" +
        "}" +
        editableSelectionHelperJs +
        "var editableSel = window.__morphEditableSel ? window.__morphEditableSel.measureSelection() : null;" +
        "if (editableSel) return editableSel;" +
        "var activeEl = document.activeElement;" +
        "var isEditable = !!(activeEl && (activeEl.isContentEditable || activeEl.tagName === 'INPUT' || activeEl.tagName === 'TEXTAREA'));" +
        "var sel = window.getSelection();" +
        "if (!sel || sel.isCollapsed || sel.rangeCount === 0) return null;" +
        "var text = sel.toString();" +
        "if (!text || text.length === 0) return null;" +
        "var range = sel.getRangeAt(0);" +
        "var firstRect = null, lastRect = null;" +
        "var minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;" +
        "var collectFromTextNode = function(node, startOff, endOff) {" +
        "  if (!node || node.nodeType !== 3) return;" +
        "  var str = node.nodeValue || '';" +
        "  if (endOff <= startOff) return;" +
        "  var firstNonWs = startOff;" +
        "  while (firstNonWs < endOff && /\\s/.test(str[firstNonWs])) firstNonWs++;" +
        "  var lastNonWs = endOff;" +
        "  while (lastNonWs > firstNonWs && /\\s/.test(str[lastNonWs - 1])) lastNonWs--;" +
        "  if (firstNonWs >= lastNonWs) return;" +
        "  var subStart = document.createRange();" +
        "  subStart.setStart(node, firstNonWs);" +
        "  subStart.setEnd(node, Math.min(endOff, firstNonWs + 1));" +
        "  var sr = subStart.getBoundingClientRect();" +
        "  if (sr && sr.height > 0.5 && !firstRect) firstRect = sr;" +
        "  var subEnd = document.createRange();" +
        "  subEnd.setStart(node, Math.max(startOff, lastNonWs - 1));" +
        "  subEnd.setEnd(node, lastNonWs);" +
        "  var er = subEnd.getBoundingClientRect();" +
        "  if (er && er.height > 0.5) lastRect = er;" +
        "  var sub = document.createRange();" +
        "  sub.setStart(node, firstNonWs);" +
        "  sub.setEnd(node, lastNonWs);" +
        "  var rList = sub.getClientRects();" +
        "  for (var i = 0; i < rList.length; i++) {" +
        "    var r = rList[i];" +
        "    if (r.width > 0.5 && r.height > 0.5) {" +
        "      if (!firstRect) firstRect = r;" +
        "      if (r.left < minX) minX = r.left;" +
        "      if (r.top < minY) minY = r.top;" +
        "      if (r.right > maxX) maxX = r.right;" +
        "      if (r.bottom > maxY) maxY = r.bottom;" +
        "    }" +
        "  }" +
        "};" +
        "if (range.startContainer === range.endContainer && range.startContainer.nodeType === 3) {" +
        "  collectFromTextNode(range.startContainer, range.startOffset, range.endOffset);" +
        "} else {" +
        "  var root = range.commonAncestorContainer;" +
        "  if (root.nodeType === 3) {" +
        "    collectFromTextNode(root, range.startOffset, range.endOffset);" +
        "  } else {" +
        "    var walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT, null, false);" +
        "    var n = walker.nextNode();" +
        "    while (n) {" +
        "      if (range.intersectsNode(n)) {" +
        "        var s = (n === range.startContainer) ? range.startOffset : 0;" +
        "        var e = (n === range.endContainer) ? range.endOffset : (n.nodeValue ? n.nodeValue.length : 0);" +
        "        collectFromTextNode(n, s, e);" +
        "      }" +
        "      n = walker.nextNode();" +
        "    }" +
        "  }" +
        "}" +
        "if (!firstRect || !lastRect) {" +
        "  var rawRects = range.getClientRects();" +
        "  for (var j = 0; j < rawRects.length; j++) {" +
        "    var rr = rawRects[j];" +
        "    if (rr.width > 0.5 && rr.height > 0.5) {" +
        "      if (!firstRect) firstRect = rr;" +
        "      lastRect = rr;" +
        "      if (rr.left < minX) minX = rr.left;" +
        "      if (rr.top < minY) minY = rr.top;" +
        "      if (rr.right > maxX) maxX = rr.right;" +
        "      if (rr.bottom > maxY) maxY = rr.bottom;" +
        "    }" +
        "  }" +
        "}" +
        "if (!firstRect || !lastRect) {" +
        "  var bb = range.getBoundingClientRect();" +
        "  if (bb.width === 0 && bb.height === 0) return null;" +
        "  firstRect = bb; lastRect = bb;" +
        "  minX = bb.left; minY = bb.top; maxX = bb.right; maxY = bb.bottom;" +
        "}" +
        "return {" +
        "  text: text," +
        "  mouseDown: !!window.__morphMouseDown," +
        "  startX: firstRect.left, startY: firstRect.bottom, startTop: firstRect.top," +
        "  endX: lastRect.right, endY: lastRect.bottom, endTop: lastRect.top," +
        "  boundsX: minX, boundsY: minY, boundsW: Math.max(1, maxX - minX), boundsH: Math.max(1, maxY - minY)," +
        "  isEditable: isEditable" +
        "};" +
        "})()";
}

function buildActiveEditableStateScript() {
    return "(function() {" +
        "var ensureTapHook = function(w) {" +
        "  if (!w) return;" +
        "  try {" +
        "    if (w.__morphEditableTapInstalled) return;" +
        "    w.__morphEditableTapInstalled = true;" +
        "    var bumpTap = function() { window.__morphEditableTapSeq = (window.__morphEditableTapSeq || 0) + 1; };" +
        "    w.addEventListener('mouseup', bumpTap, true);" +
        "    w.addEventListener('touchend', bumpTap, true);" +
        "  } catch (e) {}" +
        "};" +
        "if (typeof window.__morphEditableTapSeq !== 'number') { window.__morphEditableTapSeq = 0; }" +
        "ensureTapHook(window);" +
        "var curDoc = document, el = curDoc.activeElement, offX = 0, offY = 0;" +
        "for (var d = 0; d < 8 && el; d++) {" +
        "  if (el.shadowRoot && el.shadowRoot.activeElement) { el = el.shadowRoot.activeElement; continue; }" +
        "  if (el.tagName === 'IFRAME') {" +
        "    try {" +
        "      var fDoc = el.contentDocument;" +
        "      if (fDoc && fDoc.activeElement) {" +
        "        ensureTapHook(fDoc.defaultView);" +
        "        var fr = el.getBoundingClientRect();" +
        "        offX += fr.left; offY += fr.top;" +
        "        curDoc = fDoc; el = fDoc.activeElement; continue;" +
        "      }" +
        "    } catch (e) {}" +
        "  }" +
        "  break;" +
        "}" +
        "if (!el) return { editable: false, hints: 0, rectX: 0, rectY: 0, rectW: 0, rectH: 0, tapSeq: 0 };" +
        "var tag = (el.tagName || '').toUpperCase();" +
        "var editable = false;" +
        "var hints = 0;" +
        "if (tag === 'TEXTAREA') {" +
        "  editable = !el.disabled && !el.readOnly;" +
        "} else if (tag === 'INPUT') {" +
        "  var t = (el.type || 'text').toLowerCase();" +
        "  var nonText = { checkbox:1, radio:1, button:1, submit:1, reset:1, image:1, file:1, range:1, color:1, hidden:1 };" +
        "  if (!nonText[t] && !el.disabled && !el.readOnly) {" +
        "    editable = true;" +
        "    if (t === 'password') hints |= 0x1;" +          // Qt::ImhHiddenText
        "    else if (t === 'number') hints |= 0x20000;" +   // Qt::ImhFormattedNumbersOnly
        "    else if (t === 'tel') hints |= 0x80000;" +      // Qt::ImhDialableCharactersOnly
        "    else if (t === 'email') hints |= 0x100000;" +   // Qt::ImhEmailCharactersOnly
        "    else if (t === 'url') hints |= 0x200000;" +     // Qt::ImhUrlCharactersOnly
        "  }" +
        "} else if (el.isContentEditable) {" +
        "  editable = true;" +
        "}" +
        "if (!editable) return { editable: false, hints: 0, rectX: 0, rectY: 0, rectW: 0, rectH: 0, tapSeq: 0 };" +
        "var r = el.getBoundingClientRect();" +
        "return {" +
        "  editable: true," +
        "  hints: hints," +
        "  rectX: offX + r.left, rectY: offY + r.top, rectW: r.width, rectH: r.height," +
        "  tapSeq: window.__morphEditableTapSeq || 0" +
        "};" +
        "})()";
}

function buildScrollActiveEditableIntoViewScript() {
    return "(function() {" +
        "var curDoc = document, el = curDoc.activeElement, offY = 0;" +
        "for (var d = 0; d < 8 && el; d++) {" +
        "  if (el.shadowRoot && el.shadowRoot.activeElement) { el = el.shadowRoot.activeElement; continue; }" +
        "  if (el.tagName === 'IFRAME') {" +
        "    try {" +
        "      var fDoc = el.contentDocument;" +
        "      if (fDoc && fDoc.activeElement) {" +
        "        offY += el.getBoundingClientRect().top;" +
        "        curDoc = fDoc; el = fDoc.activeElement; continue;" +
        "      }" +
        "    } catch (e) {}" +
        "  }" +
        "  break;" +
        "}" +
        "if (!el) return false;" +
        "var tag = (el.tagName || '').toUpperCase();" +
        "var editable = false;" +
        "if (tag === 'TEXTAREA') { editable = !el.disabled && !el.readOnly; }" +
        "else if (tag === 'INPUT') {" +
        "  var t = (el.type || 'text').toLowerCase();" +
        "  var nonText = { checkbox:1, radio:1, button:1, submit:1, reset:1, image:1, file:1, range:1, color:1, hidden:1 };" +
        "  editable = !nonText[t] && !el.disabled && !el.readOnly;" +
        "} else if (el.isContentEditable) { editable = true; }" +
        "if (!editable) return false;" +
        "var r = el.getBoundingClientRect();" +
        "var top = offY + r.top, bottom = offY + r.bottom;" +
        "var vh = window.innerHeight || 0;" +
        "if (vh > 0 && (bottom > vh - 8 || top < 0)) {" +
        "  try { el.scrollIntoView({ block: 'center', inline: 'nearest' }); } catch (e) { try { el.scrollIntoView(false); } catch (e2) {} }" +
        "  return true;" +
        "}" +
        "return false;" +
        "})()";
}

function buildAutoscrollHitTestScript(cssX, cssY) {
    return "(function(x, y) {" +
        "var frames = [{ doc: document, win: window, el: null }];" +
        "var curDoc = document, curWin = window, lx = x, ly = y, el = null;" +
        "for (var depth = 0; depth < 8; depth++) {" +
        "  el = curDoc.elementFromPoint(lx, ly);" +
        "  while (el && el.shadowRoot && typeof el.shadowRoot.elementFromPoint === 'function') {" +
        "    var inner = el.shadowRoot.elementFromPoint(lx, ly);" +
        "    if (!inner || inner === el) break;" +
        "    el = inner;" +
        "  }" +
        "  frames[frames.length - 1].el = el;" +
        "  if (!el) break;" +
        "  var tag = (el.tagName || '').toUpperCase();" +
        "  if (tag === 'IFRAME') {" +
        "    try {" +
        "      var fDoc = el.contentDocument, fWin = el.contentWindow;" +
        "      if (fDoc && fWin) {" +
        "        var fr = el.getBoundingClientRect();" +
        "        lx -= fr.left; ly -= fr.top;" +
        "        curDoc = fDoc; curWin = fWin;" +
        "        frames.push({ doc: fDoc, win: fWin, el: null });" +
        "        continue;" +
        "      }" +
        "    } catch (e) {}" +
        "    return { allow: true, canY: true, canX: false };" +
        "  }" +
        "  if (tag === 'EMBED' || tag === 'OBJECT') {" +
        "    var mt = (el.type || '').toLowerCase();" +
        "    if (mt.indexOf('pdf') >= 0) return { allow: true, canY: true, canX: false };" +
        "  }" +
        "  break;" +
        "}" +
        "if (document.contentType && document.contentType.toLowerCase().indexOf('pdf') >= 0) {" +
        "  return { allow: true, canY: true, canX: false };" +
        "}" +
        "var interactiveRoles = { link:1, button:1, tab:1, menuitem:1, textbox:1, searchbox:1, combobox:1, listbox:1, slider:1, spinbutton:1, 'switch':1, checkbox:1, radio:1 };" +
        "for (var fi = frames.length - 1; fi >= 0; fi--) {" +
        "  var c = frames[fi].el;" +
        "  while (c && c.nodeType === 1) {" +
        "    var tg = (c.tagName || '').toUpperCase();" +
        "    if ((tg === 'A' || tg === 'AREA') && c.hasAttribute && c.hasAttribute('href')) return { allow: false, canY: false, canX: false };" +
        "    if (tg === 'INPUT' || tg === 'TEXTAREA' || tg === 'SELECT' || tg === 'BUTTON' || tg === 'OPTION' || tg === 'SUMMARY' || tg === 'VIDEO' || tg === 'AUDIO') return { allow: false, canY: false, canX: false };" +
        "    if (c.isContentEditable) return { allow: false, canY: false, canX: false };" +
        "    var role = c.getAttribute ? (c.getAttribute('role') || '').toLowerCase() : '';" +
        "    if (role && interactiveRoles[role]) return { allow: false, canY: false, canX: false };" +
        "    c = c.parentElement || (c.getRootNode && c.getRootNode().host) || null;" +
        "  }" +
        "}" +
        "var canY = false, canX = false;" +
        "for (var si = frames.length - 1; si >= 0; si--) {" +
        "  var f = frames[si];" +
        "  var doc = f.doc, win = f.win;" +
        "  var node = f.el;" +
        "  while (node && node.nodeType === 1 && node !== doc.documentElement && node !== doc.body) {" +
        "    try {" +
        "      var cs = win.getComputedStyle(node);" +
        "      var oy = cs.overflowY, ox = cs.overflowX;" +
        "      if ((oy === 'auto' || oy === 'scroll' || oy === 'overlay') && node.scrollHeight > node.clientHeight + 1) canY = true;" +
        "      if ((ox === 'auto' || ox === 'scroll' || ox === 'overlay') && node.scrollWidth > node.clientWidth + 1) canX = true;" +
        "    } catch (e) {}" +
        "    node = node.parentElement || (node.getRootNode && node.getRootNode().host) || null;" +
        "  }" +
        "  try {" +
        "    var se = doc.scrollingElement || doc.documentElement || doc.body;" +
        "    if (se) {" +
        "      var csHtml = doc.documentElement ? win.getComputedStyle(doc.documentElement) : null;" +
        "      var csBody = doc.body ? win.getComputedStyle(doc.body) : null;" +
        "      var hidY = csHtml && (csHtml.overflowY === 'hidden' || csHtml.overflowY === 'clip') && (!csBody || csBody.overflowY === 'hidden' || csBody.overflowY === 'clip');" +
        "      var hidX = csHtml && (csHtml.overflowX === 'hidden' || csHtml.overflowX === 'clip') && (!csBody || csBody.overflowX === 'hidden' || csBody.overflowX === 'clip');" +
        "      if (!hidY && se.scrollHeight > (win.innerHeight || se.clientHeight) + 1) canY = true;" +
        "      if (!hidX && se.scrollWidth > (win.innerWidth || se.clientWidth) + 1) canX = true;" +
        "    }" +
        "  } catch (e) {}" +
        "}" +
        "return { allow: (canY || canX), canY: canY, canX: canX };" +
        "})(" + Number(cssX) + ", " + Number(cssY) + ")";
}
