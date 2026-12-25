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

#include "tabhost-client.h"
#include "browser-utils.h"
#include "remote-tab-viewport.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMutexLocker>
#include <QProcessEnvironment>
#include <QQmlEngine>
#include <QTimer>
#include <QUuid>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace Morph;

namespace {

bool s_globalEnabled = false;
int s_preferredCdpPort = 0;
TabHostClient *s_instance = nullptr;

QString resolveTabHostBinary() {
  const QString exeDir = QCoreApplication::applicationDirPath();
  const QStringList candidates = {
      exeDir + QStringLiteral("/morph-tab-host"),
      exeDir + QStringLiteral("/../tabhost/morph-tab-host"),
      QStringLiteral("/usr/bin/morph-tab-host"),
  };
  for (const QString &cand : candidates) {
    const QFileInfo fi(cand);
    if (fi.exists() && fi.isExecutable()) {
      return fi.absoluteFilePath();
    }
  }
  return QString();
}

} // namespace

RemoteFaviconProvider::RemoteFaviconProvider(
    std::shared_ptr<FaviconCacheStore> store)
    : QQuickImageProvider(QQuickImageProvider::Image),
      m_store(store ? std::move(store)
                    : std::make_shared<FaviconCacheStore>()) {}

QString RemoteFaviconProvider::normalizeKey(const QString &id) {
  const int hashPos = id.indexOf(QLatin1Char('#'));
  return (hashPos >= 0) ? id.left(hashPos) : id;
}

QImage RemoteFaviconProvider::requestImage(const QString &id, QSize *size,
                                           const QSize &requestedSize) {
  const QString key = normalizeKey(id);
  QImage img;
  if (m_store) {
    QMutexLocker locker(&m_store->mutex);
    img = m_store->cache.value(key);
  }
  if (img.isNull()) {
    if (size) {
      *size = QSize();
    }
    return QImage();
  }
  if (requestedSize.isValid() && !requestedSize.isEmpty() &&
      img.size() != requestedSize) {
    img = img.scaled(requestedSize, Qt::KeepAspectRatio,
                     Qt::SmoothTransformation);
  }
  if (size) {
    *size = img.size();
  }
  return img;
}

void RemoteFaviconProvider::storeImage(const QString &iconUrl,
                                       const QImage &image) {
  if (image.isNull() || !m_store) {
    return;
  }
  QString key = iconUrl;
  const QString prefix = QStringLiteral("image://favicon/");
  if (key.startsWith(prefix)) {
    key = key.mid(prefix.size());
  }
  key = normalizeKey(key);
  QMutexLocker locker(&m_store->mutex);
  m_store->cache.insert(key, image);
}

