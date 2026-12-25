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

#ifndef __TABHOST_CLIENT_H__
#define __TABHOST_CLIENT_H__

#include "tabhost-ipc.h"

#include <QHash>
#include <QImage>
#include <QJSValue>
#include <QLocalSocket>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QQuickImageProvider>
#include <QSocketNotifier>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class QQmlEngine;
class RemoteTabViewport;

struct FaviconCacheStore {
    QMutex mutex;
    QHash<QString, QImage> cache;
};

class RemoteFaviconProvider : public QQuickImageProvider
{
public:
    explicit RemoteFaviconProvider(std::shared_ptr<FaviconCacheStore> store = nullptr);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
    void storeImage(const QString &iconUrl, const QImage &image);
    static QString normalizeKey(const QString &id);

private:
    std::shared_ptr<FaviconCacheStore> m_store;
};

struct SharedShmMapping {
    ~SharedShmMapping();

    int fd = -1;
    void *base = nullptr;
    size_t bytes = 0;
    uint32_t generation = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    double dpr = 1.0;
};

class TabHostClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled CONSTANT)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)

public:
    explicit TabHostClient(QObject *parent = nullptr);
    ~TabHostClient() override;

    static TabHostClient *instance();
    static void setGlobalEnabled(bool enabled);
    static bool isGlobalEnabled();
    static void setPreferredCdpPort(int port);
    static int preferredCdpPort();

    bool enabled() const;
    bool connected() const;

    RemoteFaviconProvider *faviconProvider() const;
    RemoteFaviconProvider *takeOrAttachFaviconProvider(QQmlEngine *engine);
    QImage cachedFavicon(const QUrl &iconUrl) const;

    Q_INVOKABLE bool ensureConnected(const QString &windowId = QString(), int width = 1280, int height = 720, double dpr = 1.0);
    Q_INVOKABLE qulonglong createTab(const QVariantMap &params);
    Q_INVOKABLE QVariantMap attachTab(qulonglong tabId, bool makeActive = true);
    Q_INVOKABLE bool parkTab(qulonglong tabId, qint64 targetPid, const QString &targetWindowHint = QString());
    Q_INVOKABLE bool transferTab(qulonglong tabId, const QString &targetWindowId, int insertIndex = -1, bool makeActive = true);
    Q_INVOKABLE void setActiveTab(qulonglong tabId);
    Q_INVOKABLE void closeTab(qulonglong tabId);

    Q_INVOKABLE void setTabUrl(qulonglong tabId, const QUrl &url);
    Q_INVOKABLE void setTabDesktopMode(qulonglong tabId, bool desktopMode);
    Q_INVOKABLE void setTabZoomFactor(qulonglong tabId, double zoomFactor);
    Q_INVOKABLE void reload(qulonglong tabId);
    Q_INVOKABLE void reloadAndBypassCache(qulonglong tabId);
    Q_INVOKABLE void stop(qulonglong tabId);
    Q_INVOKABLE void goBack(qulonglong tabId);
    Q_INVOKABLE void goForward(qulonglong tabId);
    Q_INVOKABLE void goBackOrForward(qulonglong tabId, int offset);
    Q_INVOKABLE void runJavaScript(qulonglong tabId, const QString &code, const QJSValue &callback = QJSValue());
    Q_INVOKABLE void findText(qulonglong tabId, const QString &text, int flags = 0);
    Q_INVOKABLE void triggerWebAction(qulonglong tabId, int action);
    Q_INVOKABLE void moveSelectionBoundary(qulonglong tabId, bool isStart, double cssX, double cssY);
    Q_INVOKABLE void clearPageSelection(qulonglong tabId);
    Q_INVOKABLE void syncSelectionGeometry(qulonglong tabId);
    Q_INVOKABLE void resetCertificateError(qulonglong tabId);
    Q_INVOKABLE void respondDialog(qulonglong tabId, const QString &kind, int dialogId, bool accepted, const QVariantMap &payload = QVariantMap());
    Q_INVOKABLE void fullScreenCancelled(qulonglong tabId);
    Q_INVOKABLE void printToPdf(qulonglong tabId, const QString &filePath, int pageSizeId = -1, int orientation = -1);
    Q_INVOKABLE void findOpenSearchDescriptors(qulonglong tabId, const QJSValue &callback);
    Q_INVOKABLE void setGlobalConfig(const QVariantMap &cfg);
    Q_INVOKABLE QVariantList listAllPermissions();
    Q_INVOKABLE void resetSitePermission(const QString &origin, int permissionType);
    Q_INVOKABLE void deleteAllCookies();
    Q_INVOKABLE void downloadAction(int downloadId, const QString &action, const QString &directory = QString(), const QString &fileName = QString());
    Q_INVOKABLE void applyAutofillSuggestion(qulonglong tabId, const QString &kind, const QString &entryId, const QString &fieldId);

    void sendShmInputPacket(Morph::TabHostIpc::ShmPacket pkt);
    void sendRpcMessage(const QVariantMap &msg);
    void registerViewport(qulonglong tabId, RemoteTabViewport *vp);
    void unregisterViewport(qulonglong tabId, RemoteTabViewport *vp);
    std::shared_ptr<SharedShmMapping> currentShmMapping() const;

