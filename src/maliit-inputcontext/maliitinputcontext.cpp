#include "maliitinputcontext.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QLibrary>
#include <QtCore/QTimer>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusMetaType>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>
#include <QtGui/QGuiApplication>
#include <QtGui/QInputMethod>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QTextCharFormat>
#include <QtGui/QWindow>

namespace {
struct GioGSettingsApi {
  using SchemaSourceDefaultFn = void *(*)();
  using SchemaSourceLookupFn = void *(*)(void *, const char *, int);
  using SchemaUnrefFn = void (*)(void *);
  using SettingsNewFn = void *(*)(const char *);
  using SettingsGetBoolFn = int (*)(void *, const char *);
  using ObjectUnrefFn = void (*)(void *);

  QLibrary lib;
  SchemaSourceDefaultFn schemaSourceDefault = nullptr;
  SchemaSourceLookupFn schemaSourceLookup = nullptr;
  SchemaUnrefFn schemaUnref = nullptr;
  SettingsNewFn settingsNew = nullptr;
  SettingsGetBoolFn settingsGetBool = nullptr;
  ObjectUnrefFn objectUnref = nullptr;
  void *lomiriShellSettings = nullptr;
  void *maliitSettings = nullptr;
  bool initialized = false;

  void init() {
    if (initialized) {
      return;
    }
    initialized = true;
    lib.setFileNameAndVersion(QStringLiteral("gio-2.0"), 0);
    if (!lib.load()) {
      lib.setFileName(QStringLiteral("libgio-2.0.so.0"));
      if (!lib.load()) {
        return;
      }
    }
    schemaSourceDefault = reinterpret_cast<SchemaSourceDefaultFn>(
        lib.resolve("g_settings_schema_source_get_default"));
    schemaSourceLookup = reinterpret_cast<SchemaSourceLookupFn>(
        lib.resolve("g_settings_schema_source_lookup"));
    schemaUnref =
        reinterpret_cast<SchemaUnrefFn>(lib.resolve("g_settings_schema_unref"));
    settingsNew =
        reinterpret_cast<SettingsNewFn>(lib.resolve("g_settings_new"));
    settingsGetBool = reinterpret_cast<SettingsGetBoolFn>(
        lib.resolve("g_settings_get_boolean"));
    objectUnref =
        reinterpret_cast<ObjectUnrefFn>(lib.resolve("g_object_unref"));
    if (!schemaSourceDefault || !schemaSourceLookup || !schemaUnref ||
        !settingsNew || !settingsGetBool || !objectUnref) {
      return;
    }
    void *src = schemaSourceDefault();
    if (!src) {
      return;
    }
    if (void *s = schemaSourceLookup(src, "com.lomiri.Shell", 1)) {
      schemaUnref(s);
      lomiriShellSettings = settingsNew("com.lomiri.Shell");
    }
    if (void *s = schemaSourceLookup(src, "org.maliit.keyboard.maliit", 1)) {
      schemaUnref(s);
      maliitSettings = settingsNew("org.maliit.keyboard.maliit");
    }
  }

