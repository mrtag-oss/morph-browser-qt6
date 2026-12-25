/*
 * Copyright 2020 UBports Foundation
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

#ifndef __BROWSER_UTILS_H__
#define __BROWSER_UTILS_H__

#include "shared-sync-utils.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QSizeF>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

class QFileDialog;
class QLocalServer;
class QLocalSocket;
class QProcess;

namespace Morph {
class SharedCookieSync;
class SharedLocalStorageSync;

void installClipboardTracker();
void recordOwnedClipboardSnapshot();
QVariantMap exportCurrentClipboardPayload();
bool applyClipboardPayload(const QVariantMap &payload);
void persistClipboardBeforeShutdown(bool forceRefresh = false);
int runClipboardHolderProcess(int argc, char **argv);
}

class BrowserUtils : public QObject
{
    Q_OBJECT
    Q_PROPERTY(double currentZoomFactor READ currentZoomFactor WRITE setCurrentZoomFactor NOTIFY currentZoomFactorChanged)
    Q_PROPERTY(bool desktopMode READ desktopMode WRITE setDesktopMode NOTIFY desktopModeChanged)
    Q_PROPERTY(bool defaultDesktopMode READ defaultDesktopMode CONSTANT)
    Q_PROPERTY(bool accelerated2dCanvasEnabled READ accelerated2dCanvasEnabled CONSTANT)
    Q_PROPERTY(bool hasClosedTabs READ hasClosedTabs NOTIFY closedTabsChanged)
    Q_PROPERTY(bool isDefaultBrowser READ isDefaultBrowser NOTIFY defaultBrowserChanged)
    Q_PROPERTY(QString defaultBrowserName READ defaultBrowserName NOTIFY defaultBrowserChanged)
    Q_PROPERTY(qint64 currentPid READ currentPid CONSTANT)
    Q_PROPERTY(QString tabDragServerName READ tabDragServerName CONSTANT)
    Q_PROPERTY(bool tabDragActive READ tabDragActive NOTIFY tabDragActiveChanged)

public:
    explicit BrowserUtils(QObject* parent=0);
    ~BrowserUtils() override;

    Q_INVOKABLE void attachSharedCookieSync(QObject *profileObject);
    Q_INVOKABLE bool acquireIncognitoSession();
    Q_INVOKABLE void releaseIncognitoSession();
    Q_INVOKABLE QString incognitoDownloadsDatabasePath() const;
    Q_INVOKABLE void flushSharedCookies();
    Q_INVOKABLE void clearSharedLocalStorage();
    Q_INVOKABLE QString localStorageMainWorldHookScript() const;
    Q_INVOKABLE QString localStorageAppWorldBridgeScript() const;
    Q_INVOKABLE QString buildLocalStoragePreloadScript(const QUrl &url, bool incognito = false);
    Q_INVOKABLE QString syncLocalStorageOrigin(const QString &origin, const QString &snapshotJson, bool wasPreloaded, bool incognito = false);
    Q_INVOKABLE void commitLocalStorageDelta(const QString &origin, const QString &upsertsJson, const QString &deletedKeysJson, bool incognito = false);
    Q_INVOKABLE QString urlOrigin(const QUrl &url) const;
    Q_INVOKABLE void deleteAllCookiesOfProfile(QObject * profileObject);
    /**
     * Opens an external URL (e.g. mailto:, tel:, tg:) using the system handler
     * in a sanitized child environment so bundled Qt/LD overrides do not break
     * external applications.
     */
    Q_INVOKABLE bool openUrlExternally(const QUrl &url);
    /**
     * Discovers the default and suggested desktop applications registered for
     * the URL's custom scheme (e.g. x-scheme-handler/mailto).
     */
    Q_INVOKABLE QVariantMap externalAppOptionsForUrl(const QUrl &url) const;
    /**
     * Launches the specified .desktop application with the given URL and
     * optionally sets it as the default XDG handler for the URL's scheme.
     */
    Q_INVOKABLE bool openUrlWithApp(const QUrl &url, const QString &desktopId, bool setAsDefault = false);
    /**
     * Spawns an independent browser process for a new window (so desktop
     * shells such as Lomiri show it as a separate taskbar item).
     */
    Q_INVOKABLE bool openNewWindowProcess(const QUrl &url = QUrl(), bool incognito = false);

    /**
     * Loads the persisted closed-tab history stack for non-incognito windows.
     */
    Q_INVOKABLE QVariantList loadClosedTabs() const;
    /**
     * Appends a serialized tab entry to the persisted closed-tab history stack
     * and returns the updated list.
     */
    Q_INVOKABLE QVariantList pushClosedTab(const QVariantMap &state, int index);
    /**
     * Removes and returns the most recently closed tab entry, or an empty map
     * when the persisted history is empty.
     */
    Q_INVOKABLE QVariantMap popClosedTab();
    /**
     * Clears the persisted closed-tab history stack.
     */
    Q_INVOKABLE void clearClosedTabs();
    bool hasClosedTabs() const;

    /**
     * Returns true if Morph Browser is currently configured as the default
     * system browser for HTTP/HTTPS URLs and HTML documents.
     */
    bool isDefaultBrowser() const;

    /**
     * Returns the display name of the currently registered default browser
     * (when another browser is default), or an empty string if unknown/self.
     */
    QString defaultBrowserName() const;

    /**
     * Queries live system default-browser associations, updates cached state,
     * and emits defaultBrowserChanged() if the status changed.
     */
    Q_INVOKABLE bool refreshDefaultBrowserState();

    /**
     * Ensures a valid persistent desktop entry for the active Morph Browser
     * executable exists in XDG_DATA_HOME/applications and registers it as the
     * default system web browser.
     */
    Q_INVOKABLE bool setAsDefaultBrowser();

    /**
     * Returns true when a user Desktop directory (e.g. ~/Desktop) exists on
     * this system and is distinct from $HOME.
     */
    Q_INVOKABLE bool hasDesktopDirectory() const;

    /**
     * Normalizes a user-typed shortcut URL (e.g. "example.com" ->
     * "https://example.com", "localhost:3000" -> "http://localhost:3000").
     * Returns empty string if invalid or unsupported scheme.
     */
    Q_INVOKABLE QString normalizeShortcutUrl(const QString &rawUrl) const;

    /**
     * Resolves or synthesizes a crisp 128x128 PNG icon for a site shortcut
     * inside $XDG_DATA_HOME/morph-browser/shortcut-icons and returns its local
     * filesystem path (empty on failure).
     */
    Q_INVOKABLE QString saveShortcutIcon(const QUrl &pageUrl,
                                         const QString &title,
                                         const QUrl &iconUrl = QUrl(),
                                         const QString &shortcutId = QString()) const;

    /**
     * Creates (or updates) a freedesktop .desktop shortcut in
     * $XDG_DATA_HOME/applications (and optionally ~/Desktop) that opens @p url
     * either in a Morph Browser tab or in a standalone webapp-container window.
     */
    Q_INVOKABLE QVariantMap createSiteShortcut(const QUrl &url,
                                               const QString &title,
                                               const QUrl &iconUrl = QUrl(),
                                               bool openAsWindow = false,
                                               bool alsoPlaceOnDesktop = false);

    /**
     * Lists user-created Morph Browser system site shortcuts from
     * $XDG_DATA_HOME/applications.
     */
    Q_INVOKABLE QVariantList listSystemSiteShortcuts() const;

    /**
     * Removes a user-created system site shortcut (.desktop file, optional
     * ~/Desktop copy, and saved icon PNG).
     */
    Q_INVOKABLE bool removeSystemSiteShortcut(const QString &shortcutId);

    /**
     * Launches a user-created system site shortcut by its desktop ID.
     */
    Q_INVOKABLE bool launchSystemSiteShortcut(const QString &shortcutId);

    /**
     * Lists available non-monitor audio capture devices (PulseAudio / PipeWire
     * sources) as maps with "id" and "displayName" keys.
     */
    Q_INVOKABLE QVariantList availableAudioCaptureDevices() const;

    /**
     * Returns the current default PulseAudio / PipeWire audio capture source
     * name, or an empty string if unavailable.
     */
    Q_INVOKABLE QString defaultAudioCaptureDevice() const;

    /**
     * Sets the active PulseAudio / PipeWire default audio capture source and
     * updates PULSE_SOURCE for capture streams.
     */
    Q_INVOKABLE bool setDefaultAudioCaptureDevice(const QString &deviceId);

    /**
     * Lists available V4L2 video capture devices (/dev/video*) capable of
     * video capture as maps with "id" and "displayName" keys.
     */
    Q_INVOKABLE QVariantList availableVideoCaptureDevices() const;

    /**
     * Returns the preferred video capture device id (e.g. "/dev/video0" or a
     * label/deviceId) configured by the user, or empty string for system default.
     */
    Q_INVOKABLE QString defaultVideoCaptureDevice() const;

    /**
     * Updates the preferred video capture device id used by the browser's
     * navigator.mediaDevices preference hook.
     */
    Q_INVOKABLE bool setDefaultVideoCaptureDevice(const QString &deviceId);

    /**
     * Builds a MainWorld DocumentCreation UserScript that prefers the configured
     * video capture device in navigator.mediaDevices.enumerateDevices() and
     * getUserMedia() when the page does not request a specific deviceId.
     */
    Q_INVOKABLE QString preferredVideoDeviceScript(const QString &deviceId = QString()) const;

    /**
     * Builds a small JavaScript snippet that updates the preferred video capture
     * device inside an already-loaded document without requiring a reload.
     */
    Q_INVOKABLE QString preferredVideoDeviceRuntimeUpdateScript(const QString &deviceId = QString()) const;

    qint64 currentPid() const;
    QString tabDragServerName() const;
    bool tabDragActive() const { return m_tabDragActive; }

    /**
     * Pulls the latest shared cookie and localStorage ledger changes into this
     * process immediately (used before restoring a tab transferred across windows).
     */
    Q_INVOKABLE void pullSharedState(bool incognito = false);

    /**
     * Captures a live WebEngineView's url, title, icon, zoom, scroll position,
     * and back/forward navigation history entries without triggering unsafe
     * QDataStream deserialization.
     */
    Q_INVOKABLE QVariantMap captureWebViewState(QObject *webviewObject) const;

    /**
     * Clears the native QtWebEngine back/forward history items on a view while
     * preserving the current page entry.
     */
    Q_INVOKABLE void clearWebViewHistory(QObject *webviewObject) const;

    /**
     * Builds an ApplicationWorld DocumentCreation UserScript that seeds
     * restored sessionStorage entries for the origin of targetUrl.
     */
    Q_INVOKABLE QString buildSessionStoragePreloadScript(const QUrl &url, const QVariantMap &sessionStorageByOrigin) const;

    /**
     * Executes an OS-level QDrag operation carrying encoded tab drag payload
     * under both mimeType and "application/x-morph-browser-tab".
     */
    Q_INVOKABLE int execTabDrag(QObject *sourceItem,
                                const QString &mimeType,
                                const QVariantMap &payload,
                                const QString &title = QString(),
                                const QUrl &iconSource = QUrl(),
                                const QString &previewUrl = QString(),
                                const QSizeF &previewSize = QSizeF(),
                                int previewTopCrop = 0,
                                int previewBorderWidth = 0);

    /**
     * Decodes a QByteArray/ArrayBuffer or QString MIME payload captured from
     * a QML DropArea event into a tab drag metadata map.
     */
    Q_INVOKABLE QVariantMap parseTabDragData(const QVariant &data) const;

    /**
     * Starts listening on the per-process tab-transfer QLocalServer socket and
     * returns the full socket path.
     */
    Q_INVOKABLE QString ensureTabTransferServer();

    /**
     * Sends the exported tab state JSON back to the requesting window process
     * after handling tabExportRequested().
     */
    Q_INVOKABLE void completeTabExportRequest(const QString &requestId, const QVariantMap &state);

    /**
     * Synchronously requests an open source window process to flush shared
     * state and capture the latest live tab state before restoring it locally.
     */
    Q_INVOKABLE QVariantMap requestCrossProcessTabTransfer(const QString &serverName,
                                                          const QString &sourceWindowId,
                                                          const QString &tabUniqueId,
                                                          int tabIndex);

    /**
     * Notifies the source window process that the transferred tab has been
     * restored and committed locally so it can close the moved source tab.
     */
    Q_INVOKABLE bool confirmCrossProcessTabTransfer(const QString &serverName,
                                                    const QString &sourceWindowId,
                                                    const QString &tabUniqueId,
                                                    int tabIndex);

    /**
     * Writes tabState to a temporary 0600 handoff file and spawns an
     * independent browser window process to restore it immediately.
     */
    Q_INVOKABLE bool openNewWindowWithTabState(const QVariantMap &tabState, bool incognito = false);

    /**
     * Parks an already-live hosted tab inside morph-tab-host and spawns an
     * independent browser window process to attach it without reloading.
     */
    Q_INVOKABLE bool openNewWindowWithTabAttach(qulonglong tabId, const QVariantMap &tabState, bool incognito = false);

    /**
     * Reads and immediately deletes a one-shot tab handoff file created by
     * openNewWindowWithTabState().
     */
    Q_INVOKABLE QVariantMap consumeTabHandoffFile(const QString &filePath);

    /**
     * Returns true when OS-level QDrag::exec should be bypassed in favor of an
     * in-window overlay drag & cross-window IPC target picker (required on
     * Lomiri/Mir Wayland where wl_data_device.start_drag crashes clients/shell).
     */
    Q_INVOKABLE bool prefersOverlayTabDrag() const;

    /**
     * Registers or refreshes an active browser window so other windows can
     * discover it as a compatible tab-drop target over local IPC.
     */
    Q_INVOKABLE void registerTabDropWindow(const QString &windowId,
                                           bool incognito,
                                           const QString &activeTabTitle,
                                           int tabCount,
                                           const QStringList &tabTitles = QStringList());

    /**
     * Unregisters a closing or hidden browser window from drop target discovery.
     */
    Q_INVOKABLE void unregisterTabDropWindow(const QString &windowId);

    /**
     * Lists active compatible drop-target windows matching @p incognito while
     * excluding @p excludeWindowId.
     */
    Q_INVOKABLE QVariantList listTabTransferTargets(const QString &excludeWindowId, bool incognito);

    /**
     * Pushes an exported tab state directly to a target window (same-process or
     * over QLocalSocket) and waits for 2-phase commit acknowledgement.
     */
    Q_INVOKABLE bool pushTabToTransferTarget(const QString &targetServerName,
                                              const QString &targetWindowId,
                                              const QVariantMap &tabState,
                                              int insertIndex = -1);

    /**
     * Replies to a pending remoteTabDropRequested() event once the target
     * window has restored (or rejected) the dropped tab state.
     */
    Q_INVOKABLE void respondRemoteTabDrop(const QString &requestId,
                                          bool accepted,
                                          const QString &error = QString());

    /**
     * Snapshots and hands off any browser-owned clipboard content to a
     * lightweight Wayland clipboard holder before the browser window closes.
     */
    Q_INVOKABLE void persistClipboardBeforeClose();

    /**
     * Returns true when Qt reports at least one mouse or touchpad pointer device.
     */
    Q_INVOKABLE bool hasPointerDevice() const;

    /**
     * Returns true when the current host environment is detected as a desktop
     * (PC, laptop, VM, or docked convergence setup), and false for mobile
     * phones/touch-only tablets.
     */
    bool defaultDesktopMode() const;
    bool accelerated2dCanvasEnabled() const;

    /**
     * Returns true if the persistent QSettings store already contains an
     * explicit setDesktopMode key.
     */
    Q_INVOKABLE bool hasSavedDesktopModeSetting() const;

    /**
     * Performs an asynchronous TLS handshake to inspect the X.509 certificate chain
     * and TLS session parameters for the given HTTPS URL. Emits
     * certificateDetailsReady(requestId, details) upon completion.
     */
    Q_INVOKABLE QString inspectHttpsCertificate(const QUrl &url);

    /**
     * Parses a PEM-encoded X.509 certificate into a structured QVariantMap
     * (subject, issuer, validity, serial, public key, fingerprints, SANs).
     */
    Q_INVOKABLE QVariantMap parseCertificatePem(const QString &pem) const;

    /**
     * Allocates a unique, filesystem-safe PDF destination path inside the
     * downloads directory (creating it if needed) and returns a map with
     * "directory", "fileName", and "filePath".
     */
    Q_INVOKABLE QVariantMap allocatePdfSaveTarget(const QString &suggestedTitle,
                                                  const QUrl &pageUrl = QUrl(),
                                                  const QString &preferredDir = QString()) const;

    /**
     * Returns the size in bytes of an existing local file, or 0 if missing.
     */
    Q_INVOKABLE qint64 fileSize(const QString &filePath) const;

    /**
     * Removes a local file by filesystem path.
     */
    Q_INVOKABLE bool removeLocalFile(const QString &filePath) const;

    /**
     * Lists available system/CUPS printers. Each entry contains:
     * "name", "description", "location", "makeAndModel", "isDefault", "state".
     */
    Q_INVOKABLE QVariantList listPrinters() const;

    /**
     * Submits a PDF file to a system/CUPS printer with optional job settings
     * ("copies", "pageSize", "landscape", "pageRanges", "duplex").
     * Returns { "ok": bool, "jobId": int, "error": QString }.
     */
    Q_INVOKABLE QVariantMap printPdfFileToPrinter(const QString &printerName,
                                                  const QString &pdfPath,
                                                  const QString &jobTitle = QString(),
                                                  const QVariantMap &options = QVariantMap()) const;

    /**
     * Renders selected webpage HTML/plain text cleanly into a paginated PDF
     * file with the requested paper size and orientation (for Print Selection).
     */
    Q_INVOKABLE bool renderSelectionToPdf(const QString &filePath,
                                          const QString &selectedHtml,
                                          const QString &selectedText,
                                          const QString &pageTitle = QString(),
                                          const QString &pageUrl = QString(),
                                          const QString &pageSizeName = QStringLiteral("A4"),
                                          bool landscape = false) const;

    /**
     * Allocates a unique temporary PDF path inside <CacheLocation>/pdf_tmp.
     */
    Q_INVOKABLE QString createTempPrintPdfPath() const;

    /**
     * Asynchronously rasterizes pages of a local PDF file to PNG images inside
     * a temporary directory under <CacheLocation>/pdf_tmp and emits
     * pdfPreviewReady(...) when finished. Returns a unique requestId (or empty
     * string if pdfPath is invalid).
     */
    Q_INVOKABLE QString renderPdfPreviewAsync(const QString &pdfPath,
                                              int dpi = 110,
                                              int maxPages = 30);

    /**
     * Cancels an in-flight renderPdfPreviewAsync() job and removes its temp dir.
     */
    Q_INVOKABLE bool cancelPdfPreview(const QString &requestId);

    /**
     * Safely removes a temporary preview directory inside <CacheLocation>/pdf_tmp.
     */
    Q_INVOKABLE bool removeLocalDirectory(const QString &dirPath) const;

    /**
     * Parses a user-entered page range specification (e.g. "1-3, 5") against
     * totalPages. Returns { "valid": bool, "pages": QVariantList, "error": QString }.
     */
    Q_INVOKABLE QVariantMap parsePageRanges(const QString &rangesText,
                                            int totalPages) const;

    /**
     * Extracts a subset of 1-based pages (comma/range list, e.g. "1,3-4") from
     * srcPdfPath into dstPdfPath using Ghostscript pdfwrite.
     */
    Q_INVOKABLE bool extractPdfPages(const QString &srcPdfPath,
                                     const QString &dstPdfPath,
                                     const QString &pageListSpec) const;

    /**
     * Converts a file:// QUrl to a local filesystem path (empty for non-local URLs).
     */
    Q_INVOKABLE QString localFilePathFromUrl(const QUrl &url) const;

    /**
     * Safely copies a local file to dstPath (atomically replacing dstPath).
     */
    Q_INVOKABLE bool copyLocalFile(const QString &srcPath, const QString &dstPath) const;

    /**
     * Decodes base64 data and atomically writes it to filePath.
     */
    Q_INVOKABLE bool writeBase64File(const QString &filePath, const QString &base64Data) const;

    /**
     * Opens a native Save File dialog for choosing a PDF output path.
     */
    Q_INVOKABLE QString choosePdfSaveFile(const QString &suggestedPath) const;

    /**
     * Prepares metadata (title, mode flags, starting directory, sidebar
     * shortcuts, and parsed name filters) for the in-window QML WebFileDialog.
     */
    Q_INVOKABLE QVariantMap prepareWebFileDialog(int mode,
                                                 const QString &defaultFileName = QString(),
                                                 const QStringList &acceptedMimeTypes = QStringList()) const;

    /**
     * Lists directory entries for the in-window QML WebFileDialog.
     */
    Q_INVOKABLE QVariantMap listDirectoryEntries(const QString &dirPath,
                                                 const QStringList &globFilters = QStringList(),
                                                 bool directoriesOnly = false,
                                                 bool showHidden = false,
                                                 const QString &sortBy = QStringLiteral("name"),
                                                 bool sortDescending = false) const;

    /**
     * Creates a new subdirectory inside parentDir and returns its clean path
     * on success (empty string on failure).
     */
    Q_INVOKABLE QString createSubdirectory(const QString &parentDir,
                                           const QString &folderName) const;

    /**
     * Resolves and validates the final selection from the in-window
     * WebFileDialog, remembers the last visited directory, and expands
     * multi-folder uploads recursively for Chromium's FilePickerController.
     */
    Q_INVOKABLE QStringList resolveWebFileDialogSelection(int mode,
                                                          const QString &currentDir,
                                                          const QStringList &selectedPaths,
                                                          const QString &typedInput = QString());

    /**
     * Opens an asynchronous desktop QFileDialog for a web page file or folder
     * chooser request (mode matches FileDialogRequest.FileMode:
     * 0=Open, 1=OpenMultiple, 2=UploadFolder, 3=Save).
     * Returns a non-empty requestId on success (completing via
     * webFileDialogFinished), or an empty string if QApplication is unavailable.
     */
    Q_INVOKABLE QString openWebFileDialog(int mode,
                                          const QString &defaultFileName = QString(),
                                          const QStringList &acceptedMimeTypes = QStringList(),
                                          QObject *parentWindow = nullptr);

    /**
     * Cancels and closes an active asynchronous web file dialog started via
     * openWebFileDialog().
     */
    Q_INVOKABLE void cancelWebFileDialog(const QString &requestId);

    /**
     * Resolves and sanitizes a destination PDF path inside directory for fileName.
     * Returns { "directory": QString, "fileName": QString, "filePath": QString }.
     */
    Q_INVOKABLE QVariantMap resolvePdfDestinationPath(const QString &directory,
                                                      const QString &fileName) const;

    Q_INVOKABLE void sendWheelEventAt(QObject *targetItem,
                                      double x, double y,
                                      double pixelX, double pixelY,
                                      int angleX, int angleY);
    Q_INVOKABLE void setAutoscrollCursor(int shape);
    Q_INVOKABLE void clearAutoscrollCursor();

    static QStringList buildNewWindowArguments(const QUrl &url,
                                               bool incognito,
                                               const QString &handoffFile = QString(),
                                               qulonglong attachTabId = 0);
    static QProcessEnvironment buildNewWindowEnvironment(const QProcessEnvironment &baseEnv);

    double currentZoomFactor() const { return s_currentZoomFactor; }
    void setCurrentZoomFactor(double factor) {
        if (s_currentZoomFactor != factor) {
            s_currentZoomFactor = factor;
            emit currentZoomFactorChanged();
        }
    }

    bool desktopMode() const { return s_desktopMode; }
    void setDesktopMode(bool dm) {
        s_desktopModeExplicitlySet = true;
        if (s_desktopMode != dm) {
            s_desktopMode = dm;
            emit desktopModeChanged();
        }
    }

    static double s_currentZoomFactor;
    static bool s_desktopMode;
    static bool s_desktopModeExplicitlySet;
    static bool s_sendingSyntheticWheel;