SharedShmMapping::~SharedShmMapping() {
  if (base && base != MAP_FAILED) {
    ::munmap(base, bytes);
  }
  base = nullptr;
  bytes = 0;
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

TabHostClient *TabHostClient::instance() {
  if (!s_instance) {
    s_instance = new TabHostClient(QCoreApplication::instance());
  }
  return s_instance;
}

void TabHostClient::setGlobalEnabled(bool enabled) {
  s_globalEnabled = enabled;
}

bool TabHostClient::isGlobalEnabled() {
  return s_globalEnabled &&
         qEnvironmentVariable("MORPH_DISABLE_TAB_HOST") != QLatin1String("1");
}

void TabHostClient::setPreferredCdpPort(int port) {
  if (port > 0) {
    s_preferredCdpPort = port;
  }
}

int TabHostClient::preferredCdpPort() { return s_preferredCdpPort; }

TabHostClient::TabHostClient(QObject *parent)
    : QObject(parent), m_faviconStore(std::make_shared<FaviconCacheStore>()) {}

TabHostClient::~TabHostClient() {
  closeShmSocket();
  if (m_rpcSock) {
    m_rpcSock->disconnect(this);
    m_rpcSock->close();
    m_rpcSock->deleteLater();
    m_rpcSock = nullptr;
  }
  if (s_instance == this) {
    s_instance = nullptr;
  }
}

RemoteFaviconProvider *TabHostClient::faviconProvider() const {
  return m_jsEngine ? dynamic_cast<RemoteFaviconProvider *>(
                          m_jsEngine->imageProvider(QStringLiteral("favicon")))
                    : nullptr;
}

RemoteFaviconProvider *
TabHostClient::takeOrAttachFaviconProvider(QQmlEngine *engine) {
  if (!engine) {
    return nullptr;
  }
  m_jsEngine = engine;
  if (auto *existing = dynamic_cast<RemoteFaviconProvider *>(
          engine->imageProvider(QStringLiteral("favicon")))) {
    return existing;
  }
  auto *prov = new RemoteFaviconProvider(m_faviconStore);
  engine->removeImageProvider(QStringLiteral("favicon"));
  engine->addImageProvider(QStringLiteral("favicon"), prov);
  return prov;
}

QImage TabHostClient::cachedFavicon(const QUrl &iconUrl) const {
  if (!m_faviconStore || iconUrl.isEmpty()) {
    return QImage();
  }
  QString key = iconUrl.toString();
  const QString prefix = QStringLiteral("image://favicon/");
  if (key.startsWith(prefix)) {
    key = key.mid(prefix.size());
  }
  key = RemoteFaviconProvider::normalizeKey(key);
  QMutexLocker locker(&m_faviconStore->mutex);
  return m_faviconStore->cache.value(key);
}

bool TabHostClient::enabled() const { return isGlobalEnabled(); }

bool TabHostClient::connected() const {
  return m_connected && m_rpcSock &&
         m_rpcSock->state() == QLocalSocket::ConnectedState;
}

bool TabHostClient::ensureConnected(const QString &windowId, int width,
                                    int height, double dpr) {
  if (!enabled()) {
    return false;
  }
  if (connected()) {
    return true;
  }

  const QString wid = windowId.isEmpty()
                          ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                          : windowId;

  if (connectRpcAndHandshake(wid, width, height, dpr)) {
    return true;
  }

  const QString bootLockPath =
      TabHostIpc::socketDirectory() +
      QStringLiteral("/mb-th-%1.boot.lock").arg(TabHostIpc::profileHash());
  const int bootFd = ::open(bootLockPath.toUtf8().constData(),
                            O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (bootFd >= 0) {
    while (::flock(bootFd, LOCK_EX) != 0 && errno == EINTR) {
    }
  }

  bool ok = connectRpcAndHandshake(wid, width, height, dpr);
  if (!ok && spawnTabHostDaemon()) {
    QElapsedTimer timer;
    timer.start();
    bool retriedSpawn = false;
    while (timer.elapsed() < 6000) {
      if (connectRpcAndHandshake(wid, width, height, dpr)) {
        ok = true;
        break;
      }
      if (!retriedSpawn && timer.elapsed() > 1200 &&
          !QFile::exists(TabHostIpc::rpcSocketPath())) {
        retriedSpawn = true;
        spawnTabHostDaemon();
      }
      ::usleep(15000);
    }
  }

  if (bootFd >= 0) {
    ::flock(bootFd, LOCK_UN);
    ::close(bootFd);
  }

  return ok;
}

bool TabHostClient::spawnTabHostDaemon() {
  const QString binPath = resolveTabHostBinary();
  if (binPath.isEmpty()) {
    qWarning() << "TabHostClient: morph-tab-host binary not found";
    return false;
  }

  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.remove(QStringLiteral("LD_PRELOAD"));
  env.remove(QStringLiteral("DESKTOP_FILE_HINT"));
  env.remove(QStringLiteral("MORPH_WINDOW_SLOT"));
  env.remove(QStringLiteral("APP_ID"));
  env.remove(QStringLiteral("QTWEBENGINE_REMOTE_DEBUGGING"));
  if (s_preferredCdpPort > 0) {
    env.insert(QStringLiteral("MORPH_TABHOST_CDP_REQUESTED"),
               QStringLiteral("1"));
  }
  env.insert(QStringLiteral("QSG_RENDER_LOOP"), QStringLiteral("basic"));
  if (!env.contains(QStringLiteral("QT_QPA_PLATFORM"))) {
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
  }

  const QStringList envList = env.toStringList();
  QList<QByteArray> rawEnv;
  rawEnv.reserve(envList.size() + 1);
  QList<char *> envp;
  envp.reserve(envList.size() + 1);
  for (const QString &entry : envList) {
    rawEnv.append(entry.toUtf8());
    envp.append(rawEnv.last().data());
  }
  envp.append(nullptr);

  const QByteArray binUtf8 = binPath.toUtf8();
  char *argv[] = {const_cast<char *>(binUtf8.constData()), nullptr};

  const pid_t pid = ::fork();
  if (pid < 0) {
    return false;
  }
  if (pid == 0) {
    ::setsid();
    const pid_t grand = ::fork();
    if (grand > 0) {
      ::_exit(0);
    }
    const int devNull = ::open("/dev/null", O_RDWR);
    if (devNull >= 0) {
      ::dup2(devNull, STDIN_FILENO);
      if (devNull > STDERR_FILENO) {
        ::close(devNull);
      }
    }
    ::execve(binUtf8.constData(), argv, envp.data());
    ::_exit(127);
  }
  while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
  }
  return true;
}

bool TabHostClient::connectRpcAndHandshake(const QString &windowId, int width,
                                           int height, double dpr) {
  if (m_rpcSock) {
    m_rpcSock->disconnect(this);
    m_rpcSock->close();
    m_rpcSock->deleteLater();
    m_rpcSock = nullptr;
  }
  m_rpcBuf.clear();

  auto *sock = new QLocalSocket(this);
  sock->connectToServer(TabHostIpc::rpcSocketPath());
  if (!sock->waitForConnected(150)) {
    sock->deleteLater();
    return false;
  }

  m_rpcSock = sock;
  m_windowId = windowId;

  const QString reqId = QStringLiteral("hello-%1").arg(m_nextReqId++);
  const QVariantMap hello{
      {QStringLiteral("type"), QStringLiteral("hello")},
      {QStringLiteral("requestId"), reqId},
      {QStringLiteral("pid"),
       static_cast<qint64>(QCoreApplication::applicationPid())},
      {QStringLiteral("windowId"), m_windowId},
      {QStringLiteral("width"), qMax(1, width)},
      {QStringLiteral("height"), qMax(1, height)},
      {QStringLiteral("dpr"), dpr > 0.1 ? dpr : 1.0},
      {QStringLiteral("cdpPort"), s_preferredCdpPort},
  };
  sock->write(TabHostIpc::encodeRpcFrame(hello));
  sock->flush();

  QElapsedTimer timer;
  timer.start();
  bool acked = false;
  while (timer.elapsed() < 2500 && !acked) {
    if (!sock->waitForReadyRead(200)) {
      if (sock->state() != QLocalSocket::ConnectedState) {
        break;
      }
      continue;
    }
    m_rpcBuf.append(sock->readAll());
    QVariantMap msg;
    while (TabHostIpc::tryDecodeRpcFrame(m_rpcBuf, msg) > 0) {
      if (msg.value(QStringLiteral("type")).toString() ==
              QStringLiteral("helloAck") &&
          msg.value(QStringLiteral("requestId")).toString() == reqId) {
        m_clientId = msg.value(QStringLiteral("clientId")).toULongLong();
        acked = true;
      } else {
        m_deferredEvents.append(msg);
      }
    }
  }

  if (!acked || m_clientId == 0) {
    m_rpcSock->deleteLater();
    m_rpcSock = nullptr;
    return false;
  }

  connect(m_rpcSock, &QLocalSocket::readyRead, this,
          &TabHostClient::handleRpcReadyRead);
  connect(m_rpcSock, &QLocalSocket::disconnected, this,
          &TabHostClient::handleRpcDisconnected);

  m_connected = true;
  connectShmSocket();
  Q_EMIT connectedChanged();

  if (!m_deferredEvents.isEmpty()) {
    QTimer::singleShot(0, this, &TabHostClient::flushDeferredEvents);
  }
  return true;
}

void TabHostClient::connectShmSocket() {
  closeShmSocket();
  const int fd =
      TabHostIpc::connectSeqPacketClient(TabHostIpc::shmSocketPath());
  if (fd < 0) {
    qWarning() << "TabHostClient: failed to connect SHM socket";
    return;
  }
  m_shmFd = fd;
  m_shmNotifier = new QSocketNotifier(m_shmFd, QSocketNotifier::Read, this);
  connect(m_shmNotifier, &QSocketNotifier::activated, this,
          &TabHostClient::handleShmReadyRead);

  TabHostIpc::ShmPacket hello;
  hello.type = static_cast<uint32_t>(TabHostIpc::PacketType::ClientHello);
  hello.clientId = m_clientId;
  TabHostIpc::sendShmPacket(m_shmFd, hello);
}

void TabHostClient::closeShmSocket() {
  if (m_shmNotifier) {
    m_shmNotifier->setEnabled(false);
    m_shmNotifier->deleteLater();
    m_shmNotifier = nullptr;
  }
  if (m_shmFd >= 0) {
    ::close(m_shmFd);
    m_shmFd = -1;
  }
}

void TabHostClient::sendRpcMessage(const QVariantMap &msg) {
  if (!connected()) {
    return;
  }
  m_rpcSock->write(TabHostIpc::encodeRpcFrame(msg));
  m_rpcSock->flush();
}

QVariantMap TabHostClient::sendSyncRpc(QVariantMap msg, int timeoutMs) {
  if (!connected()) {
    return QVariantMap();
  }
  const QString reqId = QStringLiteral("r-%1").arg(m_nextReqId++);
  msg.insert(QStringLiteral("requestId"), reqId);
  m_rpcSock->write(TabHostIpc::encodeRpcFrame(msg));
  m_rpcSock->flush();

  m_insideSyncRpc = true;
  QElapsedTimer timer;
  timer.start();
  QVariantMap reply;
  while (timer.elapsed() < timeoutMs) {
    if (m_syncReplies.contains(reqId)) {
      reply = m_syncReplies.take(reqId);
      break;
    }
    if (m_rpcSock->bytesAvailable() > 0) {
      m_rpcBuf.append(m_rpcSock->readAll());
      drainRpcMessages(true);
      continue;
    }
    const int remaining =
        qMax(10, static_cast<int>(timeoutMs - timer.elapsed()));
    if (!m_rpcSock->waitForReadyRead(qMin(remaining, 100))) {
      if (m_rpcSock->state() != QLocalSocket::ConnectedState) {
        break;
      }
    }
    if (m_rpcSock->bytesAvailable() > 0) {
      m_rpcBuf.append(m_rpcSock->readAll());
      drainRpcMessages(true);
    }
  }
  m_insideSyncRpc = false;

  if (!m_deferredEvents.isEmpty() && !m_deferredFlushScheduled) {
    m_deferredFlushScheduled = true;
    QTimer::singleShot(0, this, &TabHostClient::flushDeferredEvents);
  }
  return reply;
}

void TabHostClient::handleRpcReadyRead() {
  if (!m_rpcSock) {
    return;
  }
  m_rpcBuf.append(m_rpcSock->readAll());
  drainRpcMessages(m_insideSyncRpc);
}

void TabHostClient::drainRpcMessages(bool deferEvents) {
  QVariantMap msg;
  while (true) {
    const int rc = TabHostIpc::tryDecodeRpcFrame(m_rpcBuf, msg);
    if (rc < 0) {
      if (m_rpcSock) {
        m_rpcSock->close();
      }
      return;
    }
    if (rc == 0) {
      break;
    }
    const QString type = msg.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("reply")) {
      const QString rid = msg.value(QStringLiteral("requestId")).toString();
      m_syncReplies.insert(rid, msg);
      continue;
    }
    if (deferEvents) {
      m_deferredEvents.append(msg);
    } else {
      dispatchEventMessage(msg);
    }
  }
}