  ~GioGSettingsApi() {
    if (objectUnref) {
      if (lomiriShellSettings)
        objectUnref(lomiriShellSettings);
      if (maliitSettings)
        objectUnref(maliitSettings);
    }
  }
};

GioGSettingsApi &gioApi() {
  static GioGSettingsApi api;
  api.init();
  return api;
}

const QString kMaliitServerService = QStringLiteral("org.maliit.server");
const QString kMaliitAddressPath = QStringLiteral("/org/maliit/server/address");
const QString kMaliitAddressIface = QStringLiteral("org.maliit.Server.Address");
const QString kUiServerPath =
    QStringLiteral("/com/meego/inputmethod/uiserver1");
const QString kUiServerIface =
    QStringLiteral("com.meego.inputmethod.uiserver1");
const QString kInputContextPath =
    QStringLiteral("/com/meego/inputmethod/inputcontext");

int mapContentType(Qt::InputMethodHints hints) {
  if (hints & (Qt::ImhDigitsOnly | Qt::ImhFormattedNumbersOnly)) {
    return 1; // NumberContentType
  }
  if (hints & Qt::ImhDialableCharactersOnly) {
    return 2; // PhoneNumberContentType
  }
  if (hints & Qt::ImhEmailCharactersOnly) {
    return 3; // EmailContentType
  }
  if (hints & Qt::ImhUrlCharactersOnly) {
    return 4; // UrlContentType
  }
  return 0; // FreeTextContentType
}

int mapEnterKeyType(Qt::EnterKeyType enterKey) {
  switch (enterKey) {
  case Qt::EnterKeyReturn:
    return 1;
  case Qt::EnterKeyDone:
    return 2;
  case Qt::EnterKeyGo:
    return 3;
  case Qt::EnterKeySend:
    return 4;
  case Qt::EnterKeySearch:
    return 5;
  case Qt::EnterKeyNext:
    return 6;
  case Qt::EnterKeyPrevious:
    return 7;
  case Qt::EnterKeyDefault:
  default:
    return 0;
  }
}
} // namespace

QDBusArgument &operator<<(QDBusArgument &arg,
                          const MaliitPreeditTextFormat &fmt) {
  arg.beginStructure();
  arg << fmt.start << fmt.length << fmt.preeditFace;
  arg.endStructure();
  return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg,
                                MaliitPreeditTextFormat &fmt) {
  arg.beginStructure();
  arg >> fmt.start >> fmt.length >> fmt.preeditFace;
  arg.endStructure();
  return arg;
}

// --- D-Bus Adaptor ---

MaliitInputContextAdaptor::MaliitInputContextAdaptor(MaliitInputContext *ctx)
    : QDBusAbstractAdaptor(ctx), m_ctx(ctx) {}

void MaliitInputContextAdaptor::activationLostEvent() {
  m_ctx->onActivationLostEvent();
}
void MaliitInputContextAdaptor::imInitiatedHide() {
  m_ctx->onImInitiatedHide();
}

void MaliitInputContextAdaptor::commitString(const QString &string,
                                             int replacementStart,
                                             int replacementLength,
                                             int cursorPos) {
  m_ctx->onCommitString(string, replacementStart, replacementLength, cursorPos);
}

void MaliitInputContextAdaptor::updatePreedit(
    const QString &string, const QList<MaliitPreeditTextFormat> &preeditFormats,
    int replacementStart, int replacementLength, int cursorPos) {
  m_ctx->onUpdatePreedit(string, preeditFormats, replacementStart,
                         replacementLength, cursorPos);
}

void MaliitInputContextAdaptor::keyEvent(int type, int key, int modifiers,
                                         const QString &text, bool autoRepeat,
                                         int count, uchar requestType) {
  m_ctx->onKeyEvent(type, key, modifiers, text, autoRepeat, count, requestType);
}

void MaliitInputContextAdaptor::updateInputMethodArea(int x, int y, int width,
                                                      int height) {
  m_ctx->onUpdateInputMethodArea(QRect(x, y, width, height));
}

void MaliitInputContextAdaptor::setGlobalCorrectionEnabled(bool) {}

bool MaliitInputContextAdaptor::preeditRectangle(int &x, int &y, int &width,
                                                 int &height) {
  x = y = width = height = 0;
  return false;
}

void MaliitInputContextAdaptor::setRedirectKeys(bool) {}
void MaliitInputContextAdaptor::setDetectableAutoRepeat(bool) {}

void MaliitInputContextAdaptor::setSelection(int start, int length) {
  m_ctx->onSetSelection(start, length);
}

bool MaliitInputContextAdaptor::selection(QString &text) {
  bool valid = false;
  m_ctx->onSelection(valid, text);
  return valid;
}

void MaliitInputContextAdaptor::setLanguage(const QString &language) {
  m_ctx->onSetLanguage(language);
}

void MaliitInputContextAdaptor::notifyExtendedAttributeChanged(
    int, const QString &, const QString &, const QString &,
    const QDBusVariant &) {}

