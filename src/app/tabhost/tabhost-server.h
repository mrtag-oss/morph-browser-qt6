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

#ifndef __TABHOST_SERVER_H__
#define __TABHOST_SERVER_H__

#include "tabhost-ipc.h"
#include "device-mode-utils.h"
#include "reparenter.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QPointF>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class QTcpServer;

class TabHostServer : public QObject
{
    Q_OBJECT

public:
    explicit TabHostServer(int lockFd, QObject *parent = nullptr);
    ~TabHostServer() override;

    bool start();
    void initiateShutdown();

    Q_INVOKABLE void notifyTabState(quint64 tabId, const QVariantMap &state);
    Q_INVOKABLE void notifySelectionState(quint64 tabId, const QVariantMap &selection);
    Q_INVOKABLE void notifyInputMethodState(quint64 tabId, const QVariantMap &imState);
    Q_INVOKABLE void notifyTooltipRequested(quint64 tabId, const QVariantMap &tooltip);
    Q_INVOKABLE void notifyAutofillSuggestions(quint64 tabId, const QVariantMap &payload);
    Q_INVOKABLE void notifyAutofillSavePrompt(quint64 tabId, const QVariantMap &payload);
    Q_INVOKABLE void notifyLinkHovered(quint64 tabId, const QString &hoveredUrl);
    Q_INVOKABLE void notifyLoadingChanged(quint64 tabId, const QVariantMap &loadInfo);
    Q_INVOKABLE void notifyJsResult(quint64 tabId, quint64 callbackId, const QVariant &result);
    Q_INVOKABLE void notifyDialogRequest(quint64 tabId, const QString &kind, const QVariantMap &payload);
    Q_INVOKABLE void notifyFindFinished(quint64 tabId, const QString &text, int activeMatch, int numberOfMatches);
    Q_INVOKABLE void notifyContextMenu(quint64 tabId, const QVariantMap &payload);
    Q_INVOKABLE void notifyFullscreenRequested(quint64 tabId, bool toggleOn);
    Q_INVOKABLE void notifyWindowCloseRequested(quint64 tabId);
    Q_INVOKABLE void notifyCustomSchemeRequested(quint64 tabId, const QVariantMap &payload);
    Q_INVOKABLE void notifyPdfPrintingFinished(quint64 tabId, const QString &filePath, bool success);
    Q_INVOKABLE void notifyPrintRequested(quint64 tabId);
    Q_INVOKABLE void notifyFindOpenSearchResult(quint64 tabId, const QString &requestId, const QVariant &result);
    Q_INVOKABLE void notifyDownloadRequested(const QVariantMap &payload);
    Q_INVOKABLE void notifyDownloadUpdated(const QVariantMap &payload);
    Q_INVOKABLE void notifyClipboardText(quint64 tabId, const QString &text);
    Q_INVOKABLE void resolveFavicon(quint64 tabId, const QUrl &iconUrl);
    Q_INVOKABLE quint64 allocateNewWindowTab(quint64 parentTabId, const QVariantMap &info, QObject *rawTargetContainerOut = nullptr);
    Q_INVOKABLE QObject *createNewWindowHostTab(quint64 parentTabId, const QVariantMap &info);
    Q_INVOKABLE bool globalDesktopMode() const { return m_globalDesktopMode; }
    Q_INVOKABLE bool globalMobileSelection() const { return m_globalMobileSelection; }
    Q_INVOKABLE QString customUserAgent() const { return m_customUserAgent; }
    Q_INVOKABLE QString defaultVideoDevice() const { return m_defaultVideoDevice; }
    Q_INVOKABLE void broadcastJavaScript(const QString &code);
    Q_INVOKABLE QVariantMap extractDesktopMediaLists(QObject *screensModelObj, QObject *windowsModelObj) const;
    Q_INVOKABLE void watchDesktopMediaModels(quint64 tabId, int dialogId, QObject *screensModelObj, QObject *windowsModelObj);
    Q_INVOKABLE void unwatchDesktopMediaModels(int dialogId);
    Q_INVOKABLE QString appDataLocation() const;

Q_SIGNALS:
    void globalDesktopModeChanged();
    void globalMobileSelectionChanged();
    void customUserAgentChanged();
    void defaultVideoDeviceChanged();

private:
    struct ClientSession {
        quint64 clientId = 0;
        qint64 pid = 0;
        QString windowId;
        QLocalSocket *rpcSock = nullptr;
        QByteArray rpcBuf;
        int shmFd = -1;
        QSocketNotifier *shmNotifier = nullptr;
        QString clipboardText;

        std::unique_ptr<QQuickRenderControl> rc;
        std::unique_ptr<QQuickWindow> window;
        std::unique_ptr<QOpenGLFramebufferObject> fbo;
        QQuickItem *slotContainer = nullptr;

        int memfd = -1;
        void *shmBase = nullptr;
        size_t shmBytes = 0;
        uint32_t generation = 0;
        bool memfdSent = false;
        int lastPublishedSlot = -1;