void TabHostClient::flushDeferredEvents() {
  m_deferredFlushScheduled = false;
  while (!m_deferredEvents.isEmpty()) {
    const QVariantMap msg = m_deferredEvents.takeFirst();
    dispatchEventMessage(msg);
  }
}

void TabHostClient::dispatchEventMessage(const QVariantMap &msg) {
  const QString type = msg.value(QStringLiteral("type")).toString();
  const qulonglong tabId = msg.value(QStringLiteral("tabId")).toULongLong();

  if (type == QStringLiteral("tabStateChanged")) {
    Q_EMIT tabStateChanged(tabId, msg.value(QStringLiteral("state")).toMap());
  } else if (type == QStringLiteral("tabFaviconUpdated")) {
    const QString iconUrl = msg.value(QStringLiteral("iconUrl")).toString();
    const QByteArray pngB64 =
        msg.value(QStringLiteral("pngBase64")).toByteArray();
    QString effectiveIconUrl;
    if (!pngB64.isEmpty() && !iconUrl.isEmpty()) {
      const QImage img =
          QImage::fromData(QByteArray::fromBase64(pngB64), "PNG");
      if (!img.isNull() && m_faviconStore) {
        QString key = iconUrl;
        const QString prefix = QStringLiteral("image://favicon/");
        if (key.startsWith(prefix)) {
          key = key.mid(prefix.size());
        }
        key = RemoteFaviconProvider::normalizeKey(key);
        {
          QMutexLocker locker(&m_faviconStore->mutex);
          m_faviconStore->cache.insert(key, img);
        }
        if (m_jsEngine) {
          takeOrAttachFaviconProvider(m_jsEngine);
        }
        effectiveIconUrl = iconUrl;
      }
    }
    Q_EMIT tabFaviconUpdated(tabId, QUrl(effectiveIconUrl));
  } else if (type == QStringLiteral("selectionStateChanged")) {
    Q_EMIT selectionStateChanged(
        tabId, msg.value(QStringLiteral("selection")).toMap());
  } else if (type == QStringLiteral("inputMethodStateChanged")) {
    Q_EMIT inputMethodStateChanged(
        tabId, msg.value(QStringLiteral("imState")).toMap());
  } else if (type == QStringLiteral("tooltipRequested")) {
    Q_EMIT tooltipRequested(tabId,
                            msg.value(QStringLiteral("tooltip")).toMap());
  } else if (type == QStringLiteral("autofillSuggestions")) {
    Q_EMIT autofillSuggestionsChanged(
        tabId, msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("autofillSavePrompt")) {
    Q_EMIT autofillSavePromptRequested(
        tabId, msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("linkHovered")) {
    Q_EMIT linkHovered(tabId, msg.value(QStringLiteral("url")).toString());
  } else if (type == QStringLiteral("cursorShapeChanged")) {
    Q_EMIT cursorShapeChanged(tabId,
                              msg.value(QStringLiteral("shape")).toInt());
  } else if (type == QStringLiteral("loadingChanged")) {
    Q_EMIT loadingChanged(tabId, msg.value(QStringLiteral("loadInfo")).toMap());
  } else if (type == QStringLiteral("jsResult")) {
    const quint64 cbid = msg.value(QStringLiteral("callbackId")).toULongLong();
    const QVariant res = msg.value(QStringLiteral("result"));
    if (m_jsCallbacks.contains(cbid)) {
      QJSValue cb = m_jsCallbacks.take(cbid);
      if (cb.isCallable()) {
        QJSEngine *jsEng =
            m_jsEngine ? static_cast<QJSEngine *>(m_jsEngine) : qjsEngine(this);
        if (jsEng) {
          cb.call(QJSValueList{jsEng->toScriptValue(res)});
        } else {
          cb.call(QJSValueList{});
        }
      }
    }
    Q_EMIT jsResultReceived(tabId, cbid, res);
  } else if (type == QStringLiteral("dialogRequest")) {
    Q_EMIT dialogRequested(tabId, msg.value(QStringLiteral("kind")).toString(),
                           msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("findFinished")) {
    Q_EMIT findFinished(tabId, msg.value(QStringLiteral("text")).toString(),
                        msg.value(QStringLiteral("activeMatch")).toInt(),
                        msg.value(QStringLiteral("numberOfMatches")).toInt());
  } else if (type == QStringLiteral("contextMenu")) {
    Q_EMIT contextMenuRequested(tabId,
                                msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("fullscreenRequested")) {
    Q_EMIT fullscreenRequested(tabId,
                               msg.value(QStringLiteral("toggleOn")).toBool());
  } else if (type == QStringLiteral("windowCloseRequested")) {
    Q_EMIT windowCloseRequested(tabId);
  } else if (type == QStringLiteral("customSchemeRequested")) {
    Q_EMIT customSchemeRequested(tabId,
                                 msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("pdfPrintingFinished")) {
    Q_EMIT pdfPrintingFinished(tabId,
                               msg.value(QStringLiteral("filePath")).toString(),
                               msg.value(QStringLiteral("success")).toBool());
  } else if (type == QStringLiteral("printRequested")) {
    Q_EMIT printRequested(tabId);
  } else if (type == QStringLiteral("newWindowRequested")) {
    Q_EMIT newWindowRequested(tabId,
                              msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("remoteTabAttached")) {
    Q_EMIT remoteTabAttached(
        tabId, msg.value(QStringLiteral("insertIndex"), -1).toInt(),
        msg.value(QStringLiteral("makeActive"), true).toBool(),
        msg.value(QStringLiteral("state")).toMap());
  } else if (type == QStringLiteral("downloadRequested")) {
    Q_EMIT downloadRequested(msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("downloadUpdated")) {
    Q_EMIT downloadUpdated(msg.value(QStringLiteral("payload")).toMap());
  } else if (type == QStringLiteral("clipboardUpdated")) {
    const QVariantMap payload = msg.value(QStringLiteral("payload")).toMap();
    if (!payload.isEmpty()) {
      Morph::applyClipboardPayload(payload);
    } else {
      const QString txt = msg.value(QStringLiteral("text")).toString();
      if (!txt.isEmpty()) {
        QVariantMap fallback;
        fallback.insert(QStringLiteral("text"), txt);
        Morph::applyClipboardPayload(fallback);
      }
    }
  } else if (type == QStringLiteral("openSearchResult")) {
    const QString reqId = msg.value(QStringLiteral("requestId")).toString();
    if (m_openSearchCallbacks.contains(reqId)) {
      QJSValue cb = m_openSearchCallbacks.take(reqId);
      QJSEngine *jsEng =
          m_jsEngine ? static_cast<QJSEngine *>(m_jsEngine) : qjsEngine(this);
      if (cb.isCallable() && jsEng) {
        cb.call(QJSValueList{
            jsEng->toScriptValue(msg.value(QStringLiteral("result")))});
      }
    }
  }
}

void TabHostClient::handleRpcDisconnected() {
  m_connected = false;
  closeShmSocket();
  Q_EMIT connectedChanged();
}

void TabHostClient::handleShmReadyRead() {
  TabHostIpc::ShmPacket pkt;
  int recvFd = -1;
  bool again = false;
  bool eof = false;

  while (TabHostIpc::recvShmPacket(m_shmFd, pkt, recvFd, &again, &eof)) {
    if (static_cast<TabHostIpc::PacketType>(pkt.type) !=
        TabHostIpc::PacketType::FrameNotify) {
      if (recvFd >= 0) {
        ::close(recvFd);
        recvFd = -1;
      }
      continue;
    }

    if (recvFd >= 0) {
      size_t totalBytes = 0;
      const size_t rawSlotBytes =
          static_cast<size_t>(pkt.width) * 4U * static_cast<size_t>(pkt.height);
      const size_t alignedSlotSize = (rawSlotBytes + 4095U) & ~size_t(4095U);
      totalBytes = TabHostIpc::SHM_HEADER_SIZE +
                   alignedSlotSize * TabHostIpc::SHM_BUFFER_COUNT;

      void *mapped = ::mmap(nullptr, totalBytes, PROT_READ | PROT_WRITE,
                            MAP_SHARED, recvFd, 0);
      if (mapped != MAP_FAILED) {
        auto newMap = std::make_shared<SharedShmMapping>();
        newMap->fd = recvFd;
        newMap->base = mapped;
        newMap->bytes = totalBytes;
        newMap->generation = pkt.generation;
        newMap->width = pkt.width;
        newMap->height = pkt.height;
        newMap->dpr = pkt.dpr > 0.1 ? pkt.dpr : 1.0;

        QMutexLocker locker(&m_shmMutex);
        m_shmMapping = newMap;
      } else {
        ::close(recvFd);
      }
      recvFd = -1;
    }

    if (RemoteTabViewport *vp = m_viewports.value(pkt.tabId, nullptr)) {
      vp->notifyFrameUpdated(pkt.generation, pkt.slotIndex, pkt.frameSeq);
    }
  }

  if (eof) {
    closeShmSocket();
  }
}

void TabHostClient::sendShmInputPacket(TabHostIpc::ShmPacket pkt) {
  if (m_shmFd < 0) {
    return;
  }
  pkt.clientId = m_clientId;
  TabHostIpc::sendShmPacket(m_shmFd, pkt);
}

void TabHostClient::registerViewport(qulonglong tabId, RemoteTabViewport *vp) {
  if (tabId > 0 && vp) {
    m_viewports.insert(tabId, vp);
  }
}

void TabHostClient::unregisterViewport(qulonglong tabId,
                                       RemoteTabViewport *vp) {
  if (m_viewports.value(tabId, nullptr) == vp) {
    m_viewports.remove(tabId);
  }
}

std::shared_ptr<SharedShmMapping> TabHostClient::currentShmMapping() const {
  QMutexLocker locker(&m_shmMutex);
  return m_shmMapping;
}

qulonglong TabHostClient::createTab(const QVariantMap &params) {
  if (!ensureConnected(m_windowId)) {
    return 0;
  }
  QVariantMap req = params;
  req.insert(QStringLiteral("type"), QStringLiteral("createTab"));
  const QVariantMap rep = sendSyncRpc(req);
  return rep.value(QStringLiteral("ok")).toBool()
             ? rep.value(QStringLiteral("tabId")).toULongLong()
             : 0;
}

QVariantMap TabHostClient::attachTab(qulonglong tabId, bool makeActive) {
  if (!ensureConnected(m_windowId)) {
    return QVariantMap();
  }
  return sendSyncRpc(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("attachTab")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("makeActive"), makeActive},
  });
}

bool TabHostClient::parkTab(qulonglong tabId, qint64 targetPid,
                            const QString &targetWindowHint) {
  if (!connected() || tabId == 0) {
    return false;
  }
  const QVariantMap rep = sendSyncRpc(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("parkTab")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("targetPid"), targetPid},
      {QStringLiteral("targetWindowHint"), targetWindowHint},
  });
  return rep.value(QStringLiteral("ok")).toBool();
}

bool TabHostClient::transferTab(qulonglong tabId, const QString &targetWindowId,
                                int insertIndex, bool makeActive) {
  if (!connected() || tabId == 0 || targetWindowId.isEmpty()) {
    return false;
  }
  const QVariantMap rep = sendSyncRpc(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("transferTab")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("targetWindowId"), targetWindowId},
      {QStringLiteral("insertIndex"), insertIndex},
      {QStringLiteral("makeActive"), makeActive},
  });
  return rep.value(QStringLiteral("ok")).toBool();
}

void TabHostClient::setActiveTab(qulonglong tabId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("setActiveTab")},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::closeTab(qulonglong tabId) {
  if (tabId == 0) {
    return;
  }
  m_viewports.remove(tabId);
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("closeTab")},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::setTabUrl(qulonglong tabId, const QUrl &url) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("setUrl")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("url"), url.toString()},
  });
}

