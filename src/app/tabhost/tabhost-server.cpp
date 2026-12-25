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

#include "tabhost-server.h"
#include "autofill-store.h"
#include "browser-utils.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFocusEvent>
#include <QHostAddress>
#include <QHoverEvent>
#include <QInputMethodEvent>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMouseEvent>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QQmlContext>
#include <QQuickGraphicsDevice>
#include <QQuickImageProvider>
#include <QQuickRenderTarget>
#include <QQuickTextureFactory>
#include <QSet>
#include <QSharedPointer>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QWheelEvent>
#include <QtWebEngineCore/QWebEngineProfile>

#include <GL/gl.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace Morph;

namespace {

int pickWriteBufferSlot(TabHostIpc::ShmControlHeader *hdr, int lastPublished) {
  const int reading = hdr->readingSlot.load(std::memory_order_acquire);
  for (int i = 0; i < static_cast<int>(TabHostIpc::SHM_BUFFER_COUNT); ++i) {
    if (i != lastPublished && i != reading) {
      return i;
    }
  }
  return (lastPublished + 1) % static_cast<int>(TabHostIpc::SHM_BUFFER_COUNT);
}

QString resolveTabHostDataDirectory() {
  const QString envDir = qEnvironmentVariable("MORPH_BROWSER_DIR");
  if (!envDir.isEmpty() &&
      QFile::exists(envDir + QStringLiteral("/tabhost/HostRoot.qml"))) {
    return QDir::cleanPath(envDir);
  }
  const QString exeDir = QCoreApplication::applicationDirPath();
  const QStringList candidates = {
      exeDir + QStringLiteral("/.."),
      exeDir + QStringLiteral("/../share/morph-browser"),
      QStringLiteral("/usr/share/morph-browser"),
  };
  for (const QString &cand : candidates) {
    if (QFile::exists(cand + QStringLiteral("/tabhost/HostRoot.qml"))) {
      return QDir::cleanPath(cand);
    }
  }
  return QString();
}

} // namespace

TabHostServer::TabHostServer(int lockFd, QObject *parent)
    : QObject(parent), m_lockFd(lockFd) {
  m_inputClock.start();
  m_watchdogTimer.setInterval(500);
  connect(&m_watchdogTimer, &QTimer::timeout, this,
          &TabHostServer::cleanupOrphanCheck);

  m_idleShutdownTimer.setSingleShot(true);
  m_idleShutdownTimer.setInterval(200);
  connect(&m_idleShutdownTimer, &QTimer::timeout, this,
          &TabHostServer::checkIdleShutdown);
}

TabHostServer::~TabHostServer() { initiateShutdown(); }

QString TabHostServer::appDataLocation() const {
  return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

bool TabHostServer::start() {
  m_primaryCdpPort =
      qEnvironmentVariableIntValue("QTWEBENGINE_REMOTE_DEBUGGING");
  if (!initOpenGLAndQml()) {
    return false;
  }

  m_rpcPath = TabHostIpc::rpcSocketPath();
  m_shmPath = TabHostIpc::shmSocketPath();

  m_rpcServer = new QLocalServer(this);
  m_rpcServer->setSocketOptions(QLocalServer::UserAccessOption);
  QLocalServer::removeServer(m_rpcPath);
  if (!m_rpcServer->listen(m_rpcPath)) {
    qWarning() << "morph-tab-host: failed to listen on RPC socket" << m_rpcPath
               << m_rpcServer->errorString();
    return false;
  }
  connect(m_rpcServer, &QLocalServer::newConnection, this,
          &TabHostServer::handleNewRpcConnection);

  m_shmListenFd = TabHostIpc::createSeqPacketServer(m_shmPath);
  if (m_shmListenFd < 0) {
    qWarning() << "morph-tab-host: failed to listen on SHM socket" << m_shmPath;
    return false;
  }
  m_shmAcceptNotifier =
      new QSocketNotifier(m_shmListenFd, QSocketNotifier::Read, this);
  connect(m_shmAcceptNotifier, &QSocketNotifier::activated, this,
          &TabHostServer::handleNewShmConnection);

  Morph::installClipboardTracker();
  if (QClipboard *cb = QApplication::clipboard()) {
    connect(cb, &QClipboard::changed, this, [this](QClipboard::Mode mode) {
      if (m_shuttingDown || m_applyingClientClipboard ||
          mode != QClipboard::Clipboard) {
        return;
      }
      QClipboard *clip = QApplication::clipboard();
      if (!clip || !clip->ownsClipboard()) {
        return;
      }
      Morph::recordOwnedClipboardSnapshot();
      const QVariantMap payload = Morph::exportCurrentClipboardPayload();
      if (payload.isEmpty()) {
        return;
      }
      const QString txt = payload.value(QStringLiteral("text")).toString();
      for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        it.value()->clipboardText = txt;
      }
      if (ClientSession *target = pickPrimarySession()) {
        sendRpc(target, QVariantMap{
                            {QStringLiteral("type"),
                             QStringLiteral("clipboardUpdated")},
                            {QStringLiteral("text"), txt},
                            {QStringLiteral("payload"), payload},
                        });
      }
    });
  }

  m_watchdogTimer.start();
  return true;
}

bool TabHostServer::initOpenGLAndQml() {
  QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
  fmt.setRenderableType(QSurfaceFormat::OpenGL);
  fmt.setRedBufferSize(8);
  fmt.setGreenBufferSize(8);
  fmt.setBlueBufferSize(8);
  fmt.setAlphaBufferSize(8);
  fmt.setDepthBufferSize(24);
  fmt.setStencilBufferSize(8);

  m_gl = std::make_unique<QOpenGLContext>();
  m_gl->setFormat(fmt);
  if (!m_gl->create()) {
    qCritical() << "morph-tab-host: failed to create shared QOpenGLContext";
    return false;
  }

  m_offscreenSurface = std::make_unique<QOffscreenSurface>();
  m_offscreenSurface->setFormat(m_gl->format());
  m_offscreenSurface->create();
  if (!m_offscreenSurface->isValid()) {
    qCritical() << "morph-tab-host: failed to create QOffscreenSurface";
    return false;
  }

  if (!m_gl->makeCurrent(m_offscreenSurface.get())) {
    qCritical() << "morph-tab-host: makeCurrent failed";
    return false;
  }

  m_engine = new QQmlEngine(this);
  const QString dataDir = resolveTabHostDataDirectory();
  if (dataDir.isEmpty()) {
    qCritical() << "morph-tab-host: unable to locate tabhost/HostRoot.qml";
    return false;
  }

  // Add build/portable import paths matching morph-browser.
  const QString exeDir = QCoreApplication::applicationDirPath();
  m_engine->addImportPath(exeDir + QStringLiteral("/../../.."));
  m_engine->addImportPath(exeDir + QStringLiteral("/../lib/x86_64-linux-gnu"));
  m_engine->addImportPath(exeDir + QStringLiteral("/../lib"));
  m_engine->addImportPath(dataDir);
  if (!qEnvironmentVariableIsEmpty("QML2_IMPORT_PATH")) {
    const QStringList extra = qEnvironmentVariable("QML2_IMPORT_PATH")
                                  .split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &p : extra) {
      m_engine->addImportPath(p);
    }
  }

  QQmlContext *ctx = m_engine->rootContext();
  ctx->setContextProperty(QStringLiteral("tabHostServer"), this);
  ctx->setContextProperty(QStringLiteral("tabHostReparenter"), &m_reparenter);
  ctx->setContextProperty(QStringLiteral("__runningConfined"), false);
  ctx->setContextProperty(QStringLiteral("i18nDirectory"), QString());

  m_parkingRc = std::make_unique<QQuickRenderControl>();
  m_parkingWindow = std::make_unique<QQuickWindow>(m_parkingRc.get());
  m_parkingWindow->setGraphicsDevice(
      QQuickGraphicsDevice::fromOpenGLContext(m_gl.get()));
  m_parkingWindow->setGeometry(0, 0, 16, 16);

  if (!m_parkingRc->initialize()) {
    qCritical()
        << "morph-tab-host: ParkingSlot QQuickRenderControl::initialize failed";
    return false;
  }

  m_parkingFbo = std::make_unique<QOpenGLFramebufferObject>(
      QSize(16, 16), QOpenGLFramebufferObject::CombinedDepthStencil);
  QQuickRenderTarget parkRt = QQuickRenderTarget::fromOpenGLTexture(
      m_parkingFbo->texture(), QSize(16, 16));
  parkRt.setDevicePixelRatio(1.0);
  m_parkingWindow->setRenderTarget(parkRt);

  connect(m_parkingRc.get(), &QQuickRenderControl::renderRequested, this,
          &TabHostServer::scheduleParkingRender);
  connect(m_parkingRc.get(), &QQuickRenderControl::sceneChanged, this,
          &TabHostServer::scheduleParkingRender);

  QQmlComponent rootComp(
      m_engine,
      QUrl::fromLocalFile(dataDir + QStringLiteral("/tabhost/HostRoot.qml")));
  if (rootComp.isError()) {
    qCritical() << "morph-tab-host: failed to load HostRoot.qml:"
                << rootComp.errorString();
    return false;
  }

  QObject *rootObj = rootComp.create();
  m_hostRootItem = qobject_cast<QQuickItem *>(rootObj);
  if (!m_hostRootItem) {
    qCritical() << "morph-tab-host: HostRoot.qml root is not a QQuickItem";
    delete rootObj;
    return false;
  }
  m_hostRootItem->setParentItem(m_parkingWindow->contentItem());
  m_parkingContainer = m_hostRootItem->findChild<QQuickItem *>(
      QStringLiteral("parkingContainer"));
  if (!m_parkingContainer) {
    m_parkingContainer = m_hostRootItem;
  }

  m_hostTabComponent = new QQmlComponent(
      m_engine,
      QUrl::fromLocalFile(dataDir + QStringLiteral("/tabhost/HostTab.qml")),
      this);
  if (m_hostTabComponent->isError()) {
    qCritical() << "morph-tab-host: failed to load HostTab.qml:"
                << m_hostTabComponent->errorString();
    return false;
  }

  renderParkingNow();
  return true;
}