        int width = 1280;
        int height = 720;
        double dpr = 1.0;
        quint64 activeTabId = 0;
        bool renderScheduled = false;
        bool hasFocus = false;
        bool wheelGestureActive = false;
        QPointF lastHoverPos{-1.0, -1.0};
        QPointF lastMousePos{0.0, 0.0};
        Qt::MouseButtons pressedButtons = Qt::NoButton;
        Qt::KeyboardModifiers pressedModifierKeys = Qt::NoModifier;
        int lastCursorShape = 0; // Qt::ArrowCursor
        bool cursorSyncScheduled = false;
        int cdpPort = 0;
        QTcpServer *cdpProxy = nullptr;
    };

    struct TabRecord {
        quint64 tabId = 0;
        QPointer<QQuickItem> hostTabItem;
        QPointer<QObject> hostWebView;
        quint64 ownerClientId = 0;
        QString ownerWindowId;
        bool incognito = false;
        bool parked = false;
        qint64 parkTargetPid = 0;
        qint64 parkDeadlineMs = 0;
        int iconVersion = 0;
        QVariantMap cachedState;
    };

    bool initOpenGLAndQml();
    bool ensureSlotResources(ClientSession *session);
    void releaseSlotShm(ClientSession *session);
    void scheduleRender(ClientSession *session);
    void renderSessionNow(quint64 clientId);
    void scheduleParkingRender();
    void renderParkingNow();

    void handleNewRpcConnection();
    void handleRpcReadyRead(quint64 clientId);
    void handleRpcDisconnected(quint64 clientId);
    void handleRpcMessage(ClientSession *session, const QVariantMap &msg);
    void sendRpc(ClientSession *session, const QVariantMap &msg);
    void sendRpcToOwner(quint64 tabId, const QVariantMap &msg);

    void handleNewShmConnection();
    void handleShmReadyRead(int fd);
    void dispatchShmInputPacket(ClientSession *session, const Morph::TabHostIpc::ShmPacket &pkt);
    quint64 nextInputTimestampMs() const;
    void releaseStuckInputs(ClientSession *session, bool releaseMouse, bool releaseKeys);
    void syncCursorShapeIfChanged(ClientSession *session);
    void scheduleCursorSync(quint64 clientId);

    void activateTabInClient(ClientSession *session, quint64 tabId);
    void parkTabInternal(TabRecord *tab, qint64 targetPid, const QString &targetWindowHint);
    void closeTabInternal(quint64 tabId);
    bool hasAnyIncognitoTab() const;
    void maybeResetIncognitoContext();
    void detachSession(quint64 clientId);
    void cleanupOrphanCheck();
    void checkIdleShutdown();
    void sendInitialTabSnapshot(ClientSession *session, TabRecord *tab);
    ClientSession *findSessionByWindowId(const QString &windowId) const;
    ClientSession *pickPrimarySession() const;
    ClientSession *resolveDownloadTarget(quint64 tabId, quint64 fallbackClientId, bool incognito) const;
    void destroySlotAndShutdown();
    void setupCdpProxy(ClientSession *session, int listenPort);
    void teardownCdpProxy(ClientSession *session);
    void pollCdpTargets();
    void mapCdpTargetsFromJson(const QJsonArray &arr);

    int m_lockFd = -1;
    int m_primaryCdpPort = 0;
    bool m_incognitoDirty = false;
    bool m_applyingClientClipboard = false;
    QHash<QString, quint64> m_cdpTargetToTabId;
    QHash<int, quint64> m_downloadToTabId;
    QHash<int, quint64> m_downloadToClientId;
    std::unique_ptr<QOpenGLContext> m_gl;
    std::unique_ptr<QOffscreenSurface> m_offscreenSurface;

    QQmlEngine *m_engine = nullptr;
    Reparenter m_reparenter;
    std::unique_ptr<QQuickRenderControl> m_parkingRc;
    std::unique_ptr<QQuickWindow> m_parkingWindow;
    std::unique_ptr<QOpenGLFramebufferObject> m_parkingFbo;
    QPointer<QQuickItem> m_hostRootItem;
    QPointer<QQuickItem> m_parkingContainer;
    QQmlComponent *m_hostTabComponent = nullptr;
    bool m_parkingRenderScheduled = false;

    QLocalServer *m_rpcServer = nullptr;
    int m_shmListenFd = -1;
    QSocketNotifier *m_shmAcceptNotifier = nullptr;
    QString m_rpcPath;
    QString m_shmPath;

    quint64 m_nextClientId = 1;
    quint64 m_nextTabId = 1;
    QHash<quint64, std::shared_ptr<ClientSession>> m_clients;
    QHash<int, quint64> m_shmFdToClientId;
    QList<int> m_pendingShmFds;
    QHash<int, QSocketNotifier *> m_pendingShmNotifiers;
    QHash<quint64, TabRecord> m_tabs;

    QTimer m_watchdogTimer;
    QTimer m_idleShutdownTimer;
    QElapsedTimer m_inputClock;
    bool m_hasHadClient = false;
    bool m_shuttingDown = false;
    bool m_globalDesktopMode = Morph::detectCurrentDesktopEnvironment();
    bool m_globalMobileSelection = false;
    QString m_customUserAgent;
    QString m_defaultVideoDevice;
    QHash<int, QList<QMetaObject::Connection>> m_desktopMediaWatchers;
};

#endif // __TABHOST_SERVER_H__