// --- MaliitInputContext ---

MaliitInputContext::MaliitInputContext()
    : QPlatformInputContext(),
      m_connection(QStringLiteral("maliit-unconnected")),
      m_connectionName(QStringLiteral("maliit-peer-%1")
                           .arg(QCoreApplication::applicationPid())),
      m_locale(QLocale::system()) {
  qRegisterMetaType<MaliitPreeditTextFormat>("MaliitPreeditTextFormat");
  qRegisterMetaType<QList<MaliitPreeditTextFormat>>(
      "QList<MaliitPreeditTextFormat>");
  qDBusRegisterMetaType<MaliitPreeditTextFormat>();
  qDBusRegisterMetaType<QList<MaliitPreeditTextFormat>>();

  m_adaptor = new MaliitInputContextAdaptor(this);

  QDBusConnection bus = QDBusConnection::sessionBus();
  if (bus.isConnected()) {
    m_watcher =
        new QDBusServiceWatcher(kMaliitServerService, bus,
                                QDBusServiceWatcher::WatchForRegistration |
                                    QDBusServiceWatcher::WatchForUnregistration,
                                this);
    connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this,
            &MaliitInputContext::onMaliitServiceRegistered);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this,
            &MaliitInputContext::onMaliitServiceUnregistered);
  }

  if (qApp) {
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this,
            &MaliitInputContext::onApplicationStateChanged);
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this,
            &MaliitInputContext::onFocusWindowChanged);
  }

  m_lastOskEnabled = isLomiriOskEnabled();
  m_oskPolicyTimer = new QTimer(this);
  m_oskPolicyTimer->setInterval(250);
  connect(m_oskPolicyTimer, &QTimer::timeout, this,
          &MaliitInputContext::syncLomiriOskPolicy);

  const QByteArray fixedAddr = qgetenv("MALIIT_SERVER_ADDRESS");
  if (!fixedAddr.isEmpty()) {
    connectPeer(QString::fromUtf8(fixedAddr));
  } else {
    queryServerAddressAsync();
  }
}

MaliitInputContext::~MaliitInputContext() {
  if (m_inputPanelVisible && m_connection.isConnected()) {
    callServerAsync(QStringLiteral("hideInputMethod"));
  }
  disconnectServer();
}

bool MaliitInputContext::isValid() const { return true; }

bool MaliitInputContext::hasCapability(Capability capability) const {
  if (capability == HiddenTextCapability) {
    return true;
  }
  return false;
}

void MaliitInputContext::queryServerAddressAsync() {
  if (m_queryingAddress) {
    return;
  }
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    return;
  }
  m_queryingAddress = true;
  QDBusMessage msg = QDBusMessage::createMethodCall(
      kMaliitServerService, kMaliitAddressPath,
      QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
  msg << kMaliitAddressIface << QStringLiteral("address");

  QDBusPendingCall call = bus.asyncCall(msg, 1500);
  auto *watcher = new QDBusPendingCallWatcher(call, this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
    m_queryingAddress = false;
    QDBusPendingReply<QDBusVariant> reply = *watcher;
    watcher->deleteLater();
    if (reply.isValid()) {
      const QString addr = reply.value().variant().toString();
      if (!addr.isEmpty()) {
        connectPeer(addr);
      }
    }
  });
}

void MaliitInputContext::connectPeer(const QString &address) {
  if (address.isEmpty()) {
    return;
  }
  if (m_connection.isConnected() && m_serverAddress == address) {
    return;
  }
  disconnectServer();
  m_serverAddress = address;

  static int s_connSeq = 0;
  m_connectionName = QStringLiteral("maliit-peer-%1-%2")
                         .arg(QCoreApplication::applicationPid())
                         .arg(++s_connSeq);

  QDBusConnection conn =
      QDBusConnection::connectToPeer(address, m_connectionName);
  if (!conn.isConnected()) {
    QDBusConnection::disconnectFromPeer(m_connectionName);
    return;
  }
  m_connection = conn;
  m_connection.registerObject(kInputContextPath, this);

  if (m_pendingShow && isObjectInputMethodEnabled(m_focusObject)) {
    m_pendingShow = false;
    showInputPanel();
  } else if (m_focusObject && isObjectInputMethodEnabled(m_focusObject)) {
    m_active = true;
    callServerAsync(QStringLiteral("activateContext"));
    sendWidgetState(true);
  }
}

