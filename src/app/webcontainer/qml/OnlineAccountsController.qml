/*
 * Pure Qt 6 account controller stub for webapp-container.
 * Uses the webapp's isolated Qt WebEngine profile directly (no Lomiri/SSO OnlineAccounts).
 */

import QtQuick

Item {
    id: root

    property string providerId: ""
    property string applicationId: ""
    property bool accountSwitcher: false
    property string webappName: ""
    property url webappIcon

    signal accountSelected(string accountDataLocation, bool willMoveCookies)
    signal contextReady()
    signal quitRequested()

    function setupWebcontextForAccount(webcontext) {
        root.contextReady()
    }

    function showAccountSwitcher() {
    }

    Component.onCompleted: {
        Qt.callLater(function() {
            root.accountSelected("", false)
        })
    }
}