bool TabHostServer::ensureSlotResources(ClientSession *session) {
  if (!session || m_shuttingDown || !m_gl || !m_offscreenSurface) {
    return false;
  }
  if (!m_gl->makeCurrent(m_offscreenSurface.get())) {
    return false;
  }

  if (!session->rc) {
    session->rc = std::make_unique<QQuickRenderControl>();
    session->window = std::make_unique<QQuickWindow>(session->rc.get());
    session->window->setGraphicsDevice(
        QQuickGraphicsDevice::fromOpenGLContext(m_gl.get()));
    session->window->setColor(Qt::white);

    session->slotContainer = new QQuickItem(session->window->contentItem());
    session->slotContainer->setWidth(session->width);
    session->slotContainer->setHeight(session->height);

    if (!session->rc->initialize()) {
      qWarning() << "morph-tab-host: RenderSlot "
                    "QQuickRenderControl::initialize failed for client"
                 << session->clientId;
      return false;
    }

    const quint64 cid = session->clientId;
    connect(session->rc.get(), &QQuickRenderControl::renderRequested, this,
            [this, cid]() {
              auto it = m_clients.find(cid);
              if (it != m_clients.end()) {
                scheduleRender(it.value().get());
              }
            });
    connect(session->rc.get(), &QQuickRenderControl::sceneChanged, this,
            [this, cid]() {
              auto it = m_clients.find(cid);
              if (it != m_clients.end()) {
                scheduleRender(it.value().get());
              }
            });
  }

  const uint32_t pxW = std::max<uint32_t>(
      1U, static_cast<uint32_t>(qRound(session->width * session->dpr)));
  const uint32_t pxH = std::max<uint32_t>(
      1U, static_cast<uint32_t>(qRound(session->height * session->dpr)));

  const bool needResize =
      !session->fbo ||
      session->fbo->size() !=
          QSize(static_cast<int>(pxW), static_cast<int>(pxH)) ||
      !session->shmBase || session->window->width() != session->width ||
      session->window->height() != session->height;

  if (!needResize) {
    return true;
  }

  session->window->setGeometry(0, 0, session->width, session->height);
  if (session->slotContainer) {
    session->slotContainer->setWidth(session->width);
    session->slotContainer->setHeight(session->height);
  }
  if (session->activeTabId != 0 && m_tabs.contains(session->activeTabId)) {
    TabRecord &tab = m_tabs[session->activeTabId];
    if (tab.hostTabItem) {
      tab.hostTabItem->setProperty("targetWidth", session->width);
      tab.hostTabItem->setProperty("targetHeight", session->height);
    }
  }

  session->fbo = std::make_unique<QOpenGLFramebufferObject>(
      QSize(static_cast<int>(pxW), static_cast<int>(pxH)),
      QOpenGLFramebufferObject::CombinedDepthStencil);

  QQuickRenderTarget rt = QQuickRenderTarget::fromOpenGLTexture(
      session->fbo->texture(),
      QSize(static_cast<int>(pxW), static_cast<int>(pxH)));
  rt.setDevicePixelRatio(session->dpr);
  session->window->setRenderTarget(rt);

  releaseSlotShm(session);
  ++session->generation;
  size_t totalBytes = 0;
  const int mfd = TabHostIpc::createFrameMemfd(
      pxW, pxH, session->dpr, session->generation, &totalBytes);
  if (mfd < 0) {
    qWarning() << "morph-tab-host: createFrameMemfd failed for" << pxW << "x"
               << pxH;
    return false;
  }
  void *mapped =
      ::mmap(nullptr, totalBytes, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
  if (mapped == MAP_FAILED) {
    ::close(mfd);
    return false;
  }

  session->memfd = mfd;
  session->shmBase = mapped;
  session->shmBytes = totalBytes;
  session->memfdSent = false;
  session->lastPublishedSlot = -1;
  return true;
}

void TabHostServer::releaseSlotShm(ClientSession *session) {
  if (!session) {
    return;
  }
  if (session->shmBase && session->shmBase != MAP_FAILED) {
    ::munmap(session->shmBase, session->shmBytes);
  }
  session->shmBase = nullptr;
  session->shmBytes = 0;
  if (session->memfd >= 0) {
    ::close(session->memfd);
    session->memfd = -1;
  }
  session->memfdSent = false;
  session->lastPublishedSlot = -1;
}

void TabHostServer::scheduleRender(ClientSession *session) {
  if (!session || session->renderScheduled || m_shuttingDown) {
    return;
  }
  session->renderScheduled = true;
  const quint64 cid = session->clientId;
  QTimer::singleShot(0, this, [this, cid]() { renderSessionNow(cid); });
}

void TabHostServer::renderSessionNow(quint64 clientId) {
  if (m_shuttingDown) {
    return;
  }
  auto it = m_clients.find(clientId);
  if (it == m_clients.end()) {
    return;
  }
  ClientSession *session = it.value().get();
  session->renderScheduled = false;

  if (session->activeTabId == 0 || session->shmFd < 0) {
    return;
  }
  if (!ensureSlotResources(session)) {
    return;
  }
  if (!m_gl->makeCurrent(m_offscreenSurface.get())) {
    return;
  }

  session->rc->polishItems();
  session->rc->beginFrame();
  const bool synced = session->rc->sync();
  Q_UNUSED(synced);
  session->rc->render();
  session->rc->endFrame();

  auto *hdr =
      reinterpret_cast<TabHostIpc::ShmControlHeader *>(session->shmBase);
  if (!hdr || hdr->magic != TabHostIpc::SHM_MAGIC) {
    return;
  }

  const int writeIdx = pickWriteBufferSlot(hdr, session->lastPublishedSlot);
  auto *basePtr = reinterpret_cast<uint8_t *>(session->shmBase);
  uint8_t *writePtr = basePtr + TabHostIpc::SHM_HEADER_SIZE +
                      static_cast<size_t>(writeIdx) * hdr->slotSize;

  session->fbo->bind();
  QOpenGLFunctions *funcs = m_gl->functions();
  funcs->glPixelStorei(GL_PACK_ALIGNMENT, 4);
  funcs->glReadPixels(0, 0, static_cast<GLsizei>(hdr->width),
                      static_cast<GLsizei>(hdr->height), GL_RGBA,
                      GL_UNSIGNED_BYTE, writePtr);
  session->fbo->release();

  std::atomic_thread_fence(std::memory_order_release);
  hdr->latestSlot.store(writeIdx, std::memory_order_release);
  const uint64_t seq =
      hdr->frameSeq.fetch_add(1, std::memory_order_acq_rel) + 1;
  session->lastPublishedSlot = writeIdx;

  TabHostIpc::ShmPacket notify;
  notify.type = static_cast<uint32_t>(TabHostIpc::PacketType::FrameNotify);
  notify.generation = hdr->generation;
  notify.clientId = session->clientId;
  notify.tabId = session->activeTabId;
  notify.frameSeq = seq;
  notify.width = hdr->width;
  notify.height = hdr->height;
  notify.dpr = hdr->dpr;
  notify.slotIndex = static_cast<uint32_t>(writeIdx);

  const int passFd = session->memfdSent ? -1 : session->memfd;
  if (TabHostIpc::sendShmPacket(session->shmFd, notify, passFd)) {
    session->memfdSent = true;
  }
  syncCursorShapeIfChanged(session);
}

void TabHostServer::syncCursorShapeIfChanged(ClientSession *session) {
  if (!session || session->activeTabId == 0 ||
      !m_tabs.contains(session->activeTabId)) {
    return;
  }
  QObject *wv = m_tabs[session->activeTabId].hostWebView;
  Qt::CursorShape shape = Qt::ArrowCursor;
  if (auto *wvItem = qobject_cast<QQuickItem *>(wv)) {
    const auto children = wvItem->childItems();
    for (int i = children.size() - 1; i >= 0; --i) {
      if (QQuickItem *c = children.at(i); c && c->isVisible()) {
        const Qt::CursorShape cs = c->cursor().shape();
        if (cs != Qt::ArrowCursor) {
          shape = cs;
          break;
        }
      }
    }
    if (shape == Qt::ArrowCursor &&
        wvItem->cursor().shape() != Qt::ArrowCursor) {
      shape = wvItem->cursor().shape();
    }
  }
  const int shapeInt = static_cast<int>(shape);
  if (shapeInt != session->lastCursorShape) {
    session->lastCursorShape = shapeInt;
    sendRpc(session,
            QVariantMap{
                {QStringLiteral("type"), QStringLiteral("cursorShapeChanged")},
                {QStringLiteral("tabId"),
                 static_cast<qulonglong>(session->activeTabId)},
                {QStringLiteral("shape"), shapeInt},
            });
  }
}

void TabHostServer::scheduleCursorSync(quint64 clientId) {
  auto it = m_clients.find(clientId);
  if (it == m_clients.end() || it.value()->cursorSyncScheduled) {
    return;
  }
  it.value()->cursorSyncScheduled = true;
  QTimer::singleShot(30, this, [this, clientId]() {
    auto cit = m_clients.find(clientId);
    if (cit == m_clients.end()) {
      return;
    }
    cit.value()->cursorSyncScheduled = false;
    syncCursorShapeIfChanged(cit.value().get());
    QTimer::singleShot(90, this, [this, clientId]() {
      auto cit2 = m_clients.find(clientId);
      if (cit2 != m_clients.end()) {
        syncCursorShapeIfChanged(cit2.value().get());
      }
    });
  });
}

void TabHostServer::scheduleParkingRender() {
  if (m_parkingRenderScheduled || m_shuttingDown) {
    return;
  }
  m_parkingRenderScheduled = true;
  QTimer::singleShot(0, this, &TabHostServer::renderParkingNow);
}

void TabHostServer::renderParkingNow() {
  m_parkingRenderScheduled = false;
  if (m_shuttingDown || !m_gl || !m_offscreenSurface || !m_parkingRc ||
      !m_parkingWindow) {
    return;
  }
  if (!m_gl->makeCurrent(m_offscreenSurface.get())) {
    return;
  }
  m_parkingRc->polishItems();
  m_parkingRc->beginFrame();
  if (m_parkingRc->sync()) {
    m_parkingRc->render();
  }
  m_parkingRc->endFrame();
}

void TabHostServer::handleNewRpcConnection() {
  while (QLocalSocket *sock = m_rpcServer->nextPendingConnection()) {
    if (m_shuttingDown) {
      sock->close();
      sock->deleteLater();
      continue;
    }
    auto session = std::make_shared<ClientSession>();
    const quint64 cid = m_nextClientId++;
    session->clientId = cid;
    session->rpcSock = sock;
    m_hasHadClient = true;
    m_idleShutdownTimer.stop();

    connect(sock, &QLocalSocket::readyRead, this,
            [this, cid]() { handleRpcReadyRead(cid); });
    connect(sock, &QLocalSocket::disconnected, this,
            [this, cid]() { handleRpcDisconnected(cid); });

    m_clients.insert(cid, std::move(session));
  }
}

void TabHostServer::handleRpcReadyRead(quint64 clientId) {
  auto it = m_clients.find(clientId);
  if (it == m_clients.end() || !it.value()->rpcSock) {
    return;
  }
  ClientSession *session = it.value().get();
  session->rpcBuf.append(session->rpcSock->readAll());

  QVariantMap msg;
  while (true) {
    const int rc = TabHostIpc::tryDecodeRpcFrame(session->rpcBuf, msg);
    if (rc < 0) {
      session->rpcSock->close();
      return;
    }
    if (rc == 0) {
      break;
    }
    handleRpcMessage(session, msg);
  }
}

void TabHostServer::handleRpcDisconnected(quint64 clientId) {
  detachSession(clientId);
}

void TabHostServer::detachSession(quint64 clientId) {
  auto it = m_clients.find(clientId);
  if (it == m_clients.end()) {
    return;
  }
  std::shared_ptr<ClientSession> session = it.value();
  m_clients.erase(it);

  // Move or close any non-parked tabs owned by this dying client.
  const QList<quint64> tabIds = m_tabs.keys();
  for (quint64 tid : tabIds) {
    auto tit = m_tabs.find(tid);
    if (tit == m_tabs.end()) {
      continue;
    }
    if (tit->ownerClientId == clientId && !tit->parked) {
      closeTabInternal(tid);
    }
  }

  if (session->shmNotifier) {
    session->shmNotifier->setEnabled(false);
    session->shmNotifier->deleteLater();
    session->shmNotifier = nullptr;
  }
  if (session->shmFd >= 0) {
    m_shmFdToClientId.remove(session->shmFd);
    ::close(session->shmFd);
    session->shmFd = -1;
  }

  releaseSlotShm(session.get());

  if (session->rc && session->window && m_gl && m_offscreenSurface &&
      m_gl->makeCurrent(m_offscreenSurface.get())) {
    delete session->slotContainer;
    session->slotContainer = nullptr;
    session->window->setRenderTarget(QQuickRenderTarget());
    session->rc->invalidate();
  }
  session->fbo.reset();
  session->window.reset();
  session->rc.reset();

  if (session->rpcSock) {
    session->rpcSock->disconnect(this);
    session->rpcSock->deleteLater();
    session->rpcSock = nullptr;
  }

  teardownCdpProxy(session.get());

  if (m_hasHadClient && m_clients.isEmpty() && !m_shuttingDown) {
    m_idleShutdownTimer.start();
  }
}

void TabHostServer::sendRpc(ClientSession *session, const QVariantMap &msg) {
  if (!session || !session->rpcSock ||
      session->rpcSock->state() != QLocalSocket::ConnectedState) {
    return;
  }
  const QByteArray frame = TabHostIpc::encodeRpcFrame(msg);
  session->rpcSock->write(frame);
  session->rpcSock->flush();
}

void TabHostServer::sendRpcToOwner(quint64 tabId, const QVariantMap &msg) {
  auto it = m_tabs.find(tabId);
  if (it == m_tabs.end() || it->ownerClientId == 0) {
    return;
  }
  auto cit = m_clients.find(it->ownerClientId);
  if (cit != m_clients.end()) {
    sendRpc(cit.value().get(), msg);
  }
}

void TabHostServer::handleNewShmConnection() {
  while (m_shmListenFd >= 0) {
    const int cfd = ::accept4(m_shmListenFd, nullptr, nullptr,
                              SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (cfd < 0) {
      break;
    }
    m_pendingShmFds.append(cfd);
    auto *sn = new QSocketNotifier(cfd, QSocketNotifier::Read, this);
    m_pendingShmNotifiers.insert(cfd, sn);
    connect(sn, &QSocketNotifier::activated, this,
            [this, cfd]() { handleShmReadyRead(cfd); });
  }
}

void TabHostServer::handleShmReadyRead(int fd) {
  TabHostIpc::ShmPacket pkt;
  int recvFd = -1;
  bool again = false;
  bool eof = false;

  while (TabHostIpc::recvShmPacket(fd, pkt, recvFd, &again, &eof)) {
    if (recvFd >= 0) {
      ::close(recvFd);
      recvFd = -1;
    }
    const auto ptype = static_cast<TabHostIpc::PacketType>(pkt.type);
    if (ptype == TabHostIpc::PacketType::ClientHello) {
      const quint64 cid = pkt.clientId;
      auto cit = m_clients.find(cid);
      if (cit != m_clients.end()) {
        ClientSession *session = cit.value().get();
        if (session->shmNotifier) {
          session->shmNotifier->setEnabled(false);
          session->shmNotifier->deleteLater();
        }
        if (session->shmFd >= 0) {
          m_shmFdToClientId.remove(session->shmFd);
          ::close(session->shmFd);
        }
        session->shmFd = fd;
        session->shmNotifier = m_pendingShmNotifiers.take(fd);
        m_pendingShmFds.removeAll(fd);
        m_shmFdToClientId.insert(fd, cid);
        ensureSlotResources(session);
        if (session->activeTabId != 0) {
          scheduleRender(session);
        }
        continue;
      }
    }
    const quint64 cid = m_shmFdToClientId.value(fd, 0);
    auto cit = m_clients.find(cid);
    if (cit != m_clients.end()) {
      dispatchShmInputPacket(cit.value().get(), pkt);
    }
  }

  if (eof) {
    if (auto *sn = m_pendingShmNotifiers.take(fd)) {
      sn->setEnabled(false);
      sn->deleteLater();
      m_pendingShmFds.removeAll(fd);
      ::close(fd);
      return;
    }
    const quint64 cid = m_shmFdToClientId.take(fd);
    auto cit = m_clients.find(cid);
    if (cit != m_clients.end()) {
      ClientSession *session = cit.value().get();
      if (session->shmNotifier) {
        session->shmNotifier->setEnabled(false);
        session->shmNotifier->deleteLater();
        session->shmNotifier = nullptr;
      }
      session->shmFd = -1;
    }
    ::close(fd);
  }
}

quint64 TabHostServer::nextInputTimestampMs() const {
  return static_cast<quint64>(m_inputClock.elapsed()) + 1000ULL;
}

void TabHostServer::releaseStuckInputs(ClientSession *session,
                                       bool releaseMouse, bool releaseKeys) {
  if (!session || !session->window) {
    return;
  }
  const quint64 ts = nextInputTimestampMs();
  if (releaseMouse && session->pressedButtons != Qt::NoButton) {
    static constexpr Qt::MouseButton kButtons[] = {
        Qt::LeftButton, Qt::RightButton,   Qt::MiddleButton,
        Qt::BackButton, Qt::ForwardButton,
    };
    Qt::MouseButtons remaining = session->pressedButtons;
    session->pressedButtons = Qt::NoButton;
    for (Qt::MouseButton btn : kButtons) {
      if (!(remaining & btn)) {
        continue;
      }
      remaining &= ~btn;
      QMouseEvent rel(QEvent::MouseButtonRelease, session->lastMousePos,
                      session->lastMousePos, session->lastMousePos, btn,
                      remaining, Qt::NoModifier);
      rel.setTimestamp(ts);
      QCoreApplication::sendEvent(session->window.get(), &rel);
    }
  }
  if (releaseKeys && session->pressedModifierKeys != Qt::NoModifier) {
    struct ModEntry {
      Qt::KeyboardModifier mod;
      int key;
    };
    static constexpr ModEntry kMods[] = {
        {Qt::ShiftModifier, Qt::Key_Shift},
        {Qt::ControlModifier, Qt::Key_Control},
        {Qt::AltModifier, Qt::Key_Alt},
        {Qt::MetaModifier, Qt::Key_Meta},
    };
    Qt::KeyboardModifiers remaining = session->pressedModifierKeys;
    session->pressedModifierKeys = Qt::NoModifier;
    for (const ModEntry &entry : kMods) {
      if (!(remaining & entry.mod)) {
        continue;
      }
      remaining &= ~entry.mod;
      QKeyEvent rel(QEvent::KeyRelease, entry.key, remaining);
      rel.setTimestamp(ts);
      QCoreApplication::sendEvent(session->window.get(), &rel);
    }
  }
}

void TabHostServer::dispatchShmInputPacket(ClientSession *session,
                                           const TabHostIpc::ShmPacket &pkt) {
  if (!session || !session->window) {
    return;
  }
  const auto ptype = static_cast<TabHostIpc::PacketType>(pkt.type);

  if (ptype == TabHostIpc::PacketType::ViewportResize) {
    const int newW = static_cast<int>(pkt.width);
    const int newH = static_cast<int>(pkt.height);
    if (newW < 2 || newH < 2) {
      return;
    }
    const double newDpr = pkt.dpr > 0.1 ? pkt.dpr : 1.0;
    bool changed = (session->width != newW || session->height != newH ||
                    !qFuzzyCompare(session->dpr, newDpr));
    if (changed) {
      session->width = newW;
      session->height = newH;
      session->dpr = newDpr;
      ensureSlotResources(session);
    }
    if (session->activeTabId != 0 && m_tabs.contains(session->activeTabId)) {
      TabRecord &tab = m_tabs[session->activeTabId];
      if (tab.hostTabItem &&
          (tab.hostTabItem->property("targetWidth").toInt() != session->width ||
           tab.hostTabItem->property("targetHeight").toInt() !=
               session->height)) {
        tab.hostTabItem->setProperty("targetWidth", session->width);
        tab.hostTabItem->setProperty("targetHeight", session->height);
        changed = true;
      }
    }
    if (changed && session->activeTabId != 0) {
      scheduleRender(session);
    }
    return;
  }

  const QPointF localPos(pkt.x, pkt.y);
  const QPointF globalPos(pkt.x, pkt.y);
  const auto button = static_cast<Qt::MouseButton>(pkt.button);
  const auto buttons = static_cast<Qt::MouseButtons>(pkt.buttons);
  const auto mods = static_cast<Qt::KeyboardModifiers>(pkt.modifiers);
  const quint64 ts = nextInputTimestampMs();

  switch (ptype) {
  case TabHostIpc::PacketType::MousePress: {
    // Release any stale held modifier key that is no longer active on client
    if ((session->pressedModifierKeys & ~mods) != Qt::NoModifier) {
      struct ModEntry {
        Qt::KeyboardModifier mod;
        int key;
      };
      static constexpr ModEntry kMods[] = {
          {Qt::ShiftModifier, Qt::Key_Shift},
          {Qt::ControlModifier, Qt::Key_Control},
          {Qt::AltModifier, Qt::Key_Alt},
          {Qt::MetaModifier, Qt::Key_Meta},
      };
      for (const ModEntry &entry : kMods) {
        if ((session->pressedModifierKeys & entry.mod) && !(mods & entry.mod)) {
          session->pressedModifierKeys &= ~entry.mod;
          QKeyEvent rel(QEvent::KeyRelease, entry.key,
                        session->pressedModifierKeys);
          rel.setTimestamp(ts);
          QCoreApplication::sendEvent(session->window.get(), &rel);
        }
      }
    }
    if (session->pressedButtons & button) {
      session->pressedButtons &= ~button;
      QMouseEvent staleRel(QEvent::MouseButtonRelease, session->lastMousePos,
                           session->lastMousePos, session->lastMousePos, button,
                           session->pressedButtons, mods);
      staleRel.setTimestamp(ts);
      QCoreApplication::sendEvent(session->window.get(), &staleRel);
    }
    if (session->activeTabId != 0 && m_tabs.contains(session->activeTabId)) {
      if (QObject *wv = m_tabs[session->activeTabId].hostWebView) {
        QMetaObject::invokeMethod(wv, "focusView");
      }
    }
    session->lastMousePos = localPos;
    session->pressedButtons |= button;
    QMouseEvent ev(QEvent::MouseButtonPress, localPos, localPos, globalPos,
                   button, buttons, mods);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    break;
  }
  case TabHostIpc::PacketType::MouseMove: {
    session->lastHoverPos = localPos;
    session->lastMousePos = localPos;
    if (buttons == Qt::NoButton && session->pressedButtons != Qt::NoButton) {
      releaseStuckInputs(session, true, false);
    }
    QMouseEvent ev(QEvent::MouseMove, localPos, localPos, globalPos, button,
                   buttons, mods);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    syncCursorShapeIfChanged(session);
    scheduleCursorSync(session->clientId);
    break;
  }
  case TabHostIpc::PacketType::MouseRelease: {
    session->lastMousePos = localPos;
    session->pressedButtons &= ~button;
    QMouseEvent ev(QEvent::MouseButtonRelease, localPos, localPos, globalPos,
                   button, buttons, mods);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    if (session->activeTabId != 0 && m_tabs.contains(session->activeTabId)) {
      if (QObject *wv = m_tabs[session->activeTabId].hostWebView) {
        QPointer<QObject> wvPtr(wv);
        QTimer::singleShot(40, this, [wvPtr]() {
          if (wvPtr) {
            QMetaObject::invokeMethod(wvPtr, "syncSelectionGeometry",
                                      Q_ARG(QVariant, false));
          }
        });
      }
    }
    break;
  }
  case TabHostIpc::PacketType::MouseDoubleClick: {
    session->lastMousePos = localPos;
    session->pressedButtons |= button;
    QMouseEvent ev(QEvent::MouseButtonDblClick, localPos, localPos, globalPos,
                   button, buttons, mods);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    if (session->activeTabId != 0 && m_tabs.contains(session->activeTabId)) {
      if (QObject *wv = m_tabs[session->activeTabId].hostWebView) {
        QPointer<QObject> wvPtr(wv);
        QTimer::singleShot(40, this, [wvPtr]() {
          if (wvPtr) {
            QMetaObject::invokeMethod(wvPtr, "syncSelectionGeometry",
                                      Q_ARG(QVariant, false));
          }
        });
      }
    }
    break;
  }
  case TabHostIpc::PacketType::HoverEnter:
  case TabHostIpc::PacketType::HoverMove: {
    if (session->pressedButtons != Qt::NoButton) {
      // Do not synthesize MouseButtonRelease on frame-sync HoverMove while a
      // mouse button is held; client-side releaseStuckMouseButtons() and
      // MouseMove(NoButton) / FocusOut handle genuinely lost releases.
      break;
    }
    QPointF oldPos = session->lastHoverPos;
    if (ptype == TabHostIpc::PacketType::HoverEnter || oldPos.x() < 0.0 ||
        oldPos == localPos) {
      const QPointF pktOld(pkt.dx, pkt.dy);
      oldPos = (pktOld != localPos) ? pktOld : QPointF(-1.0, -1.0);
    }
    session->lastHoverPos = localPos;
    // QQuickWindow routes hover to child items via QEvent::HoverMove (and
    // synthesizes QEvent::HoverEnter on items automatically).
    QHoverEvent ev(QEvent::HoverMove, localPos, globalPos, oldPos, mods);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    syncCursorShapeIfChanged(session);
    scheduleCursorSync(session->clientId);
    break;
  }
  case TabHostIpc::PacketType::HoverLeave: {
    const QPointF oldPos = session->lastHoverPos;
    session->lastHoverPos = QPointF(-1.0, -1.0);
    QHoverEvent ev(QEvent::HoverLeave, localPos, globalPos, oldPos, mods);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    QEvent leaveEv(QEvent::Leave);
    QCoreApplication::sendEvent(session->window.get(), &leaveEv);
    if (session->lastCursorShape != static_cast<int>(Qt::ArrowCursor)) {
      session->lastCursorShape = static_cast<int>(Qt::ArrowCursor);
      sendRpc(session, QVariantMap{
                           {QStringLiteral("type"),
                            QStringLiteral("cursorShapeChanged")},
                           {QStringLiteral("tabId"),
                            static_cast<qulonglong>(session->activeTabId)},
                           {QStringLiteral("shape"), session->lastCursorShape},
                       });
    }
    break;
  }
  case TabHostIpc::PacketType::Wheel: {
    auto phase = static_cast<Qt::ScrollPhase>(pkt.flags & 0xFFU);
    const bool inverted = ((pkt.flags >> 8) & 1U) != 0;
    const auto source =
        static_cast<Qt::MouseEventSource>((pkt.flags >> 16) & 0xFFU);
    if (phase == Qt::ScrollBegin) {
      session->wheelGestureActive = true;
    } else if (phase == Qt::ScrollEnd || phase == Qt::NoScrollPhase) {
      session->wheelGestureActive = false;
    } else if (!session->wheelGestureActive) {
      // Chromium drops ScrollUpdate/ScrollMomentum without a preceding
      // ScrollBegin.
      phase = Qt::NoScrollPhase;
    }
    QWheelEvent ev(localPos, globalPos,
                   QPoint(static_cast<int>(pkt.dx), static_cast<int>(pkt.dy)),
                   QPoint(static_cast<int>(static_cast<int32_t>(pkt.width)),
                          static_cast<int>(static_cast<int32_t>(pkt.height))),
                   buttons, mods, phase, inverted, source);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    break;
  }
  case TabHostIpc::PacketType::KeyPress:
  case TabHostIpc::PacketType::KeyRelease: {
    const bool isPress = (ptype == TabHostIpc::PacketType::KeyPress);
    auto updateModKey = [&](int k, Qt::KeyboardModifier m) {
      if (pkt.key == k) {
        if (isPress) {
          session->pressedModifierKeys |= m;
        } else {
          session->pressedModifierKeys &= ~m;
        }
      }
    };
    updateModKey(Qt::Key_Shift, Qt::ShiftModifier);
    updateModKey(Qt::Key_Control, Qt::ControlModifier);
    updateModKey(Qt::Key_Alt, Qt::AltModifier);
    updateModKey(Qt::Key_Meta, Qt::MetaModifier);
    const QString text =
        (pkt.textLen > 0 && pkt.textLen <= sizeof(pkt.text))
            ? QString::fromUtf8(pkt.text, static_cast<int>(pkt.textLen))
            : QString();
    if (isPress && (mods & Qt::ControlModifier) && pkt.key == Qt::Key_V &&
        !session->clipboardText.isEmpty()) {
      if (QClipboard *cb = QApplication::clipboard()) {
        if (cb->text() != session->clipboardText) {
          m_applyingClientClipboard = true;
          cb->setText(session->clipboardText);
          m_applyingClientClipboard = false;
        }
      }
    }
    QKeyEvent ev(isPress ? QEvent::KeyPress : QEvent::KeyRelease, pkt.key, mods,
                 text, (pkt.flags & 1U) != 0);
    ev.setTimestamp(ts);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    if (isPress && (mods & Qt::ControlModifier) &&
        (pkt.key == Qt::Key_C || pkt.key == Qt::Key_X)) {
      const quint64 tid = session->activeTabId;
      QTimer::singleShot(35, this, [this, tid]() {
        if (QClipboard *cb = QApplication::clipboard()) {
          const QString clip = cb->text();
          if (!clip.isEmpty()) {
            notifyClipboardText(tid, clip);
          }
        }
      });
    }
    break;
  }
  case TabHostIpc::PacketType::FocusIn: {
    session->hasFocus = true;
    QFocusEvent ev(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    if (session->activeTabId != 0 && m_tabs.contains(session->activeTabId)) {
      if (QObject *wv = m_tabs[session->activeTabId].hostWebView) {
        QMetaObject::invokeMethod(wv, "focusView");
      }
    }
    break;
  }
  case TabHostIpc::PacketType::FocusOut: {
    releaseStuckInputs(session, true, true);
    session->hasFocus = false;
    session->wheelGestureActive = false;
    QFocusEvent ev(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
    QCoreApplication::sendEvent(session->window.get(), &ev);
    break;
  }
  default:
    break;
  }
}

void TabHostServer::activateTabInClient(ClientSession *session, quint64 tabId) {
  if (!session || m_shuttingDown) {
    return;
  }
  if (!ensureSlotResources(session)) {
    return;
  }

  if (session->activeTabId != 0 && session->activeTabId != tabId &&
      m_tabs.contains(session->activeTabId)) {
    releaseStuckInputs(session, true, true);
    TabRecord &prev = m_tabs[session->activeTabId];
    if (prev.hostTabItem && prev.ownerClientId == session->clientId) {
      prev.hostTabItem->setVisible(false);
      m_reparenter.reparent(prev.hostTabItem, m_parkingContainer);
    }
  }

  session->activeTabId = tabId;
  session->wheelGestureActive = false;
  session->lastCursorShape = static_cast<int>(Qt::ArrowCursor);
  if (tabId == 0 || !m_tabs.contains(tabId)) {
    scheduleRender(session);
    return;
  }

  TabRecord &tab = m_tabs[tabId];
  tab.ownerClientId = session->clientId;
  tab.ownerWindowId = session->windowId;
  tab.parked = false;
  tab.parkTargetPid = 0;
  tab.parkDeadlineMs = 0;

  if (tab.hostTabItem) {
    tab.hostTabItem->setProperty("targetWidth", session->width);
    tab.hostTabItem->setProperty("targetHeight", session->height);
    m_reparenter.reparent(tab.hostTabItem, session->slotContainer);
    tab.hostTabItem->setVisible(true);
    if (session->hasFocus && tab.hostWebView) {
      QMetaObject::invokeMethod(tab.hostWebView, "focusView");
    }
  }
  scheduleRender(session);
}

void TabHostServer::parkTabInternal(TabRecord *tab, qint64 targetPid,
                                    const QString &targetWindowHint) {
  Q_UNUSED(targetWindowHint);
  if (!tab) {
    return;
  }
  if (tab->ownerClientId != 0 && m_clients.contains(tab->ownerClientId)) {
    ClientSession *oldOwner = m_clients[tab->ownerClientId].get();
    if (oldOwner->activeTabId == tab->tabId) {
      oldOwner->activeTabId = 0;
      scheduleRender(oldOwner);
    }
  }
  tab->ownerClientId = 0;
  tab->ownerWindowId.clear();
  tab->parked = true;
  tab->parkTargetPid = targetPid;
  tab->parkDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 12000;

  if (tab->hostTabItem) {
    tab->hostTabItem->setVisible(false);
    m_reparenter.reparent(tab->hostTabItem, m_parkingContainer);
  }
  scheduleParkingRender();
}

void TabHostServer::closeTabInternal(quint64 tabId) {
  for (auto mit = m_cdpTargetToTabId.begin();
       mit != m_cdpTargetToTabId.end();) {
    if (mit.value() == tabId) {
      mit = m_cdpTargetToTabId.erase(mit);
    } else {
      ++mit;
    }
  }
  auto it = m_tabs.find(tabId);
  if (it == m_tabs.end()) {
    return;
  }
  const TabRecord tab = it.value();
  m_tabs.erase(it);

  if (tab.ownerClientId != 0 && m_clients.contains(tab.ownerClientId)) {
    ClientSession *owner = m_clients[tab.ownerClientId].get();
    if (owner->activeTabId == tabId) {
      owner->activeTabId = 0;
      scheduleRender(owner);
    }
  }
  if (tab.hostTabItem) {
    if (m_hostRootItem) {
      QMetaObject::invokeMethod(
          m_hostRootItem, "cancelDownloadsForTab",
          Q_ARG(QVariant, static_cast<qulonglong>(tabId)));
    }
    tab.hostTabItem->setVisible(false);
    m_reparenter.destroyContextAndObject(tab.hostTabItem);
  }
  if (tab.incognito && !m_shuttingDown && !hasAnyIncognitoTab()) {
    QTimer::singleShot(0, this, &TabHostServer::maybeResetIncognitoContext);
  }
}

bool TabHostServer::hasAnyIncognitoTab() const {
  for (auto it = m_tabs.constBegin(); it != m_tabs.constEnd(); ++it) {
    if (it.value().incognito) {
      return true;
    }
  }
  return false;
}

void TabHostServer::maybeResetIncognitoContext() {
  if (m_shuttingDown || !m_incognitoDirty || hasAnyIncognitoTab()) {
    return;
  }
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  if (m_hostRootItem) {
    QMetaObject::invokeMethod(m_hostRootItem.data(), "resetIncognitoSession");
  }
  m_incognitoDirty = false;
}

void TabHostServer::sendInitialTabSnapshot(ClientSession *session,
                                           TabRecord *tab) {
  if (!session || !tab || !tab->hostWebView) {
    return;
  }
  QVariant snapVar;
  QMetaObject::invokeMethod(tab->hostWebView, "exportSnapshot",
                            Q_RETURN_ARG(QVariant, snapVar));
  if (snapVar.metaType().id() == qMetaTypeId<QJSValue>()) {
    snapVar = snapVar.value<QJSValue>().toVariant();
  }
  QVariantMap snap = snapVar.toMap();
  snap.insert(QStringLiteral("tabId"), static_cast<qulonglong>(tab->tabId));
  sendRpc(session,
          QVariantMap{
              {QStringLiteral("type"), QStringLiteral("tabStateChanged")},
              {QStringLiteral("tabId"), static_cast<qulonglong>(tab->tabId)},
              {QStringLiteral("state"), snap},
          });
  const QUrl iconUrl(snap.value(QStringLiteral("icon")).toString());
  if (!iconUrl.isEmpty()) {
    resolveFavicon(tab->tabId, iconUrl);
  }
}

void TabHostServer::handleRpcMessage(ClientSession *session,
                                     const QVariantMap &msg) {
  if (!session || m_shuttingDown) {
    return;
  }
  const QString type = msg.value(QStringLiteral("type")).toString();
  const QString reqId = msg.value(QStringLiteral("requestId")).toString();

  if (type == QStringLiteral("hello")) {
    session->pid = msg.value(QStringLiteral("pid")).toLongLong();
    session->windowId = msg.value(QStringLiteral("windowId")).toString();
    session->width =
        std::max(1, msg.value(QStringLiteral("width"), 1280).toInt());
    session->height =
        std::max(1, msg.value(QStringLiteral("height"), 720).toInt());
    session->dpr =
        std::max(0.5, msg.value(QStringLiteral("dpr"), 1.0).toDouble());
    session->cdpPort = msg.value(QStringLiteral("cdpPort")).toInt();
    if (session->cdpPort > 0 && m_primaryCdpPort > 0 &&
        session->cdpPort != m_primaryCdpPort) {
      setupCdpProxy(session, session->cdpPort);
    }
    ensureSlotResources(session);
    sendRpc(session, QVariantMap{
                         {QStringLiteral("type"), QStringLiteral("helloAck")},
                         {QStringLiteral("requestId"), reqId},
                         {QStringLiteral("clientId"),
                          static_cast<qulonglong>(session->clientId)},
                     });
    return;
  }

  if (type == QStringLiteral("createTab")) {
    const bool isIncognito =
        msg.value(QStringLiteral("incognito"), false).toBool();
    if (isIncognito) {
      maybeResetIncognitoContext();
    }
    const quint64 tid = m_nextTabId++;
    QVariantMap props;
    props.insert(QStringLiteral("tabId"), static_cast<qulonglong>(tid));
    props.insert(QStringLiteral("incognito"), isIncognito);
    props.insert(QStringLiteral("initialUrl"),
                 msg.value(QStringLiteral("url")).toString());
    props.insert(QStringLiteral("initialZoomFactor"),
                 msg.value(QStringLiteral("zoomFactor"), 1.0).toDouble());
    props.insert(QStringLiteral("sessionStorageByOrigin"),
                 msg.value(QStringLiteral("sessionStorageByOrigin")).toMap());
    props.insert(
        QStringLiteral("desktopMode"),
        msg.value(QStringLiteral("desktopMode"), m_globalDesktopMode).toBool());
    props.insert(QStringLiteral("targetWidth"), session->width);
    props.insert(QStringLiteral("targetHeight"), session->height);

    const bool makeActive =
        msg.value(QStringLiteral("makeActive"), false).toBool();
    QObject *obj =
        m_reparenter.createObject(m_hostTabComponent, m_parkingContainer.data(),
                                  props, m_hostRootItem.data());
    QQuickItem *tabItem = qobject_cast<QQuickItem *>(obj);
    if (!tabItem) {
      sendRpc(session,
              QVariantMap{
                  {QStringLiteral("type"), QStringLiteral("reply")},
                  {QStringLiteral("requestId"), reqId},
                  {QStringLiteral("ok"), false},
                  {QStringLiteral("error"),
                   QStringLiteral("Failed to instantiate HostTab.qml")},
              });
      return;
    }

    TabRecord rec;
    rec.tabId = tid;
    rec.hostTabItem = tabItem;
    rec.hostWebView = tabItem->property("webview").value<QObject *>();
    rec.ownerClientId = session->clientId;
    rec.ownerWindowId = session->windowId;
    rec.incognito = isIncognito;
    if (rec.incognito) {
      m_incognitoDirty = true;
    }
    m_tabs.insert(tid, rec);

    if (makeActive) {
      activateTabInClient(session, tid);
    } else {
      tabItem->setVisible(false);
    }

    sendRpc(session,
            QVariantMap{
                {QStringLiteral("type"), QStringLiteral("reply")},
                {QStringLiteral("requestId"), reqId},
                {QStringLiteral("ok"), true},
                {QStringLiteral("tabId"), static_cast<qulonglong>(tid)},
            });
    sendInitialTabSnapshot(session, &m_tabs[tid]);
    if (m_primaryCdpPort > 0) {
      QTimer::singleShot(80, this, &TabHostServer::pollCdpTargets);
    }
    return;
  }

  if (type == QStringLiteral("attachTab")) {
    const quint64 tid = msg.value(QStringLiteral("tabId")).toULongLong();
    auto it = m_tabs.find(tid);
    if (it == m_tabs.end() || !it->hostTabItem) {
      sendRpc(session,
              QVariantMap{
                  {QStringLiteral("type"), QStringLiteral("reply")},
                  {QStringLiteral("requestId"), reqId},
                  {QStringLiteral("ok"), false},
                  {QStringLiteral("error"), QStringLiteral("Unknown tabId")},
              });
      return;
    }
    const bool makeActive =
        msg.value(QStringLiteral("makeActive"), true).toBool();
    it->ownerClientId = session->clientId;
    it->ownerWindowId = session->windowId;
    it->parked = false;
    it->parkTargetPid = 0;
    it->parkDeadlineMs = 0;
    if (makeActive) {
      activateTabInClient(session, tid);
    } else {
      it->hostTabItem->setVisible(false);
      m_reparenter.reparent(it->hostTabItem, m_parkingContainer);
    }
    sendRpc(session,
            QVariantMap{
                {QStringLiteral("type"), QStringLiteral("reply")},
                {QStringLiteral("requestId"), reqId},
                {QStringLiteral("ok"), true},
                {QStringLiteral("tabId"), static_cast<qulonglong>(tid)},
            });
    sendInitialTabSnapshot(session, &(*it));
    return;
  }

  if (type == QStringLiteral("parkTab")) {
    const quint64 tid = msg.value(QStringLiteral("tabId")).toULongLong();
    auto it = m_tabs.find(tid);
    if (it != m_tabs.end()) {
      parkTabInternal(&(*it),
                      msg.value(QStringLiteral("targetPid")).toLongLong(),
                      msg.value(QStringLiteral("targetWindowHint")).toString());
    }
    sendRpc(session, QVariantMap{
                         {QStringLiteral("type"), QStringLiteral("reply")},
                         {QStringLiteral("requestId"), reqId},
                         {QStringLiteral("ok"), it != m_tabs.end()},
                     });
    return;
  }

  if (type == QStringLiteral("transferTab")) {
    const quint64 tid = msg.value(QStringLiteral("tabId")).toULongLong();
    const QString targetWindowId =
        msg.value(QStringLiteral("targetWindowId")).toString();
    const int insertIndex =
        msg.value(QStringLiteral("insertIndex"), -1).toInt();
    const bool makeActive =
        msg.value(QStringLiteral("makeActive"), true).toBool();
    ClientSession *targetSession = findSessionByWindowId(targetWindowId);
    auto it = m_tabs.find(tid);
    if (!targetSession || it == m_tabs.end() || !it->hostTabItem) {
      sendRpc(session, QVariantMap{
                           {QStringLiteral("type"), QStringLiteral("reply")},
                           {QStringLiteral("requestId"), reqId},
                           {QStringLiteral("ok"), false},
                       });
      return;
    }

    if (session->activeTabId == tid) {
      session->activeTabId = 0;
      scheduleRender(session);
    }

    QVariantMap snap;
    if (it->hostWebView) {
      QVariant snapVar;
      QMetaObject::invokeMethod(it->hostWebView, "exportSnapshot",
                                Q_RETURN_ARG(QVariant, snapVar));
      if (snapVar.metaType().id() == qMetaTypeId<QJSValue>()) {
        snapVar = snapVar.value<QJSValue>().toVariant();
      }
      snap = snapVar.toMap();
    }

    // Reassign ownership to targetSession before telling target window so
    // subsequent updates route straight to the new window cleanly.
    it->ownerClientId = targetSession->clientId;
    it->ownerWindowId = targetSession->windowId;
    it->parked = false;
    if (makeActive) {
      activateTabInClient(targetSession, tid);
    } else {
      it->hostTabItem->setVisible(false);
      m_reparenter.reparent(it->hostTabItem, m_parkingContainer);
    }

    sendRpc(targetSession,
            QVariantMap{
                {QStringLiteral("type"), QStringLiteral("remoteTabAttached")},
                {QStringLiteral("tabId"), static_cast<qulonglong>(tid)},
                {QStringLiteral("insertIndex"), insertIndex},
                {QStringLiteral("makeActive"), makeActive},
                {QStringLiteral("state"), snap},
            });
    sendInitialTabSnapshot(targetSession, &(*it));

    sendRpc(session, QVariantMap{
                         {QStringLiteral("type"), QStringLiteral("reply")},
                         {QStringLiteral("requestId"), reqId},
                         {QStringLiteral("ok"), true},
                     });
    return;
  }

  if (type == QStringLiteral("setActiveTab")) {
    const quint64 tid = msg.value(QStringLiteral("tabId")).toULongLong();
    activateTabInClient(session, tid);
    return;
  }

  if (type == QStringLiteral("closeTab")) {
    const quint64 tid = msg.value(QStringLiteral("tabId")).toULongLong();
    closeTabInternal(tid);
    return;
  }

  if (type == QStringLiteral("setGlobalConfig")) {
    if (msg.contains(QStringLiteral("desktopMode"))) {
      const bool dm = msg.value(QStringLiteral("desktopMode")).toBool();
      if (m_globalDesktopMode != dm) {
        m_globalDesktopMode = dm;
        Q_EMIT globalDesktopModeChanged();
      }
    }
    if (msg.contains(QStringLiteral("mobileSelectionMode"))) {
      const bool ms = msg.value(QStringLiteral("mobileSelectionMode")).toBool();
      if (m_globalMobileSelection != ms) {
        m_globalMobileSelection = ms;
        Q_EMIT globalMobileSelectionChanged();
      }
    }
    if (msg.contains(QStringLiteral("customUserAgent"))) {
      const QString ua =
          msg.value(QStringLiteral("customUserAgent")).toString();
      if (m_customUserAgent != ua) {
        m_customUserAgent = ua;
        Q_EMIT customUserAgentChanged();
      }
    }
    if (msg.contains(QStringLiteral("defaultAudioDevice"))) {
      const QString audioDev =
          msg.value(QStringLiteral("defaultAudioDevice")).toString().trimmed();
      if (audioDev.isEmpty()) {
        qunsetenv("PULSE_SOURCE");
      } else {
        qputenv("PULSE_SOURCE", audioDev.toUtf8());
      }
    }
    if (msg.contains(QStringLiteral("defaultVideoDevice"))) {
      const QString videoDev =
          msg.value(QStringLiteral("defaultVideoDevice")).toString().trimmed();
      if (m_defaultVideoDevice != videoDev) {
        m_defaultVideoDevice = videoDev;
        Q_EMIT defaultVideoDeviceChanged();
      }
    }
    if (msg.contains(QStringLiteral("autofillPasswordsEnabled"))) {
      AutofillStore::instance()->setAutofillPasswordsEnabled(
          msg.value(QStringLiteral("autofillPasswordsEnabled")).toBool());
    }
    if (msg.contains(QStringLiteral("autofillFormsEnabled"))) {
      AutofillStore::instance()->setAutofillFormsEnabled(
          msg.value(QStringLiteral("autofillFormsEnabled")).toBool());
    }
    if (msg.contains(QStringLiteral("offerSavePasswords"))) {
      AutofillStore::instance()->setOfferSavePasswords(
          msg.value(QStringLiteral("offerSavePasswords")).toBool());
    }
    if (msg.value(QStringLiteral("reloadDomainSettings"), false).toBool() &&
        m_hostRootItem) {
      QMetaObject::invokeMethod(m_hostRootItem, "reloadDomainSettings");
    }
    return;
  }

  if (type == QStringLiteral("setClipboard")) {
    const QString clip = msg.value(QStringLiteral("text")).toString();
    if (!clip.isEmpty()) {
      session->clipboardText = clip;
      if (QClipboard *cb = QApplication::clipboard()) {
        if (cb->text() != clip) {
          m_applyingClientClipboard = true;
          cb->setText(clip);
          m_applyingClientClipboard = false;
        }
      }
    }
    return;
  }

  if (type == QStringLiteral("resetSitePermission")) {
    if (m_hostRootItem) {
      QMetaObject::invokeMethod(
          m_hostRootItem, "resetSitePermission",
          Q_ARG(QVariant, msg.value(QStringLiteral("origin"))),
          Q_ARG(QVariant, msg.value(QStringLiteral("permissionType"))));
    }
    return;
  }

  if (type == QStringLiteral("listAllPermissions")) {
    QVariant list;
    if (m_hostRootItem) {
      QMetaObject::invokeMethod(m_hostRootItem, "listAllPermissionsList",
                                Q_RETURN_ARG(QVariant, list));
      if (list.metaType().id() == qMetaTypeId<QJSValue>()) {
        list = list.value<QJSValue>().toVariant();
      }
    }
    sendRpc(session, QVariantMap{
                         {QStringLiteral("type"), QStringLiteral("reply")},
                         {QStringLiteral("requestId"), reqId},
                         {QStringLiteral("ok"), true},
                         {QStringLiteral("permissions"), list},
                     });
    return;
  }

  if (type == QStringLiteral("deleteAllCookies")) {
    if (m_hostRootItem) {
      QMetaObject::invokeMethod(m_hostRootItem, "deleteAllCookies");
    }
    return;
  }

  if (type == QStringLiteral("downloadAction")) {
    if (m_hostRootItem) {
      QMetaObject::invokeMethod(
          m_hostRootItem, "handleDownloadAction",
          Q_ARG(QVariant, msg.value(QStringLiteral("downloadId"))),
          Q_ARG(QVariant, msg.value(QStringLiteral("action"))),
          Q_ARG(QVariant, msg.value(QStringLiteral("directory"))),
          Q_ARG(QVariant, msg.value(QStringLiteral("fileName"))));
    }
    return;
  }

  // Tab-targeted commands routed to HostWebView.qml
  const quint64 tid = msg.value(QStringLiteral("tabId")).toULongLong();
  auto it = m_tabs.find(tid);
  if (it == m_tabs.end() || !it->hostWebView) {
    return;
  }
  QObject *wv = it->hostWebView;

  if (type == QStringLiteral("setUrl")) {
    const QString urlStr = msg.value(QStringLiteral("url")).toString();
    if (!QMetaObject::invokeMethod(wv, "setUrlRpc", Q_ARG(QVariant, urlStr))) {
      wv->setProperty("url", QUrl(urlStr));
    }
    if (session->activeTabId == tid) {
      scheduleRender(session);
    }
  } else if (type == QStringLiteral("setDesktopMode")) {
    if (it->hostTabItem) {
      it->hostTabItem->setProperty(
          "desktopMode", msg.value(QStringLiteral("desktopMode")).toBool());
    }
  } else if (type == QStringLiteral("setZoomFactor")) {
    wv->setProperty("zoomFactor",
                    msg.value(QStringLiteral("zoomFactor")).toDouble());
  } else if (type == QStringLiteral("reload")) {
    QMetaObject::invokeMethod(wv, "reload");
  } else if (type == QStringLiteral("reloadAndBypassCache")) {
    QMetaObject::invokeMethod(wv, "reloadAndBypassCache");
  } else if (type == QStringLiteral("stop")) {
    QMetaObject::invokeMethod(wv, "stop");
  } else if (type == QStringLiteral("goBack")) {
    QMetaObject::invokeMethod(wv, "morphGoBack");
  } else if (type == QStringLiteral("goForward")) {
    QMetaObject::invokeMethod(wv, "morphGoForward");
  } else if (type == QStringLiteral("goBackOrForward")) {
    QMetaObject::invokeMethod(
        wv, "morphGoBackOrForward",
        Q_ARG(QVariant, msg.value(QStringLiteral("offset")).toInt()));
  } else if (type == QStringLiteral("runJavaScript")) {
    const quint64 cbid = msg.value(QStringLiteral("callbackId")).toULongLong();
    const QString code = msg.value(QStringLiteral("code")).toString();
    QMetaObject::invokeMethod(wv, "runJsRpc",
                              Q_ARG(QVariant, static_cast<qulonglong>(cbid)),
                              Q_ARG(QVariant, code));
  } else if (type == QStringLiteral("findText")) {
    QMetaObject::invokeMethod(
        wv, "findTextRpc",
        Q_ARG(QVariant, msg.value(QStringLiteral("text")).toString()),
        Q_ARG(QVariant, msg.value(QStringLiteral("flags")).toInt()));
  } else if (type == QStringLiteral("triggerWebAction")) {
    const int act = msg.value(QStringLiteral("action")).toInt();
    // QWebEnginePage::Paste (6) and QWebEnginePage::PasteAndMatchStyle (11)
    if ((act == 6 || act == 11) &&
        msg.contains(QStringLiteral("clipboardText"))) {
      const QString clip =
          msg.value(QStringLiteral("clipboardText")).toString();
      if (!clip.isEmpty()) {
        session->clipboardText = clip;
        if (QClipboard *cb = QApplication::clipboard()) {
          if (cb->text() != clip) {
            m_applyingClientClipboard = true;
            cb->setText(clip);
            m_applyingClientClipboard = false;
          }
        }
      }
    }
    QMetaObject::invokeMethod(wv, "triggerWebActionRpc", Q_ARG(QVariant, act));
  } else if (type == QStringLiteral("moveSelectionBoundary")) {
    QMetaObject::invokeMethod(
        wv, "moveSelectionBoundary",
        Q_ARG(QVariant, msg.value(QStringLiteral("isStart")).toBool()),
        Q_ARG(QVariant, msg.value(QStringLiteral("cssX")).toDouble()),
        Q_ARG(QVariant, msg.value(QStringLiteral("cssY")).toDouble()));
  } else if (type == QStringLiteral("clearPageSelection")) {
    QMetaObject::invokeMethod(wv, "clearPageSelection");
  } else if (type == QStringLiteral("syncSelectionGeometry")) {
    QMetaObject::invokeMethod(wv, "syncSelectionGeometry",
                              Q_ARG(QVariant, true));
  } else if (type == QStringLiteral("resetCertificateError")) {
    QMetaObject::invokeMethod(wv, "resetCertificateError");
  } else if (type == QStringLiteral("respondDialog")) {
    QMetaObject::invokeMethod(
        wv, "respondDialogRpc",
        Q_ARG(QVariant, msg.value(QStringLiteral("kind")).toString()),
        Q_ARG(QVariant, msg.value(QStringLiteral("dialogId")).toInt()),
        Q_ARG(QVariant, msg.value(QStringLiteral("accepted")).toBool()),
        Q_ARG(QVariant, msg.value(QStringLiteral("payload")).toMap()));
  } else if (type == QStringLiteral("findOpenSearchDescriptors")) {
    QMetaObject::invokeMethod(wv, "findOpenSearchRpc", Q_ARG(QVariant, reqId));
  } else if (type == QStringLiteral("printToPdf")) {
    QMetaObject::invokeMethod(
        wv, "printToPdfRpc",
        Q_ARG(QVariant, msg.value(QStringLiteral("filePath")).toString()),
        Q_ARG(QVariant, msg.value(QStringLiteral("pageSizeId"), -1).toInt()),
        Q_ARG(QVariant, msg.value(QStringLiteral("orientation"), -1).toInt()));
  } else if (type == QStringLiteral("fullScreenCancelled")) {
    QMetaObject::invokeMethod(wv, "fullScreenCancelled");
  } else if (type == QStringLiteral("applyAutofillSuggestion")) {
    QMetaObject::invokeMethod(
        wv, "applyAutofillRpc",
        Q_ARG(QVariant, msg.value(QStringLiteral("kind")).toString()),
        Q_ARG(QVariant, msg.value(QStringLiteral("entryId")).toString()),
        Q_ARG(QVariant, msg.value(QStringLiteral("fieldId")).toString()));
  } else if (type == QStringLiteral("keyEventText")) {
    const bool isRelease = (msg.value(QStringLiteral("eventType")).toString() ==
                            QLatin1String("release"));
    const int key = msg.value(QStringLiteral("key")).toInt();
    const auto mods = static_cast<Qt::KeyboardModifiers>(
        msg.value(QStringLiteral("modifiers")).toInt());
    const bool isAutoRepeat =
        msg.value(QStringLiteral("isAutoRepeat"), false).toBool();
    auto updateModKey = [&](int k, Qt::KeyboardModifier m) {
      if (key == k) {
        if (!isRelease) {
          session->pressedModifierKeys |= m;
        } else {
          session->pressedModifierKeys &= ~m;
        }
      }
    };
    updateModKey(Qt::Key_Shift, Qt::ShiftModifier);
    updateModKey(Qt::Key_Control, Qt::ControlModifier);
    updateModKey(Qt::Key_Alt, Qt::AltModifier);
    updateModKey(Qt::Key_Meta, Qt::MetaModifier);
    QKeyEvent ev(isRelease ? QEvent::KeyRelease : QEvent::KeyPress, key, mods,
                 msg.value(QStringLiteral("text")).toString(), isAutoRepeat);
    ev.setTimestamp(nextInputTimestampMs());
    if (session->window) {
      QCoreApplication::sendEvent(session->window.get(), &ev);
    }
  } else if (type == QStringLiteral("inputMethodEvent")) {
    const QString commitStr =
        msg.value(QStringLiteral("commitString")).toString();
    const QString preeditStr =
        msg.value(QStringLiteral("preeditString")).toString();
    const int repStart = msg.value(QStringLiteral("replacementStart")).toInt();
    const int repLen = msg.value(QStringLiteral("replacementLength")).toInt();
    if (session->window) {
      QObject *target = session->window->focusObject();
      if (!target) {
        target = session->window.get();
      }
      QInputMethodEvent imEv(preeditStr, QList<QInputMethodEvent::Attribute>());
      if (!commitStr.isEmpty() || repStart != 0 || repLen != 0) {
        imEv.setCommitString(commitStr, repStart, repLen);
      }
      QCoreApplication::sendEvent(target, &imEv);
      scheduleRender(session);
    }
  }
}

void TabHostServer::notifyTabState(quint64 tabId, const QVariantMap &state) {
  sendRpcToOwner(
      tabId, QVariantMap{
                 {QStringLiteral("type"), QStringLiteral("tabStateChanged")},
                 {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                 {QStringLiteral("state"), state},
             });
}

void TabHostServer::notifySelectionState(quint64 tabId,
                                         const QVariantMap &selection) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("selectionStateChanged")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("selection"), selection},
      });
}

void TabHostServer::notifyInputMethodState(quint64 tabId,
                                           const QVariantMap &imState) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("inputMethodStateChanged")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("imState"), imState},
      });
}

