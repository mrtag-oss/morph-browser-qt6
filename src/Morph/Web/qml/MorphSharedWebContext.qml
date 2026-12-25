/*
 * Copyright 2014-2015 Canonical Ltd.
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

pragma Singleton

import QtQml
import Morph.Web 0.1 as Morph

QtObject {
    id: sharedContextRoot
    property alias customUA: context.userAgent

    readonly property Component _incognitoContextComponent: Component {
        Morph.WebContext {
            offTheRecord: true
        }
    }

    property QtObject sharedContext: Morph.WebContext {
        id: context
        offTheRecord: false
        storageName: "Default"
    }

    property QtObject sharedIncognitoContext: _incognitoContextComponent.createObject(sharedContextRoot)

    function resetIncognitoContext() {
        var oldCtx = sharedIncognitoContext;
        var dm = (oldCtx && oldCtx.__ua) ? oldCtx.__ua.desktopMode : false;
        var cua = oldCtx ? oldCtx.customUserAgent : "";
        var nextCtx = _incognitoContextComponent.createObject(sharedContextRoot, {
            customUserAgent: cua
        });
        if (nextCtx && nextCtx.__ua) {
            nextCtx.__ua.setDesktopMode(dm);
            if (cua === "") {
                nextCtx.httpUserAgent = nextCtx.__ua.defaultUA;
            }
        }
        sharedIncognitoContext = nextCtx;
        if (oldCtx) {
            oldCtx.clearHttpCache();
            oldCtx.destroy();
        }
    }
}