void MaliitInputContext::disconnectServer() {
  if (m_connection.isConnected()) {
    m_connection.unregisterObject(kInputContextPath);
    QDBusConnection::disconnectFromPeer(m_connectionName);
  }
  m_connection = QDBusConnection(QStringLiteral("maliit-unconnected"));
  m_active = false;
}

bool MaliitInputContext::ensureConnected() {
  if (m_connection.isConnected()) {
    return true;
  }
  if (!m_serverAddress.isEmpty()) {
    connectPeer(m_serverAddress);
    if (m_connection.isConnected()) {
      return true;
    }
  }
  const QByteArray fixedAddr = qgetenv("MALIIT_SERVER_ADDRESS");
  if (!fixedAddr.isEmpty()) {
    connectPeer(QString::fromUtf8(fixedAddr));
    return m_connection.isConnected();
  }
  queryServerAddressAsync();
  return false;
}

void MaliitInputContext::callServerAsync(const QString &method,
                                         const QVariantList &args) {
  if (!m_connection.isConnected()) {
    return;
  }
  QDBusMessage msg = QDBusMessage::createMethodCall(QString(), kUiServerPath,
                                                    kUiServerIface, method);
  if (!args.isEmpty()) {
    msg.setArguments(args);
  }
  m_connection.send(msg);
}

bool MaliitInputContext::isObjectInputMethodEnabled(QObject *obj) const {
  if (!obj) {
    return false;
  }
  QInputMethodQueryEvent query(Qt::ImEnabled);
  QCoreApplication::sendEvent(obj, &query);
  if (query.value(Qt::ImEnabled).isValid()) {
    return query.value(Qt::ImEnabled).toBool();
  }
  return inputMethodAccepted();
}

bool MaliitInputContext::isLomiriOskEnabled() const {
  // On Lomiri 24.04 desktop/windowed mode with a hardware keyboard attached,
  // Lomiri Shell hides the OSK surface unless always-show-osk is enabled,
  // while maliit-server may still emit updateInputMethodArea because Lomiri's
  // legacy com.lomiri.keyboard.maliit schema is absent. Mirror Lomiri Shell's
  // exact rule (OrientedShell.qml): OSK is active iff no physical keyboard is
  // attached (osk-switch-visible == false) OR always-show-osk == true.
  GioGSettingsApi &gio = gioApi();
  if (gio.maliitSettings && gio.settingsGetBool) {
    if (gio.settingsGetBool(gio.maliitSettings, "stay-hidden")) {
      return false;
    }
  }
  if (gio.lomiriShellSettings && gio.settingsGetBool) {
    const bool hasHwKeyboard =
        gio.settingsGetBool(gio.lomiriShellSettings, "osk-switch-visible") != 0;
    const bool alwaysShowOsk =
        gio.settingsGetBool(gio.lomiriShellSettings, "always-show-osk") != 0;
    if (hasHwKeyboard && !alwaysShowOsk) {
      return false;
    }
  }
  return true;
}

void MaliitInputContext::updateOskPolicyTimer() {
  if (!m_oskPolicyTimer) {
    return;
  }
  const bool appActive =
      qGuiApp && qGuiApp->applicationState() == Qt::ApplicationActive;
  const bool needWatch =
      appActive && (m_inputPanelVisible || !m_keyboardRect.isEmpty() ||
                    (m_focusObject && isObjectInputMethodEnabled(m_focusObject)));
  if (needWatch) {
    if (!m_oskPolicyTimer->isActive()) {
      m_oskPolicyTimer->start();
    }
  } else if (m_oskPolicyTimer->isActive()) {
    m_oskPolicyTimer->stop();
  }
}