void TabHostServer::notifyTooltipRequested(quint64 tabId,
                                           const QVariantMap &tooltip) {
  QVariantMap adjusted = tooltip;
  auto it = m_tabs.find(tabId);
  if (it != m_tabs.end() && it->ownerClientId != 0 &&
      m_clients.contains(it->ownerClientId)) {
    ClientSession *owner = m_clients[it->ownerClientId].get();
    if (owner && owner->lastHoverPos.x() >= 0.0 &&
        owner->lastHoverPos.y() >= 0.0) {
      adjusted.insert(QStringLiteral("x"), owner->lastHoverPos.x());
      adjusted.insert(QStringLiteral("y"), owner->lastHoverPos.y());
    }
  }
  sendRpcToOwner(
      tabId, QVariantMap{
                 {QStringLiteral("type"), QStringLiteral("tooltipRequested")},
                 {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                 {QStringLiteral("tooltip"), adjusted},
             });
}

void TabHostServer::notifyAutofillSuggestions(quint64 tabId,
                                              const QVariantMap &payload) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("autofillSuggestions")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("payload"), payload},
      });
}

void TabHostServer::notifyAutofillSavePrompt(quint64 tabId,
                                             const QVariantMap &payload) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("autofillSavePrompt")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("payload"), payload},
      });
}