Q_SIGNALS:
    void connectedChanged();
    void tabStateChanged(qulonglong tabId, const QVariantMap &state);
    void tabFaviconUpdated(qulonglong tabId, const QUrl &iconUrl);
    void selectionStateChanged(qulonglong tabId, const QVariantMap &selection);
    void inputMethodStateChanged(qulonglong tabId, const QVariantMap &imState);
    void tooltipRequested(qulonglong tabId, const QVariantMap &tooltip);
    void autofillSuggestionsChanged(qulonglong tabId, const QVariantMap &payload);
    void autofillSavePromptRequested(qulonglong tabId, const QVariantMap &payload);
    void linkHovered(qulonglong tabId, const QString &hoveredUrl);
    void cursorShapeChanged(qulonglong tabId, int cursorShape);
    void loadingChanged(qulonglong tabId, const QVariantMap &loadInfo);
    void dialogRequested(qulonglong tabId, const QString &kind, const QVariantMap &payload);
    void findFinished(qulonglong tabId, const QString &text, int activeMatch, int numberOfMatches);
    void contextMenuRequested(qulonglong tabId, const QVariantMap &payload);
    void fullscreenRequested(qulonglong tabId, bool toggleOn);
    void windowCloseRequested(qulonglong tabId);
    void customSchemeRequested(qulonglong tabId, const QVariantMap &payload);
    void pdfPrintingFinished(qulonglong tabId, const QString &filePath, bool success);
    void printRequested(qulonglong tabId);
    void newWindowRequested(qulonglong parentTabId, const QVariantMap &payload);
    void remoteTabAttached(qulonglong tabId, int insertIndex, bool makeActive, const QVariantMap &state);
    void downloadRequested(const QVariantMap &payload);
    void downloadUpdated(const QVariantMap &payload);
    void jsResultReceived(qulonglong tabId, qulonglong callbackId, const QVariant &result);

private:
    bool spawnTabHostDaemon();
    bool connectRpcAndHandshake(const QString &windowId, int width, int height, double dpr);
    void connectShmSocket();
    QVariantMap sendSyncRpc(QVariantMap msg, int timeoutMs = 4000);
    void handleRpcReadyRead();
    void handleRpcDisconnected();
    void drainRpcMessages(bool deferEvents = false);
    void flushDeferredEvents();
    void dispatchEventMessage(const QVariantMap &msg);
    void handleShmReadyRead();
    void closeShmSocket();

    std::shared_ptr<FaviconCacheStore> m_faviconStore;
    QQmlEngine *m_jsEngine = nullptr;
    QLocalSocket *m_rpcSock = nullptr;
    QByteArray m_rpcBuf;
    int m_shmFd = -1;
    QSocketNotifier *m_shmNotifier = nullptr;

    QString m_windowId;
    quint64 m_clientId = 0;
    quint64 m_nextReqId = 1;
    quint64 m_nextCbId = 1;
    bool m_connected = false;
    bool m_insideSyncRpc = false;

    QHash<QString, QVariantMap> m_syncReplies;
    QList<QVariantMap> m_deferredEvents;
    bool m_deferredFlushScheduled = false;

    QHash<quint64, QJSValue> m_jsCallbacks;
    QHash<QString, QJSValue> m_openSearchCallbacks;
    QHash<qulonglong, RemoteTabViewport *> m_viewports;

    mutable QMutex m_shmMutex;
    std::shared_ptr<SharedShmMapping> m_shmMapping;
};

#endif // __TABHOST_CLIENT_H__