void TabHostClient::setTabDesktopMode(qulonglong tabId, bool desktopMode) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("setDesktopMode")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("desktopMode"), desktopMode},
  });
}

void TabHostClient::setTabZoomFactor(qulonglong tabId, double zoomFactor) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("setZoomFactor")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("zoomFactor"), zoomFactor},
  });
}

void TabHostClient::reload(qulonglong tabId) {
  sendRpcMessage(QVariantMap{{QStringLiteral("type"), QStringLiteral("reload")},
                             {QStringLiteral("tabId"), tabId}});
}

void TabHostClient::reloadAndBypassCache(qulonglong tabId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("reloadAndBypassCache")},
      {QStringLiteral("tabId"), tabId}});
}

void TabHostClient::stop(qulonglong tabId) {
  sendRpcMessage(QVariantMap{{QStringLiteral("type"), QStringLiteral("stop")},
                             {QStringLiteral("tabId"), tabId}});
}

void TabHostClient::goBack(qulonglong tabId) {
  sendRpcMessage(QVariantMap{{QStringLiteral("type"), QStringLiteral("goBack")},
                             {QStringLiteral("tabId"), tabId}});
}

void TabHostClient::goForward(qulonglong tabId) {
  sendRpcMessage(
      QVariantMap{{QStringLiteral("type"), QStringLiteral("goForward")},
                  {QStringLiteral("tabId"), tabId}});
}