void TabHostServer::notifyLinkHovered(quint64 tabId,
                                      const QString &hoveredUrl) {
  sendRpcToOwner(tabId,
                 QVariantMap{
                     {QStringLiteral("type"), QStringLiteral("linkHovered")},
                     {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                     {QStringLiteral("url"), hoveredUrl},
                 });
}

void TabHostServer::notifyLoadingChanged(quint64 tabId,
                                         const QVariantMap &loadInfo) {
  sendRpcToOwner(tabId,
                 QVariantMap{
                     {QStringLiteral("type"), QStringLiteral("loadingChanged")},
                     {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                     {QStringLiteral("loadInfo"), loadInfo},
                 });
}

void TabHostServer::notifyJsResult(quint64 tabId, quint64 callbackId,
                                   const QVariant &result) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("jsResult")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("callbackId"), static_cast<qulonglong>(callbackId)},
          {QStringLiteral("result"), result},
      });
}

void TabHostServer::notifyDialogRequest(quint64 tabId, const QString &kind,
                                        const QVariantMap &payload) {
  sendRpcToOwner(tabId,
                 QVariantMap{
                     {QStringLiteral("type"), QStringLiteral("dialogRequest")},
                     {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                     {QStringLiteral("kind"), kind},
                     {QStringLiteral("payload"), payload},
                 });
}

void TabHostServer::broadcastJavaScript(const QString &code) {
  if (code.isEmpty()) {
    return;
  }
  for (auto it = m_tabs.begin(); it != m_tabs.end(); ++it) {
    QObject *wv = it->hostWebView;
    if (wv) {
      QMetaObject::invokeMethod(wv, "runJsRpc",
                                Q_ARG(QVariant, static_cast<qulonglong>(0)),
                                Q_ARG(QVariant, code));
    }
  }
}

QVariantMap
TabHostServer::extractDesktopMediaLists(QObject *screensModelObj,
                                        QObject *windowsModelObj) const {
  auto readModel = [](QObject *obj) -> QStringList {
    QStringList names;
    auto *model = qobject_cast<QAbstractItemModel *>(obj);
    if (!model) {
      return names;
    }
    const int rows = model->rowCount();
    names.reserve(rows);
    for (int i = 0; i < rows; ++i) {
      names.append(model->data(model->index(i, 0), Qt::DisplayRole).toString());
    }
    return names;
  };
  QVariantMap out;
  out.insert(QStringLiteral("screens"), readModel(screensModelObj));
  out.insert(QStringLiteral("windows"), readModel(windowsModelObj));
  return out;
}

void TabHostServer::watchDesktopMediaModels(quint64 tabId, int dialogId,
                                            QObject *screensModelObj,
                                            QObject *windowsModelObj) {
  unwatchDesktopMediaModels(dialogId);
  QPointer<QObject> screensPtr(screensModelObj);
  QPointer<QObject> windowsPtr(windowsModelObj);
  auto pendingPush = std::make_shared<bool>(false);
  auto scheduleUpdate = [this, tabId, dialogId, screensPtr, windowsPtr,
                         pendingPush]() {
    if (*pendingPush) {
      return;
    }
    *pendingPush = true;
    QTimer::singleShot(
        50, this,
        [this, tabId, dialogId, screensPtr, windowsPtr, pendingPush]() {
          *pendingPush = false;
          if (!m_desktopMediaWatchers.contains(dialogId)) {
            return;
          }
          QVariantMap lists = extractDesktopMediaLists(screensPtr, windowsPtr);
          lists.insert(QStringLiteral("dialogId"), dialogId);
          notifyDialogRequest(tabId, QStringLiteral("desktopMediaUpdate"),
                              lists);
        });
  };

  QList<QMetaObject::Connection> conns;
  auto attach = [&](QObject *obj) {
    auto *model = qobject_cast<QAbstractItemModel *>(obj);
    if (!model) {
      return;
    }
    conns.append(connect(
        model, &QAbstractItemModel::rowsInserted, this,
        [scheduleUpdate](const QModelIndex &, int, int) { scheduleUpdate(); }));
    conns.append(connect(
        model, &QAbstractItemModel::rowsRemoved, this,
        [scheduleUpdate](const QModelIndex &, int, int) { scheduleUpdate(); }));
    conns.append(connect(model, &QAbstractItemModel::modelReset, this,
                         [scheduleUpdate]() { scheduleUpdate(); }));
    conns.append(
        connect(model, &QAbstractItemModel::dataChanged, this,
                [scheduleUpdate](const QModelIndex &, const QModelIndex &,
                                 const QList<int> &) { scheduleUpdate(); }));
    conns.append(connect(model, &QObject::destroyed, this, [this, dialogId]() {
      unwatchDesktopMediaModels(dialogId);
    }));
  };
  attach(screensModelObj);
  attach(windowsModelObj);
  m_desktopMediaWatchers.insert(dialogId, conns);
}

void TabHostServer::unwatchDesktopMediaModels(int dialogId) {
  const auto conns = m_desktopMediaWatchers.take(dialogId);
  for (const QMetaObject::Connection &c : conns) {
    disconnect(c);
  }
}

void TabHostServer::notifyFindFinished(quint64 tabId, const QString &text,
                                       int activeMatch, int numberOfMatches) {
  sendRpcToOwner(tabId,
                 QVariantMap{
                     {QStringLiteral("type"), QStringLiteral("findFinished")},
                     {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                     {QStringLiteral("text"), text},
                     {QStringLiteral("activeMatch"), activeMatch},
                     {QStringLiteral("numberOfMatches"), numberOfMatches},
                 });
}

void TabHostServer::notifyContextMenu(quint64 tabId,
                                      const QVariantMap &payload) {
  sendRpcToOwner(tabId,
                 QVariantMap{
                     {QStringLiteral("type"), QStringLiteral("contextMenu")},
                     {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                     {QStringLiteral("payload"), payload},
                 });
}

void TabHostServer::notifyFullscreenRequested(quint64 tabId, bool toggleOn) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("fullscreenRequested")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("toggleOn"), toggleOn},
      });
}

