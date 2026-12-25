/*
 * Copyright 2013-2017 Canonical Ltd.
 *
 * This file is part of webbrowser-app.
 *
 * webbrowser-app is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * webbrowser-app is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import QtQuick
import QtQuick.Window
import QtWebEngine
import Morph.Ui 1.0

WebEngineView {
    id: _webview

    activeFocusOnPress: true
    settings.webGLEnabled: true

    onZoomFactorChanged: {
        var isMobile = (context && context.__ua) ? (context.__ua.screenSize === "small") : ((typeof screenDiagonal !== 'undefined' && screenDiagonal > 0 && screenDiagonal < 190) || (width > 0 && width <= 770));
        if (isMobile) {
            if (zoomFactor < 1.0) {
                zoomFactor = 1.0;
                zoomFactor = 1.0;
            } else if (zoomFactor > 3.0) {
                zoomFactor = 3.0;
                zoomFactor = 3.0;
            }
        }
    }

    property alias context: _webview.profile
    property var incognito: false
    property bool hasTouchScreen: false

    /**
     * TODO: Make contextualActions work again - for compatibility to allow
     * some apps to still run
     **/
    property ActionList contextualActions

    property var locationBarController: QtObject {
        readonly property int modeAuto: 0
        readonly property int modeShown: 1
        readonly property int modeHidden: 2

        property bool animated: false
        property int mode: modeAuto
        function show(animate) {
            console.log('locationBarController.show() called')
            // TODO
        }
    }

    property var certificateError: null
    function resetCertificateError() {
        certificateError = null
    }

    /**
    *   html select override
    *   set enableSelectOverride to true to make Morph.Web handle select
    *   note that as it uses javascript prompt,
    *   make sure that onJavaScriptDialogRequested signal handler don't overplay prompt dialog by checking the isASelectRequest(request)
    */

    property bool enableSelectOverride: true
    property bool selectOverrideDesktopStyle: _webview.width >= 720
    Component {
        id: morphSelectOverrideComponent
        MorphSelectOverrideDialog {}
    }
    property var selectOverride: function(request) {
        var dialog = PopupUtils.open(morphSelectOverrideComponent, _webview, {
            options: request.defaultText || "",
            anchorItem: _webview,
            zoomFactor: _webview.zoomFactor > 0 ? _webview.zoomFactor : 1.0,
            desktopStyle: _webview.selectOverrideDesktopStyle
        });
        if (!dialog) {
            request.dialogReject();
            return;
        }
        dialog.accept.connect(request.dialogAccept);
        dialog.reject.connect(request.dialogReject);
    }
    readonly property var isASelectRequest: function(request){
        return (request.type === JavaScriptDialogRequest.DialogTypePrompt && request.message==='XX-MORPH-SELECT-OVERRIDE-XX')
    }

    Binding {
        target: WebEngine.settings
        property: "forceDarkMode"
        value : theme.dark
    }

    onJavaScriptDialogRequested: function(request) {

        if (enableSelectOverride && isASelectRequest(request)) {
            request.accepted = true
            selectOverride(request)
        }
    }


    /**
     * Client overridable function called before the default treatment of a
     *  valid navigation request. This function can stop the navigation request
     *  if it sets the 'action' field of the request to IgnoreRequest.
     *
     */
    function navigationRequestedDelegate(request) { }

    context: incognito ? SharedWebContext.sharedIncognitoContext : SharedWebContext.sharedContext

    onNavigationRequested: (request) => {
        request.accept();
        navigationRequestedDelegate(request);
    }

    /* TODO check how this can be done with QtWebEngine
    preferences.passwordEchoEnabled: Qt.inputMethod.visible
    */

    /* TODO what is this?
    popupMenu: ItemSelector02 {
        webview: _webview
    }
    */

    function copy() {
        console.warn("WARNING: the copy() function is deprecated and does nothing.")
    }

    // Custom Chrome-style teardrop handles are rendered in WebViewImpl.qml;
    // suppress QtWebEngine's unoriented default handle delegate (QTBUG-143712).
    touchHandleDelegate: Item {
        objectName: "touchSelectionHandle"
        width: 1
        height: 1
        visible: false
    }

    QtObject {
        id: internal
        property int lastLoadRequestStatus: -1
        property string lastLoadRequestErrorString: ""
        property int lastLoadRequestErrorDomain: -1
        property QtObject contextModel: null

        function dismissCurrentContextualMenu() {
            var model = contextModel
            contextModel = null
            if (model) {
                model.close()
            }
        }
    }

    readonly property bool lastLoadSucceeded: internal.lastLoadRequestStatus === WebEngineView.LoadSucceededStatus
    readonly property bool lastLoadStopped: internal.lastLoadRequestStatus === WebEngineView.LoadStoppedStatus
    readonly property bool lastLoadFailed: internal.lastLoadRequestStatus === WebEngineView.LoadFailedStatus
    readonly property string lastLoadRequestErrorString: internal.lastLoadRequestErrorString
    readonly property int lastLoadRequestErrorDomain: internal.lastLoadRequestErrorDomain
    onLoadingChanged: (loadingInfo) => {
        if (loadingInfo.errorCode === 420) {
            _webview.stop()
        }
        if ((loadingInfo.url === url) && (loadingInfo.status !== WebEngineView.LoadStartedStatus)) {
            if (loadingInfo.status === WebEngineView.LoadFailedStatus &&
                    loadingInfo.errorCode > 0) {
                /*
                 * Workaround QtWebEngine 5.15.3+ API break (!), where it starts
                 * to report HTTP errors as errors instead of success. This is
                 * breaking because an HTTP error may or may not have a body. Ideally,
                 * we want to display our error page only when the response is empty.
                 * However, to the best of my knowledge, I can't find any API of
                 * QtWebEngine that can report that to us. So, the best thing we can
                 * do here is to lie about this and pretend that the load is successful.
                 * If the HTTP error doesn't have a body, Chromium's error page will be
                 * shown, which will do for the time being.
                 *
                 * Bug-UBports: https://gitlab.com/ubports/core/packaging/qtwebengine/-/merge_requests/8#note_912596857
                 */

                internal.lastLoadRequestStatus = WebEngineView.LoadSucceededStatus;
                internal.lastLoadRequestErrorString = "";
                internal.lastLoadRequestErrorDomain = WebEngineView.NoErrorDomain;
            } else {
                internal.lastLoadRequestStatus = loadingInfo.status;
                internal.lastLoadRequestErrorString = loadingInfo.errorString;
                internal.lastLoadRequestErrorDomain = loadingInfo.errorDomain;
            }
        }
        internal.dismissCurrentContextualMenu();
    }

    readonly property int screenOrientation: Screen.orientation
    onScreenOrientationChanged: {
        internal.dismissCurrentContextualMenu()
    }

    onJavaScriptConsoleMessage: (level, message, lineNumber, sourceID) => {
        if (_webview.incognito) {
            return
        }

        var msg = "[JS] (%1:%2) %3".arg(sourceID).arg(lineNumber).arg(message)
        if (level === WebEngineView.InfoMessageLevel) {
            console.log(msg)
        } else if (level === WebEngineView.WarningMessageLevel) {
            console.warn(msg)
        } else if (level === WebEngineView.ErrorMessageLevel) {
            console.error(msg)
        }
    }
}