void TabHostClient::goBackOrForward(qulonglong tabId, int offset) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("goBackOrForward")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("offset"), offset},
  });
}

void TabHostClient::runJavaScript(qulonglong tabId, const QString &code,
                                  const QJSValue &callback) {
  const quint64 cbid = m_nextCbId++;
  if (callback.isCallable()) {
    m_jsCallbacks.insert(cbid, callback);
  }
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("runJavaScript")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("callbackId"), static_cast<qulonglong>(cbid)},
      {QStringLiteral("code"), code},
  });
}

void TabHostClient::findText(qulonglong tabId, const QString &text, int flags) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("findText")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("text"), text},
      {QStringLiteral("flags"), flags},
  });
}

void TabHostClient::triggerWebAction(qulonglong tabId, int action) {
  QVariantMap msg{
      {QStringLiteral("type"), QStringLiteral("triggerWebAction")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("action"), action},
  };
  // Only attach clipboardText for QWebEnginePage::Paste (6) and
  // QWebEnginePage::PasteAndMatchStyle (11) so non-paste actions never
  // overwrite or clear rich/image clipboard data.
  if (action == 6 || action == 11) {
    if (QClipboard *cb = QGuiApplication::clipboard()) {
      const QString txt = cb->text();
      if (!txt.isEmpty()) {
        msg.insert(QStringLiteral("clipboardText"), txt);
      }
    }
  }
  sendRpcMessage(msg);
}