void TabHostServer::notifyWindowCloseRequested(quint64 tabId) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("windowCloseRequested")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
      });
}

void TabHostServer::notifyCustomSchemeRequested(quint64 tabId,
                                                const QVariantMap &payload) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("customSchemeRequested")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("payload"), payload},
      });
}

void TabHostServer::notifyPdfPrintingFinished(quint64 tabId,
                                              const QString &filePath,
                                              bool success) {
  sendRpcToOwner(
      tabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("pdfPrintingFinished")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
          {QStringLiteral("filePath"), filePath},
          {QStringLiteral("success"), success},
      });
}

void TabHostServer::notifyPrintRequested(quint64 tabId) {
  sendRpcToOwner(tabId,
                 QVariantMap{
                     {QStringLiteral("type"), QStringLiteral("printRequested")},
                     {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                 });
}

void TabHostServer::notifyFindOpenSearchResult(quint64 tabId,
                                               const QString &requestId,
                                               const QVariant &result) {
  sendRpcToOwner(
      tabId, QVariantMap{
                 {QStringLiteral("type"), QStringLiteral("openSearchResult")},
                 {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
                 {QStringLiteral("requestId"), requestId},
                 {QStringLiteral("result"), result},
             });
}

TabHostServer::ClientSession *
TabHostServer::resolveDownloadTarget(quint64 tabId, quint64 fallbackClientId,
                                     bool incognito) const {
  if (tabId > 0 && m_tabs.contains(tabId)) {
    const quint64 ownerCid = m_tabs[tabId].ownerClientId;
    if (ownerCid > 0 && m_clients.contains(ownerCid)) {
      return m_clients.value(ownerCid).get();
    }
  }
  if (fallbackClientId > 0 && m_clients.contains(fallbackClientId)) {
    return m_clients.value(fallbackClientId).get();
  }
  ClientSession *fallback = nullptr;
  for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
    ClientSession *sess = it.value().get();
    bool sessIncog = false;
    for (auto tit = m_tabs.constBegin(); tit != m_tabs.constEnd(); ++tit) {
      if (tit->ownerClientId == sess->clientId) {
        sessIncog = tit->incognito;
        break;
      }
    }
    if (sessIncog == incognito) {
      if (sess->hasFocus) {
        return sess;
      }
      if (!fallback) {
        fallback = sess;
      }
    }
  }
  return fallback ? fallback : pickPrimarySession();
}

void TabHostServer::notifyDownloadRequested(const QVariantMap &payload) {
  const int did = payload.value(QStringLiteral("downloadId")).toInt();
  const quint64 sourceTabId =
      payload.value(QStringLiteral("tabId")).toULongLong();
  const bool incognito = payload.value(QStringLiteral("incognito")).toBool();
  ClientSession *target = resolveDownloadTarget(sourceTabId, 0, incognito);
  if (!target) {
    return;
  }
  if (did > 0) {
    if (sourceTabId > 0) {
      m_downloadToTabId.insert(did, sourceTabId);
    }
    m_downloadToClientId.insert(did, target->clientId);
  }
  sendRpc(target,
          QVariantMap{
              {QStringLiteral("type"), QStringLiteral("downloadRequested")},
              {QStringLiteral("payload"), payload},
          });
}

void TabHostServer::notifyDownloadUpdated(const QVariantMap &payload) {
  const int did = payload.value(QStringLiteral("downloadId")).toInt();
  const quint64 sourceTabId = m_downloadToTabId.value(did, 0);
  const quint64 fallbackCid = m_downloadToClientId.value(did, 0);
  const bool incognito = payload.value(QStringLiteral("incognito")).toBool();
  ClientSession *target =
      resolveDownloadTarget(sourceTabId, fallbackCid, incognito);
  const int state = payload.value(QStringLiteral("state"), -1).toInt();
  if (did > 0 && state >= 2) {
    m_downloadToTabId.remove(did);
    m_downloadToClientId.remove(did);
  }
  if (!target) {
    return;
  }
  sendRpc(target,
          QVariantMap{
              {QStringLiteral("type"), QStringLiteral("downloadUpdated")},
              {QStringLiteral("payload"), payload},
          });
}

void TabHostServer::notifyClipboardText(quint64 tabId, const QString &text) {
  Morph::recordOwnedClipboardSnapshot();
  QVariantMap payload = Morph::exportCurrentClipboardPayload();
  if (payload.isEmpty() && !text.isEmpty()) {
    QVariantMap fmts;
    const QString b64 = QString::fromLatin1(text.toUtf8().toBase64());
    fmts.insert(QStringLiteral("text/plain;charset=utf-8"), b64);
    fmts.insert(QStringLiteral("text/plain"), b64);
    payload.insert(QStringLiteral("text"), text);
    payload.insert(QStringLiteral("formats"), fmts);
    payload.insert(QStringLiteral("timestampMs"),
                   QDateTime::currentMSecsSinceEpoch());
  }
  sendRpcToOwner(
      tabId, QVariantMap{
                 {QStringLiteral("type"), QStringLiteral("clipboardUpdated")},
                 {QStringLiteral("text"), text},
                 {QStringLiteral("payload"), payload},
             });
}

void TabHostServer::resolveFavicon(quint64 tabId, const QUrl &iconUrl) {
  if (iconUrl.isEmpty() || !m_engine) {
    sendRpcToOwner(
        tabId,
        QVariantMap{
            {QStringLiteral("type"), QStringLiteral("tabFaviconUpdated")},
            {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
            {QStringLiteral("iconUrl"), QString()},
            {QStringLiteral("pngBase64"), QString()},
        });
    return;
  }

  auto sendImg = [this, tabId, iconUrl](const QImage &img) {
    if (img.isNull()) {
      return;
    }
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    sendRpcToOwner(
        tabId,
        QVariantMap{
            {QStringLiteral("type"), QStringLiteral("tabFaviconUpdated")},
            {QStringLiteral("tabId"), static_cast<qulonglong>(tabId)},
            {QStringLiteral("iconUrl"), iconUrl.toString()},
            {QStringLiteral("pngBase64"),
             QString::fromLatin1(bytes.toBase64())},
        });
  };

  if (iconUrl.scheme() != QLatin1String("image")) {
    return;
  }

  const QString full = iconUrl.toString();
  const QString prefix =
      QStringLiteral("image://") + iconUrl.host() + QLatin1Char('/');
  const QString imageId =
      full.startsWith(prefix) ? full.mid(prefix.size()) : iconUrl.path();
  QQmlImageProviderBase *base = m_engine->imageProvider(iconUrl.host());
  if (!base) {
    return;
  }

  QSize outSize;
  if (base->imageType() == QQmlImageProviderBase::Image) {
    auto *prov = static_cast<QQuickImageProvider *>(base);
    sendImg(prov->requestImage(imageId, &outSize, QSize(32, 32)));
  } else if (base->imageType() == QQmlImageProviderBase::Pixmap) {
    auto *prov = static_cast<QQuickImageProvider *>(base);
    sendImg(prov->requestPixmap(imageId, &outSize, QSize(32, 32)).toImage());
  } else if (base->imageType() == QQmlImageProviderBase::ImageResponse) {
    auto *prov = static_cast<QQuickAsyncImageProvider *>(base);
    QQuickImageResponse *resp =
        prov->requestImageResponse(imageId, QSize(32, 32));
    if (resp) {
      connect(resp, &QQuickImageResponse::finished, this, [sendImg, resp]() {
        if (resp->errorString().isEmpty()) {
          if (auto *tf = resp->textureFactory()) {
            sendImg(tf->image());
            delete tf;
          }
        }
        resp->deleteLater();
      });
    }
  }
}

quint64 TabHostServer::allocateNewWindowTab(quint64 parentTabId,
                                            const QVariantMap &info,
                                            QObject *) {
  Q_UNUSED(parentTabId);
  Q_UNUSED(info);
  return 0;
}

QObject *TabHostServer::createNewWindowHostTab(quint64 parentTabId,
                                               const QVariantMap &info) {
  auto parentIt = m_tabs.find(parentTabId);
  if (parentIt == m_tabs.end()) {
    return nullptr;
  }

  const bool parentIncognito = parentIt->incognito;
  const int parentW =
      parentIt->hostTabItem
          ? parentIt->hostTabItem->property("targetWidth").toInt()
          : 1280;
  const int parentH =
      parentIt->hostTabItem
          ? parentIt->hostTabItem->property("targetHeight").toInt()
          : 720;
  const quint64 parentOwnerClient = parentIt->ownerClientId;
  const QString parentOwnerWindow = parentIt->ownerWindowId;
  if (parentIncognito) {
    maybeResetIncognitoContext();
  }

  const quint64 newTid = m_nextTabId++;
  QVariantMap props;
  props.insert(QStringLiteral("tabId"), static_cast<qulonglong>(newTid));
  props.insert(QStringLiteral("incognito"), parentIncognito);
  props.insert(QStringLiteral("initialUrl"), QString());
  props.insert(QStringLiteral("desktopMode"), m_globalDesktopMode);
  props.insert(QStringLiteral("targetWidth"), parentW);
  props.insert(QStringLiteral("targetHeight"), parentH);

  QObject *obj =
      m_reparenter.createObject(m_hostTabComponent, m_parkingContainer.data(),
                                props, m_hostRootItem.data());
  QQuickItem *tabItem = qobject_cast<QQuickItem *>(obj);
  if (!tabItem) {
    return nullptr;
  }
  tabItem->setVisible(false);

  TabRecord rec;
  rec.tabId = newTid;
  rec.hostTabItem = tabItem;
  rec.hostWebView = tabItem->property("webview").value<QObject *>();
  rec.ownerClientId = parentOwnerClient;
  rec.ownerWindowId = parentOwnerWindow;
  rec.incognito = parentIncognito;
  if (rec.incognito) {
    m_incognitoDirty = true;
  }
  m_tabs.insert(newTid, rec);

  QVariantMap payload = info;
  payload.insert(QStringLiteral("newTabId"), static_cast<qulonglong>(newTid));
  payload.insert(QStringLiteral("incognito"), rec.incognito);
  sendRpcToOwner(
      parentTabId,
      QVariantMap{
          {QStringLiteral("type"), QStringLiteral("newWindowRequested")},
          {QStringLiteral("tabId"), static_cast<qulonglong>(parentTabId)},
          {QStringLiteral("payload"), payload},
      });

  if (m_primaryCdpPort > 0) {
    QTimer::singleShot(80, this, &TabHostServer::pollCdpTargets);
  }

  if (rec.hostWebView) {
    return rec.hostWebView->property("rawWebView").value<QObject *>();
  }
  return nullptr;
}

TabHostServer::ClientSession *
TabHostServer::findSessionByWindowId(const QString &windowId) const {
  for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
    if (it.value()->windowId == windowId) {
      return it.value().get();
    }
  }
  return nullptr;
}

TabHostServer::ClientSession *TabHostServer::pickPrimarySession() const {
  for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
    if (it.value()->hasFocus) {
      return it.value().get();
    }
  }
  return m_clients.isEmpty() ? nullptr : m_clients.constBegin().value().get();
}