void MaliitInputContext::syncLomiriOskPolicy() {
  const bool enabled = isLomiriOskEnabled();
  if (!enabled) {
    m_lastOskEnabled = false;
    m_pendingShow = false;
    if (m_inputPanelVisible || !m_keyboardRect.isEmpty()) {
      if (m_connection.isConnected()) {
        callServerAsync(QStringLiteral("hideInputMethod"));
      }
      setVisibleAndRect(false, QRectF());
    }
    return;
  }
  const bool becameEnabled = !m_lastOskEnabled;
  m_lastOskEnabled = true;
  if (becameEnabled && qGuiApp &&
      qGuiApp->applicationState() == Qt::ApplicationActive &&
      !m_inputPanelVisible && m_focusObject &&
      isObjectInputMethodEnabled(m_focusObject)) {
    showInputPanel();
  }
}

QVariantMap MaliitInputContext::collectWidgetState(bool focused) const {
  QVariantMap state;
  state.insert(QStringLiteral("focusState"), focused);

  QWindow *win = QGuiApplication::focusWindow();
  if (win) {
    state.insert(QStringLiteral("winId"), qulonglong(win->winId()));
  }

  if (!focused || !m_focusObject) {
    return state;
  }

  QInputMethodQueryEvent query(Qt::ImHints | Qt::ImCursorRectangle |
                               Qt::ImSurroundingText | Qt::ImCursorPosition |
                               Qt::ImAnchorPosition | Qt::ImEnterKeyType);
  QCoreApplication::sendEvent(m_focusObject.data(), &query);

  const Qt::InputMethodHints hints =
      static_cast<Qt::InputMethodHints>(query.value(Qt::ImHints).toInt());
  const bool hiddenText = hints.testFlag(Qt::ImhHiddenText);
  const bool sensitive = hints.testFlag(Qt::ImhSensitiveData);
  const bool prediction =
      !hiddenText && !sensitive && !hints.testFlag(Qt::ImhNoPredictiveText);
  const bool autoCap = !hiddenText && !hints.testFlag(Qt::ImhNoAutoUppercase) &&
                       !hints.testFlag(Qt::ImhUrlCharactersOnly) &&
                       !hints.testFlag(Qt::ImhEmailCharactersOnly);

  state.insert(QStringLiteral("contentType"), mapContentType(hints));
  state.insert(QStringLiteral("hiddenText"), hiddenText);
  state.insert(QStringLiteral("predictionEnabled"), prediction);
  state.insert(QStringLiteral("correctionEnabled"), prediction);
  state.insert(QStringLiteral("autocapitalizationEnabled"), autoCap);
  state.insert(QStringLiteral("enterKeyType"),
               mapEnterKeyType(static_cast<Qt::EnterKeyType>(
                   query.value(Qt::ImEnterKeyType).toInt())));

  const QVariant surr = query.value(Qt::ImSurroundingText);
  if (surr.isValid()) {
    state.insert(QStringLiteral("surroundingText"), surr.toString());
  }
  const QVariant curPos = query.value(Qt::ImCursorPosition);
  const QVariant ancPos = query.value(Qt::ImAnchorPosition);
  if (curPos.isValid()) {
    state.insert(QStringLiteral("cursorPosition"), curPos.toInt());
  }
  if (ancPos.isValid()) {
    state.insert(QStringLiteral("anchorPosition"), ancPos.toInt());
  }
  if (curPos.isValid() && ancPos.isValid()) {
    state.insert(QStringLiteral("hasSelection"),
                 curPos.toInt() != ancPos.toInt());
  }

  QRectF cursorRect = query.value(Qt::ImCursorRectangle).toRectF();
  if (!cursorRect.isNull() && qGuiApp && qGuiApp->inputMethod()) {
    cursorRect =
        qGuiApp->inputMethod()->inputItemTransform().mapRect(cursorRect);
    state.insert(QStringLiteral("cursorRectangle"), cursorRect.toRect());
  }

  return state;
}