signals:
    void currentZoomFactorChanged();
    void desktopModeChanged();
    void localStorageOriginUpdated(const QString &origin,
                                   const QString &upsertsJson,
                                   const QString &deletedKeysJson,
                                   bool fullClear);
    void incognitoLocalStorageOriginUpdated(const QString &origin,
                                            const QString &upsertsJson,
                                            const QString &deletedKeysJson,
                                            bool fullClear);
    void closedTabsChanged();
    void defaultBrowserChanged();
    void systemSiteShortcutsChanged();
    void tabDragActiveChanged();
    void tabExportRequested(const QString &requestId,
                            const QString &windowId,
                            const QString &tabUniqueId,
                            int tabIndex);
    void tabTransferCommitted(const QString &windowId,
                              const QString &tabUniqueId,
                              int tabIndex);
    void remoteTabDropRequested(const QString &requestId,
                                const QString &windowId,
                                const QVariantMap &tabState,
                                int insertIndex);
    void certificateDetailsReady(const QString &requestId,
                                 const QVariantMap &details);
    void webFileDialogFinished(const QString &requestId,
                               bool accepted,
                               const QStringList &files);
    void pdfPreviewReady(const QString &requestId,
                         bool ok,
                         const QStringList &pageImageUrls,
                         int totalPages,
                         const QString &previewDir,
                         const QString &error);
    void defaultVideoCaptureDeviceChanged();