void TabHostServer::cleanupOrphanCheck() {
  if (m_shuttingDown) {
    return;
  }

  const QList<quint64> clientKeys = m_clients.keys();
  for (quint64 cid : clientKeys) {
    auto it = m_clients.find(cid);
    if (it == m_clients.end()) {
      continue;
    }
    const qint64 pid = it.value()->pid;
    if (pid > 0 && ::kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH) {
      detachSession(cid);
    }
  }

  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  bool hasLiveParked = false;
  const QList<quint64> tabKeys = m_tabs.keys();
  for (quint64 tid : tabKeys) {
    auto it = m_tabs.find(tid);
    if (it == m_tabs.end() || !it->parked) {
      continue;
    }
    if (now >= it->parkDeadlineMs) {
      closeTabInternal(tid);
    } else {
      hasLiveParked = true;
    }
  }

  if (m_hasHadClient && m_clients.isEmpty() && !hasLiveParked) {
    initiateShutdown();
  }
}

void TabHostServer::checkIdleShutdown() {
  if (m_shuttingDown) {
    return;
  }
  bool hasParked = false;
  for (auto it = m_tabs.constBegin(); it != m_tabs.constEnd(); ++it) {
    if (it->parked) {
      hasParked = true;
      break;
    }
  }
  if (m_hasHadClient && m_clients.isEmpty() && !hasParked) {
    initiateShutdown();
  }
}