void MaliitInputContext::sendWidgetState(bool focusChanged) {
  if (!m_connection.isConnected()) {
    return;
  }
  const bool accepted = isObjectInputMethodEnabled(m_focusObject);
  QVariantList args;
  args << QVariant::fromValue(collectWidgetState(accepted)) << focusChanged;
  callServerAsync(QStringLiteral("updateWidgetInformation"), args);
}

void MaliitInputContext::setVisibleAndRect(bool visible, const QRectF &rect) {
  const bool visChanged = (m_inputPanelVisible != visible);
  const bool rectChanged = (m_keyboardRect != rect);
  m_inputPanelVisible = visible;
  m_keyboardRect = rect;
  if (rectChanged) {
    emitKeyboardRectChanged();
  }
  if (visChanged) {
    emitInputPanelVisibleChanged();
  }
  updateOskPolicyTimer();
}

void MaliitInputContext::reset() {
  if (!m_preedit.isEmpty() && m_focusObject) {
    m_preedit.clear();
    QInputMethodEvent ev;
    QCoreApplication::sendEvent(m_focusObject.data(), &ev);
  } else {
    m_preedit.clear();
  }
  if (m_connection.isConnected()) {
    callServerAsync(QStringLiteral("reset"));
  }
}

void MaliitInputContext::commit() {
  if (!m_preedit.isEmpty() && m_focusObject) {
    QInputMethodEvent ev;
    ev.setCommitString(m_preedit);
    m_preedit.clear();
    QCoreApplication::sendEvent(m_focusObject.data(), &ev);
  } else {
    m_preedit.clear();
  }
  if (m_connection.isConnected()) {
    callServerAsync(QStringLiteral("reset"));
  }
}

void MaliitInputContext::update(Qt::InputMethodQueries queries) {
  if (QObject *fo = QGuiApplication::focusObject()) {
    m_focusObject = fo;
  }
  if (!m_focusObject) {
    return;
  }
  const bool accepted = isObjectInputMethodEnabled(m_focusObject);
  if (!accepted) {
    m_pendingShow = false;
    if (m_inputPanelVisible || m_active) {
      if (m_connection.isConnected()) {
        sendWidgetState(true);
        callServerAsync(QStringLiteral("hideInputMethod"));
      } else {
        setVisibleAndRect(false, QRectF());
      }
      m_active = false;
    }
    return;
  }

  if (queries & (Qt::ImEnabled | Qt::ImHints | Qt::ImCursorRectangle |
                 Qt::ImSurroundingText | Qt::ImCursorPosition |
                 Qt::ImAnchorPosition | Qt::ImEnterKeyType)) {
    if (ensureConnected()) {
      if (!m_active) {
        m_active = true;
        callServerAsync(QStringLiteral("activateContext"));
      }
      sendWidgetState((queries & Qt::ImEnabled) != 0);
    }
  }
  updateOskPolicyTimer();
}

void MaliitInputContext::invokeAction(QInputMethod::Action action,
                                      int cursorPosition) {
  if (action == QInputMethod::Click && !m_preedit.isEmpty()) {
    commit();
    Q_UNUSED(cursorPosition);
  }
}

bool MaliitInputContext::filterEvent(const QEvent *event) {
  Q_UNUSED(event);
  return false;
}

QRectF MaliitInputContext::keyboardRect() const { return m_keyboardRect; }

bool MaliitInputContext::isAnimating() const { return false; }

void MaliitInputContext::showInputPanel() {
  if (QObject *fo = QGuiApplication::focusObject()) {
    m_focusObject = fo;
  }
  if (!m_focusObject || !isObjectInputMethodEnabled(m_focusObject)) {
    return;
  }
  if (!isLomiriOskEnabled()) {
    m_lastOskEnabled = false;
    m_pendingShow = false;
    if (m_inputPanelVisible || !m_keyboardRect.isEmpty()) {
      setVisibleAndRect(false, QRectF());
    }
    updateOskPolicyTimer();
    return;
  }
  m_lastOskEnabled = true;
  if (!ensureConnected()) {
    m_pendingShow = true;
    updateOskPolicyTimer();
    return;
  }
  m_pendingShow = false;
  if (!m_active) {
    m_active = true;
    callServerAsync(QStringLiteral("activateContext"));
  }
  sendWidgetState(true);
  callServerAsync(QStringLiteral("showInputMethod"));
  updateOskPolicyTimer();
}