private:
    struct ActivePdfPreview {
        QPointer<QProcess> process;
        QString previewDir;
        int maxPages = 30;
        int parsedTotalPages = 0;
    };
    struct TabDropWindowInfo {
        QString windowId;
        bool incognito = false;
        QString activeTabTitle;
        int tabCount = 0;
        QStringList tabTitles;
    };
    bool launchNewWindowProcess(const QStringList &arguments, qint64 *pidOut = nullptr);
    Morph::SharedLocalStorageSync *lsSyncForMode(bool incognito) const;

    Morph::SharedCookieSync *m_cookieSync = nullptr;
    Morph::SharedLocalStorageSync *m_localStorageSync = nullptr;
    Morph::SharedCookieSync *m_incognitoCookieSync = nullptr;
    Morph::SharedLocalStorageSync *m_incognitoLocalStorageSync = nullptr;
    Morph::IncognitoSessionGuard m_incognitoGuard;
    QLocalServer *m_tabTransferServer = nullptr;
    QString m_tabTransferServerPath;
    QHash<QString, QLocalSocket *> m_pendingExportSockets;
    QHash<QString, QLocalSocket *> m_pendingDropSockets;
    QHash<QString, bool> m_pendingInProcessDrops;
    QHash<QString, TabDropWindowInfo> m_registeredDropWindows;
    QHash<QString, QPointer<QFileDialog>> m_activeWebFileDialogs;
    QHash<QString, ActivePdfPreview> m_activePdfPreviews;
    QString m_lastWebFileDialogDir;
    QString m_defaultVideoCaptureDevice;
    bool m_tabDragActive = false;
    mutable bool m_hasDefaultBrowserSnapshot = false;
    mutable bool m_lastIsDefaultBrowser = false;
    mutable QString m_lastDefaultBrowserName;
};

#endif // __BROWSER_UTILS_H__