void TabHostServer::initiateShutdown() {
  if (m_shuttingDown) {
    return;
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  Morph::recordOwnedClipboardSnapshot();
  m_shuttingDown = true;
  m_watchdogTimer.stop();
  m_idleShutdownTimer.stop();

  std::thread([]() {
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    ::_exit(0);
  }).detach();

  destroySlotAndShutdown();
}

void TabHostServer::destroySlotAndShutdown() {
  if (m_rpcServer) {
    m_rpcServer->close();
  }
  QLocalServer::removeServer(m_rpcPath);
  if (!m_shmPath.isEmpty()) {
    ::unlink(m_shmPath.toUtf8().constData());
  }
  if (m_shmAcceptNotifier) {
    m_shmAcceptNotifier->setEnabled(false);
  }
  if (m_shmListenFd >= 0) {
    ::close(m_shmListenFd);
    m_shmListenFd = -1;
  }

  if (m_lockFd >= 0) {
    ::flock(m_lockFd, LOCK_UN);
    ::close(m_lockFd);
    m_lockFd = -1;
  }

  for (int pfd : m_pendingShmFds) {
    if (auto *sn = m_pendingShmNotifiers.take(pfd)) {
      sn->setEnabled(false);
      delete sn;
    }
    ::close(pfd);
  }
  m_pendingShmFds.clear();

  const QList<quint64> tabKeys = m_tabs.keys();
  for (quint64 tid : tabKeys) {
    closeTabInternal(tid);
  }
  m_tabs.clear();
  m_reparenter.cleanup();

  const QList<quint64> clientKeys = m_clients.keys();
  for (quint64 cid : clientKeys) {
    auto it = m_clients.find(cid);
    if (it == m_clients.end()) {
      continue;
    }
    ClientSession *session = it.value().get();
    teardownCdpProxy(session);
    if (session->shmNotifier) {
      session->shmNotifier->setEnabled(false);
      delete session->shmNotifier;
      session->shmNotifier = nullptr;
    }
    if (session->shmFd >= 0) {
      ::close(session->shmFd);
      session->shmFd = -1;
    }
    releaseSlotShm(session);
    if (session->rpcSock) {
      session->rpcSock->disconnect(this);
      session->rpcSock->close();
      delete session->rpcSock;
      session->rpcSock = nullptr;
    }
  }

  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

  if (m_gl && m_offscreenSurface &&
      m_gl->makeCurrent(m_offscreenSurface.get())) {
    if (m_hostRootItem) {
      delete m_hostRootItem.data();
      m_hostRootItem = nullptr;
    }
    delete m_hostTabComponent;
    m_hostTabComponent = nullptr;

    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
      ClientSession *session = it.value().get();
      delete session->slotContainer;
      session->slotContainer = nullptr;
      if (session->window) {
        session->window->setRenderTarget(QQuickRenderTarget());
      }
      if (session->rc) {
        session->rc->invalidate();
      }
      session->fbo.reset();
      session->window.reset();
      session->rc.reset();
    }
    m_clients.clear();

    if (m_parkingWindow) {
      m_parkingWindow->setRenderTarget(QQuickRenderTarget());
    }
    if (m_parkingRc) {
      m_parkingRc->invalidate();
    }
    m_parkingFbo.reset();
    m_parkingWindow.reset();
    m_parkingRc.reset();
  } else {
    m_clients.clear();
    m_parkingFbo.reset();
    m_parkingWindow.reset();
    m_parkingRc.reset();
  }

  delete m_engine;
  m_engine = nullptr;

  m_offscreenSurface.reset();
  m_gl.reset();

  if (m_lockFd >= 0) {
    ::close(m_lockFd);
    m_lockFd = -1;
  }

  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  ::usleep(20000);
  Morph::persistClipboardBeforeShutdown(true);

  QCoreApplication::quit();
}