void TabHostClient::moveSelectionBoundary(qulonglong tabId, bool isStart,
                                          double cssX, double cssY) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("moveSelectionBoundary")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("isStart"), isStart},
      {QStringLiteral("cssX"), cssX},
      {QStringLiteral("cssY"), cssY},
  });
}

void TabHostClient::clearPageSelection(qulonglong tabId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("clearPageSelection")},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::syncSelectionGeometry(qulonglong tabId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("syncSelectionGeometry")},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::resetCertificateError(qulonglong tabId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("resetCertificateError")},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::respondDialog(qulonglong tabId, const QString &kind,
                                  int dialogId, bool accepted,
                                  const QVariantMap &payload) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("respondDialog")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("kind"), kind},
      {QStringLiteral("dialogId"), dialogId},
      {QStringLiteral("accepted"), accepted},
      {QStringLiteral("payload"), payload},
  });
}

void TabHostClient::fullScreenCancelled(qulonglong tabId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("fullScreenCancelled")},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::printToPdf(qulonglong tabId, const QString &filePath,
                               int pageSizeId, int orientation) {
  if (tabId == 0 || filePath.isEmpty()) {
    return;
  }
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("printToPdf")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("filePath"), filePath},
      {QStringLiteral("pageSizeId"), pageSizeId},
      {QStringLiteral("orientation"), orientation},
  });
}