void MaliitInputContext::hideInputPanel() {
  m_pendingShow = false;
  if (m_connection.isConnected()) {
    callServerAsync(QStringLiteral("hideInputMethod"));
  } else if (m_inputPanelVisible || !m_keyboardRect.isEmpty()) {
    setVisibleAndRect(false, QRectF());
  }
}

bool MaliitInputContext::isInputPanelVisible() const {
  return m_inputPanelVisible;
}

QLocale MaliitInputContext::locale() const { return m_locale; }

Qt::LayoutDirection MaliitInputContext::inputDirection() const {
  return m_layoutDirection;
}

void MaliitInputContext::setFocusObject(QObject *object) {
  if (m_focusObject == object) {
    if (object && isObjectInputMethodEnabled(object) &&
        m_connection.isConnected()) {
      sendWidgetState(false);
    }
    return;
  }

  if (!m_preedit.isEmpty() && m_focusObject) {
    commit();
  }

  m_focusObject = object;

  const bool accepted = isObjectInputMethodEnabled(object);
  if (accepted) {
    if (ensureConnected()) {
      m_active = true;
      callServerAsync(QStringLiteral("activateContext"));
      sendWidgetState(true);
    }
  } else {
    m_pendingShow = false;
    if (m_connection.isConnected()) {
      sendWidgetState(true);
      if (m_inputPanelVisible) {
        callServerAsync(QStringLiteral("hideInputMethod"));
      }
    } else if (m_inputPanelVisible || !m_keyboardRect.isEmpty()) {
      setVisibleAndRect(false, QRectF());
    }
    m_active = false;
  }
  updateOskPolicyTimer();
}

void MaliitInputContext::onActivationLostEvent() {
  m_active = false;
  m_preedit.clear();
  if (m_inputPanelVisible || !m_keyboardRect.isEmpty()) {
    setVisibleAndRect(false, QRectF());
  }
}

void MaliitInputContext::onImInitiatedHide() {
  m_preedit.clear();
  setVisibleAndRect(false, QRectF());
}

void MaliitInputContext::onCommitString(const QString &string,
                                        int replacementStart,
                                        int replacementLength, int cursorPos) {
  QObject *target =
      m_focusObject ? m_focusObject.data() : QGuiApplication::focusObject();
  m_preedit.clear();
  if (!target) {
    return;
  }
  QList<QInputMethodEvent::Attribute> attrs;
  if (cursorPos >= 0) {
    attrs.append(QInputMethodEvent::Attribute(QInputMethodEvent::Selection,
                                              cursorPos, 0, QVariant()));
  }
  QInputMethodEvent ev(QString(), attrs);
  ev.setCommitString(string, replacementStart, replacementLength);
  QCoreApplication::sendEvent(target, &ev);
  sendWidgetState(false);
}

void MaliitInputContext::onUpdatePreedit(
    const QString &string, const QList<MaliitPreeditTextFormat> &preeditFormats,
    int replacementStart, int replacementLength, int cursorPos) {
  QObject *target =
      m_focusObject ? m_focusObject.data() : QGuiApplication::focusObject();
  m_preedit = string;
  if (!target) {
    return;
  }
  QList<QInputMethodEvent::Attribute> attrs;
  for (const auto &fmt : preeditFormats) {
    QTextCharFormat charFmt;
    if (fmt.preeditFace == 1) { // PreeditNoCandidates
      charFmt.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
    } else {
      charFmt.setUnderlineStyle(QTextCharFormat::SingleUnderline);
    }
    attrs.append(QInputMethodEvent::Attribute(QInputMethodEvent::TextFormat,
                                              fmt.start, fmt.length, charFmt));
  }
  if (cursorPos >= 0) {
    attrs.append(QInputMethodEvent::Attribute(QInputMethodEvent::Cursor,
                                              cursorPos, 1, QVariant()));
  }
  QInputMethodEvent ev(string, attrs);
  if (replacementStart != 0 || replacementLength != 0) {
    ev.setCommitString(QString(), replacementStart, replacementLength);
  }
  QCoreApplication::sendEvent(target, &ev);
}