void TabHostServer::teardownCdpProxy(ClientSession *session) {
  if (!session || !session->cdpProxy) {
    return;
  }
  session->cdpProxy->close();
  session->cdpProxy->deleteLater();
  session->cdpProxy = nullptr;
}

void TabHostServer::mapCdpTargetsFromJson(const QJsonArray &arr) {
  for (auto mit = m_cdpTargetToTabId.begin();
       mit != m_cdpTargetToTabId.end();) {
    if (!m_tabs.contains(mit.value())) {
      mit = m_cdpTargetToTabId.erase(mit);
    } else {
      ++mit;
    }
  }

  QSet<quint64> mappedTids;
  for (auto mit = m_cdpTargetToTabId.constBegin();
       mit != m_cdpTargetToTabId.constEnd(); ++mit) {
    mappedTids.insert(mit.value());
  }

  QList<quint64> unmappedTids;
  for (auto it = m_tabs.constBegin(); it != m_tabs.constEnd(); ++it) {
    if (!mappedTids.contains(it.key())) {
      unmappedTids.append(it.key());
    }
  }
  std::sort(unmappedTids.begin(), unmappedTids.end());

  struct UnmappedTarget {
    QString id;
    QString url;
  };
  QList<UnmappedTarget> unmappedTargets;
  for (const QJsonValue &val : arr) {
    const QJsonObject obj = val.toObject();
    if (obj.value(QStringLiteral("type")).toString() != QLatin1String("page")) {
      continue;
    }
    const QString tidStr = obj.value(QStringLiteral("id")).toString();
    if (tidStr.isEmpty() || m_cdpTargetToTabId.contains(tidStr)) {
      continue;
    }
    unmappedTargets.append(
        {tidStr, obj.value(QStringLiteral("url")).toString()});
  }

  auto normUrl = [](const QString &u) -> QString {
    QString s = u.trimmed();
    while (s.size() > 1 && s.endsWith(QLatin1Char('/'))) {
      s.chop(1);
    }
    return s;
  };

  QList<UnmappedTarget> remaining;
  for (const UnmappedTarget &tgt : unmappedTargets) {
    const QString tUrl = normUrl(tgt.url);
    int matchedIdx = -1;
    if (!tUrl.isEmpty() && tUrl != QLatin1String("about:blank")) {
      for (int i = 0; i < unmappedTids.size(); ++i) {
        const TabRecord &rec = m_tabs[unmappedTids[i]];
        if (rec.hostWebView) {
          const QString rUrl =
              normUrl(rec.hostWebView->property("url").toUrl().toString());
          if (rUrl == tUrl) {
            matchedIdx = i;
            break;
          }
        }
      }
    }
    if (matchedIdx >= 0) {
      m_cdpTargetToTabId.insert(tgt.id, unmappedTids.takeAt(matchedIdx));
    } else {
      remaining.append(tgt);
    }
  }

  for (const UnmappedTarget &tgt : remaining) {
    if (unmappedTids.isEmpty()) {
      break;
    }
    m_cdpTargetToTabId.insert(tgt.id, unmappedTids.takeFirst());
  }
}

static bool isCompleteHttpResponse(const QByteArray &buf) {
  const int sep = buf.indexOf("\r\n\r\n");
  if (sep < 0) {
    return false;
  }
  const QByteArray hdrLower = buf.left(sep).toLower();
  const int clPos = hdrLower.indexOf("content-length:");
  if (clPos < 0) {
    return false;
  }
  const int lineEnd = hdrLower.indexOf('\n', clPos);
  const QByteArray clVal =
      hdrLower.mid(clPos + 15, (lineEnd > clPos ? lineEnd - (clPos + 15) : -1))
          .trimmed();
  bool ok = false;
  const int contentLen = clVal.toInt(&ok);
  return ok && buf.size() >= sep + 4 + contentLen;
}

void TabHostServer::pollCdpTargets() {
  if (m_shuttingDown || m_primaryCdpPort <= 0) {
    return;
  }
  auto *sock = new QTcpSocket(this);
  auto buf = QSharedPointer<QByteArray>::create();
  auto handled = QSharedPointer<bool>::create(false);
  auto finishPoll = [this, sock, buf, handled]() {
    if (*handled) {
      return;
    }
    *handled = true;
    const int sep = buf->indexOf("\r\n\r\n");
    if (sep >= 0) {
      const QJsonDocument doc = QJsonDocument::fromJson(buf->mid(sep + 4));
      if (doc.isArray()) {
        mapCdpTargetsFromJson(doc.array());
      }
    }
    sock->disconnectFromHost();
    sock->deleteLater();
  };
  connect(sock, &QTcpSocket::connected, this, [this, sock]() {
    const QByteArray req =
        QByteArray("GET /json HTTP/1.1\r\nHost: 127.0.0.1:") +
        QByteArray::number(m_primaryCdpPort) + "\r\nConnection: close\r\n\r\n";
    sock->write(req);
    sock->flush();
  });
  connect(sock, &QTcpSocket::readyRead, this, [sock, buf, finishPoll]() {
    buf->append(sock->readAll());
    if (isCompleteHttpResponse(*buf)) {
      finishPoll();
    }
  });
  connect(sock, &QTcpSocket::disconnected, this, finishPoll);
  connect(sock, &QTcpSocket::errorOccurred, sock, &QObject::deleteLater);
  sock->connectToHost(QHostAddress::LocalHost,
                      static_cast<quint16>(m_primaryCdpPort));
}

void TabHostServer::setupCdpProxy(ClientSession *session, int listenPort) {
  if (!session || listenPort <= 0 || m_primaryCdpPort <= 0 ||
      listenPort == m_primaryCdpPort) {
    return;
  }
  teardownCdpProxy(session);

  auto *srv = new QTcpServer(this);
  if (!srv->listen(QHostAddress::LocalHost, static_cast<quint16>(listenPort))) {
    delete srv;
    return;
  }
  session->cdpProxy = srv;
  const quint64 ownerCid = session->clientId;

  connect(
      srv, &QTcpServer::newConnection, this,
      [this, srv, ownerCid, listenPort]() {
        while (QTcpSocket *cli = srv->nextPendingConnection()) {
          auto reqBuf = QSharedPointer<QByteArray>::create();
          auto dispatched = QSharedPointer<bool>::create(false);

          connect(
              cli, &QTcpSocket::readyRead, this,
              [this, cli, reqBuf, dispatched, ownerCid, listenPort]() {
                if (*dispatched) {
                  return;
                }
                reqBuf->append(cli->readAll());
                const int hdrEnd = reqBuf->indexOf("\r\n\r\n");
                if (hdrEnd < 0) {
                  return;
                }
                *dispatched = true;

                const QByteArray rawReq = *reqBuf;
                const QByteArray hdrs = rawReq.left(hdrEnd);
                const QList<QByteArray> lines = hdrs.split('\n');
                QByteArray firstLine =
                    lines.isEmpty() ? QByteArray() : lines.first().trimmed();
                const QList<QByteArray> reqParts = firstLine.split(' ');
                const QByteArray path =
                    (reqParts.size() >= 2) ? reqParts[1] : QByteArray("/");

                const bool isWs = hdrs.toLower().contains("upgrade: websocket");
                const QByteArray listenHost =
                    QByteArray("127.0.0.1:") + QByteArray::number(listenPort);
                const QByteArray primaryHost =
                    QByteArray("127.0.0.1:") +
                    QByteArray::number(m_primaryCdpPort);
                const QByteArray listenLocal =
                    QByteArray("localhost:") + QByteArray::number(listenPort);
                const QByteArray primaryLocal =
                    QByteArray("localhost:") +
                    QByteArray::number(m_primaryCdpPort);

                auto *up = new QTcpSocket(cli);
                if (isWs) {
                  QByteArray fwd = rawReq;
                  fwd.replace(listenHost, primaryHost);
                  fwd.replace(listenLocal, primaryLocal);

                  connect(up, &QTcpSocket::connected, up, [up, fwd]() {
                    up->write(fwd);
                    up->flush();
                  });
                  connect(cli, &QTcpSocket::readyRead, up, [cli, up]() {
                    if (up->state() == QAbstractSocket::ConnectedState) {
                      up->write(cli->readAll());
                    }
                  });
                  connect(up, &QTcpSocket::readyRead, cli, [cli, up]() {
                    if (cli->state() == QAbstractSocket::ConnectedState) {
                      cli->write(up->readAll());
                    }
                  });
                  connect(up, &QTcpSocket::disconnected, cli,
                          &QTcpSocket::disconnectFromHost);
                  connect(cli, &QTcpSocket::disconnected, cli,
                          &QObject::deleteLater);
                  up->connectToHost(QHostAddress::LocalHost,
                                    static_cast<quint16>(m_primaryCdpPort));
                  return;
                }

                auto upBuf = QSharedPointer<QByteArray>::create();
                auto sentReply = QSharedPointer<bool>::create(false);
                const bool isListJson =
                    (path == "/json" || path == "/json/list" ||
                     path.startsWith("/json?"));
                const QByteArray upstreamReq =
                    QByteArray("GET ") + path +
                    " HTTP/1.1\r\nHost: " + primaryHost +
                    "\r\nConnection: close\r\n\r\n";

                QPointer<QTcpSocket> cliPtr(cli);
                QPointer<QTcpSocket> upPtr(up);
                auto finishHttp = [this, cliPtr, upPtr, upBuf, sentReply,
                                   ownerCid, listenPort, isListJson, listenHost,
                                   primaryHost, listenLocal, primaryLocal]() {
                  if (*sentReply) {
                    return;
                  }
                  *sentReply = true;
                  const int sep = upBuf->indexOf("\r\n\r\n");
                  QByteArray body = (sep >= 0) ? upBuf->mid(sep + 4) : *upBuf;

                  if (isListJson) {
                    const QJsonDocument doc = QJsonDocument::fromJson(body);
                    if (doc.isArray()) {
                      const QJsonArray arr = doc.array();
                      mapCdpTargetsFromJson(arr);

                      QJsonArray filtered;
                      for (const QJsonValue &val : arr) {
                        QJsonObject obj = val.toObject();
                        if (obj.value(QStringLiteral("type")).toString() ==
                            QLatin1String("page")) {
                          const quint64 mappedTid = m_cdpTargetToTabId.value(
                              obj.value(QStringLiteral("id")).toString(), 0);
                          if (mappedTid != 0 && m_tabs.contains(mappedTid)) {
                            const quint64 tabOwnerCid =
                                m_tabs[mappedTid].ownerClientId;
                            const auto ownerIt =
                                m_clients.constFind(tabOwnerCid);
                            const int ownerCdpPort =
                                (ownerIt != m_clients.constEnd())
                                    ? ownerIt.value()->cdpPort
                                    : 0;
                            if (tabOwnerCid != ownerCid &&
                                ownerCdpPort != listenPort) {
                              continue;
                            }
                          }
                        }
                        filtered.append(obj);
                      }
                      body = QJsonDocument(filtered).toJson(
                          QJsonDocument::Compact);
                    }
                  }

                  body.replace(primaryHost, listenHost);
                  body.replace(primaryLocal, listenLocal);

                  QByteArray out =
                      "HTTP/1.1 200 OK\r\n"
                      "Content-Type: application/json; charset=UTF-8\r\n"
                      "Content-Length: " +
                      QByteArray::number(body.size()) +
                      "\r\n"
                      "Connection: close\r\n\r\n" +
                      body;
                  if (cliPtr &&
                      cliPtr->state() == QAbstractSocket::ConnectedState) {
                    cliPtr->write(out);
                    cliPtr->flush();
                    cliPtr->disconnectFromHost();
                  }
                  if (upPtr) {
                    upPtr->disconnectFromHost();
                  }
                };

                connect(up, &QTcpSocket::connected, up, [up, upstreamReq]() {
                  up->write(upstreamReq);
                  up->flush();
                });
                connect(up, &QTcpSocket::readyRead, this,
                        [up, upBuf, finishHttp]() {
                          upBuf->append(up->readAll());
                          if (isCompleteHttpResponse(*upBuf)) {
                            finishHttp();
                          }
                        });
                connect(up, &QTcpSocket::disconnected, this, finishHttp);
                connect(cli, &QTcpSocket::disconnected, cli,
                        &QObject::deleteLater);
                up->connectToHost(QHostAddress::LocalHost,
                                  static_cast<quint16>(m_primaryCdpPort));
              });
          connect(cli, &QTcpSocket::disconnected, cli, &QObject::deleteLater);
        }
      });
}