void TabHostClient::findOpenSearchDescriptors(qulonglong tabId,
                                              const QJSValue &callback) {
  const QString reqId = QStringLiteral("os-%1").arg(m_nextReqId++);
  if (callback.isCallable()) {
    m_openSearchCallbacks.insert(reqId, callback);
  }
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("findOpenSearchDescriptors")},
      {QStringLiteral("requestId"), reqId},
      {QStringLiteral("tabId"), tabId},
  });
}

void TabHostClient::setGlobalConfig(const QVariantMap &cfg) {
  if (!connected()) {
    return;
  }
  QVariantMap msg = cfg;
  msg.insert(QStringLiteral("type"), QStringLiteral("setGlobalConfig"));
  sendRpcMessage(msg);
}

QVariantList TabHostClient::listAllPermissions() {
  if (!connected()) {
    return QVariantList();
  }
  const QVariantMap rep = sendSyncRpc(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("listAllPermissions")}});
  return rep.value(QStringLiteral("permissions")).toList();
}

void TabHostClient::resetSitePermission(const QString &origin,
                                        int permissionType) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("resetSitePermission")},
      {QStringLiteral("origin"), origin},
      {QStringLiteral("permissionType"), permissionType},
  });
}

void TabHostClient::deleteAllCookies() {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("deleteAllCookies")}});
}

void TabHostClient::downloadAction(int downloadId, const QString &action,
                                   const QString &directory,
                                   const QString &fileName) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("downloadAction")},
      {QStringLiteral("downloadId"), downloadId},
      {QStringLiteral("action"), action},
      {QStringLiteral("directory"), directory},
      {QStringLiteral("fileName"), fileName},
  });
}

void TabHostClient::applyAutofillSuggestion(qulonglong tabId,
                                            const QString &kind,
                                            const QString &entryId,
                                            const QString &fieldId) {
  sendRpcMessage(QVariantMap{
      {QStringLiteral("type"), QStringLiteral("applyAutofillSuggestion")},
      {QStringLiteral("tabId"), tabId},
      {QStringLiteral("kind"), kind},
      {QStringLiteral("entryId"), entryId},
      {QStringLiteral("fieldId"), fieldId},
  });
}
