/*
 * Qt 6 Maliit D-Bus Platform Input Context for Lomiri / Ubuntu Touch.
 * Speaks the Maliit peer-to-peer D-Bus protocol
 * (com.meego.inputmethod.uiserver1 / com.meego.inputmethod.inputcontext1) to
 * maliit-server.
 */

#ifndef MORPH_MALIIT_INPUT_CONTEXT_H
#define MORPH_MALIIT_INPUT_CONTEXT_H

#include <QtCore/QList>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QRectF>
#include <QtCore/QVariantMap>
#include <QtDBus/QDBusAbstractAdaptor>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusServiceWatcher>
#include <QtGui/qpa/qplatforminputcontext.h>

class QTimer;

struct MaliitPreeditTextFormat {
  int start = 0;
  int length = 0;
  int preeditFace = 0;
};

Q_DECLARE_METATYPE(MaliitPreeditTextFormat)
Q_DECLARE_METATYPE(QList<MaliitPreeditTextFormat>)

QDBusArgument &operator<<(QDBusArgument &arg,
                          const MaliitPreeditTextFormat &fmt);
const QDBusArgument &operator>>(const QDBusArgument &arg,
                                MaliitPreeditTextFormat &fmt);

class MaliitInputContext;

class MaliitInputContextAdaptor : public QDBusAbstractAdaptor {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "com.meego.inputmethod.inputcontext1")

public:
  explicit MaliitInputContextAdaptor(MaliitInputContext *ctx);

public Q_SLOTS:
  void activationLostEvent();
  void imInitiatedHide();
  void commitString(const QString &string, int replacementStart,
                    int replacementLength, int cursorPos);
  void updatePreedit(const QString &string,
                     const QList<MaliitPreeditTextFormat> &preeditFormats,
                     int replacementStart, int replacementLength,
                     int cursorPos);
  void keyEvent(int type, int key, int modifiers, const QString &text,
                bool autoRepeat, int count, uchar requestType);
  void updateInputMethodArea(int x, int y, int width, int height);
  void setGlobalCorrectionEnabled(bool enabled);
  bool preeditRectangle(int &x, int &y, int &width, int &height);
  void setRedirectKeys(bool enabled);
  void setDetectableAutoRepeat(bool enabled);
  void setSelection(int start, int length);
  bool selection(QString &text);
  void setLanguage(const QString &language);
  void notifyExtendedAttributeChanged(int id, const QString &target,
                                      const QString &targetItem,
                                      const QString &attribute,
                                      const QDBusVariant &value);

private:
  MaliitInputContext *m_ctx;
};

class MaliitInputContext : public QPlatformInputContext {
  Q_OBJECT

public:
  MaliitInputContext();
  ~MaliitInputContext() override;

  bool isValid() const override;
  bool hasCapability(Capability capability) const override;

  void reset() override;
  void commit() override;
  void update(Qt::InputMethodQueries queries) override;
  void invokeAction(QInputMethod::Action action, int cursorPosition) override;
  bool filterEvent(const QEvent *event) override;
  QRectF keyboardRect() const override;
  bool isAnimating() const override;
  void showInputPanel() override;
  void hideInputPanel() override;
  bool isInputPanelVisible() const override;
  QLocale locale() const override;
  Qt::LayoutDirection inputDirection() const override;
  void setFocusObject(QObject *object) override;

  // Called from MaliitInputContextAdaptor (D-Bus server callbacks)
  void onActivationLostEvent();
  void onImInitiatedHide();
  void onCommitString(const QString &string, int replacementStart,
                      int replacementLength, int cursorPos);
  void onUpdatePreedit(const QString &string,
                       const QList<MaliitPreeditTextFormat> &preeditFormats,
                       int replacementStart, int replacementLength,
                       int cursorPos);
  void onKeyEvent(int type, int key, int modifiers, const QString &text,
                  bool autoRepeat, int count, uchar requestType);
  void onUpdateInputMethodArea(const QRect &rect);
  void onSetSelection(int start, int length);
  void onSelection(bool &valid, QString &text);
  void onSetLanguage(const QString &language);

private Q_SLOTS:
  void onApplicationStateChanged(Qt::ApplicationState state);
  void onFocusWindowChanged(QWindow *window);
  void onMaliitServiceRegistered(const QString &serviceName);
  void onMaliitServiceUnregistered(const QString &serviceName);
  void syncLomiriOskPolicy();

private:
  bool ensureConnected();
  void disconnectServer();
  void queryServerAddressAsync();
  void connectPeer(const QString &address);
  void callServerAsync(const QString &method, const QVariantList &args = {});
  bool isObjectInputMethodEnabled(QObject *obj) const;
  bool isLomiriOskEnabled() const;
  void updateOskPolicyTimer();
  QVariantMap collectWidgetState(bool focused) const;
  void sendWidgetState(bool focusChanged);
  void setVisibleAndRect(bool visible, const QRectF &rect);

  QDBusConnection m_connection;
  QString m_connectionName;
  QString m_serverAddress;
  MaliitInputContextAdaptor *m_adaptor = nullptr;
  QDBusServiceWatcher *m_watcher = nullptr;
  QTimer *m_oskPolicyTimer = nullptr;

  QPointer<QObject> m_focusObject;
  QString m_preedit;
  QRectF m_keyboardRect;
  bool m_inputPanelVisible = false;
  bool m_lastOskEnabled = true;
  bool m_active = false;
  bool m_redirectKeys = false;
  bool m_pendingShow = false;
  bool m_queryingAddress = false;
  QLocale m_locale;
  Qt::LayoutDirection m_layoutDirection = Qt::LeftToRight;
};

#endif // MORPH_MALIIT_INPUT_CONTEXT_H