void MaliitInputContext::onKeyEvent(int type, int key, int modifiers,
                                    const QString &text, bool autoRepeat,
                                    int count, uchar requestType) {
  Q_UNUSED(requestType);
  if (type != QEvent::KeyPress && type != QEvent::KeyRelease) {
    return;
  }
  QObject *target =
      m_focusObject ? m_focusObject.data() : QGuiApplication::focusObject();
  if (!target) {
    target = QGuiApplication::focusWindow();
  }
  if (!target) {
    return;
  }
  QKeyEvent ev(static_cast<QEvent::Type>(type), key,
               static_cast<Qt::KeyboardModifiers>(modifiers), text, autoRepeat,
               static_cast<ushort>(qMax(1, count)));
  QCoreApplication::sendEvent(target, &ev);
}

void MaliitInputContext::onUpdateInputMethodArea(const QRect &rect) {
  if (!isLomiriOskEnabled()) {
    setVisibleAndRect(false, QRectF());
    return;
  }
  const bool visible = (rect.width() > 0 && rect.height() > 0);
  setVisibleAndRect(visible, visible ? QRectF(rect) : QRectF());
}

void MaliitInputContext::onSetSelection(int start, int length) {
  QObject *target =
      m_focusObject ? m_focusObject.data() : QGuiApplication::focusObject();
  if (!target) {
    return;
  }
  QList<QInputMethodEvent::Attribute> attrs;
  attrs.append(QInputMethodEvent::Attribute(QInputMethodEvent::Selection, start,
                                            length, QVariant()));
  QInputMethodEvent ev(QString(), attrs);
  QCoreApplication::sendEvent(target, &ev);
}

void MaliitInputContext::onSelection(bool &valid, QString &text) {
  QObject *target =
      m_focusObject ? m_focusObject.data() : QGuiApplication::focusObject();
  if (!target) {
    valid = false;
    text.clear();
    return;
  }
  QInputMethodQueryEvent query(Qt::ImCurrentSelection);
  QCoreApplication::sendEvent(target, &query);
  const QVariant val = query.value(Qt::ImCurrentSelection);
  valid = val.isValid();
  text = val.toString();
}

void MaliitInputContext::onSetLanguage(const QString &language) {
  if (language.isEmpty()) {
    return;
  }
  const QLocale next(language);
  if (next != m_locale) {
    m_locale = next;
    emitLocaleChanged();
  }
  const Qt::LayoutDirection nextDir = m_locale.textDirection();
  if (nextDir != m_layoutDirection) {
    m_layoutDirection = nextDir;
    emitInputDirectionChanged(m_layoutDirection);
  }
}

void MaliitInputContext::onApplicationStateChanged(Qt::ApplicationState state) {
  if (state != Qt::ApplicationActive) {
    m_pendingShow = false;
    if (m_inputPanelVisible && m_connection.isConnected()) {
      callServerAsync(QStringLiteral("hideInputMethod"));
    }
    updateOskPolicyTimer();
  } else {
    syncLomiriOskPolicy();
    updateOskPolicyTimer();
  }
}

void MaliitInputContext::onFocusWindowChanged(QWindow *window) {
  if (!window) {
    m_pendingShow = false;
    if (m_inputPanelVisible && m_connection.isConnected()) {
      callServerAsync(QStringLiteral("hideInputMethod"));
    }
  }
}

void MaliitInputContext::onMaliitServiceRegistered(const QString &) {
  queryServerAddressAsync();
}

void MaliitInputContext::onMaliitServiceUnregistered(const QString &) {
  disconnectServer();
  m_serverAddress.clear();
  if (m_inputPanelVisible || !m_keyboardRect.isEmpty()) {
    setVisibleAndRect(false, QRectF());
  }
}
