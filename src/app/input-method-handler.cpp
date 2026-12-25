#include "input-method-handler.h"

#include <QDebug>
#include <QGuiApplication>
#include <QInputMethod>

#include "browser-utils.h"
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtGui/QHoverEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QNativeGestureEvent>
#include <QtGui/QStyleHints>
#include <QtGui/QWheelEvent>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

namespace {

bool isItemEffectivelyVisible(QQuickItem *item) {
  for (QQuickItem *cur = item; cur; cur = cur->parentItem()) {
    if (!cur->isVisible() || cur->opacity() <= 0.001) {
      return false;
    }
  }
  return item != nullptr;
}

QQuickItem *findItemByObjectName(QQuickItem *root, const QLatin1String &name) {
  if (!root) {
    return nullptr;
  }
  if (root->objectName() == name) {
    return root;
  }
  for (QQuickItem *child : root->childItems()) {
    if (QQuickItem *found = findItemByObjectName(child, name)) {
      return found;
    }
  }
  return nullptr;
}

QQuickItem *findAutoscrollOverlayRec(QQuickItem *root, const QPointF &scenePos) {
  if (!root) {
    return nullptr;
  }
  if (root->objectName() == QLatin1String("autoscrollOverlay")) {
    QQuickItem *parent = root->parentItem();
    if (parent && parent->isEnabled() && parent->width() > 0 &&
        parent->height() > 0 && root->property("eligible").toBool() &&
        isItemEffectivelyVisible(parent) &&
        parent->contains(parent->mapFromScene(scenePos))) {
      return root;
    }
  }
  const auto children = root->childItems();
  for (int i = children.size() - 1; i >= 0; --i) {
    if (QQuickItem *found = findAutoscrollOverlayRec(children.at(i), scenePos)) {
      return found;
    }
  }
  return nullptr;
}

QQuickItem *findAutoscrollOverlayAt(QQuickWindow *win, const QPointF &scenePos) {
  if (!win || !win->contentItem()) {
    return nullptr;
  }
  if (QQuickItem *sug = findItemByObjectName(
          win->contentItem(), QLatin1String("suggestionsOverlay"))) {
    if (sug->isEnabled() && isItemEffectivelyVisible(sug) &&
        sug->height() > 0 && sug->contains(sug->mapFromScene(scenePos))) {
      return nullptr;
    }
  }
  return findAutoscrollOverlayRec(win->contentItem(), scenePos);
}

QPointF mapSceneToOverlayParent(QQuickItem *overlay, const QPointF &scenePos) {
  QQuickItem *parent = overlay ? overlay->parentItem() : nullptr;
  return parent ? parent->mapFromScene(scenePos) : scenePos;
}

void stopAutoscrollOverlay(QPointer<QQuickItem> &overlay,
                           QPointer<QQuickWindow> &win) {
  if (overlay) {
    QMetaObject::invokeMethod(overlay, "stop", Qt::DirectConnection);
  }
  overlay.clear();
  win.clear();
}

QObject *findMorphInputHandler(QQuickItem *focusItem) {
  if (!focusItem) {
    return nullptr;
  }
  if (QObject *ih =
          focusItem->findChild<QObject *>(QStringLiteral("input_handler"))) {
    return ih;
  }
  for (QQuickItem *p = focusItem->parentItem(); p; p = p->parentItem()) {
    if (QObject *ih =
            p->findChild<QObject *>(QStringLiteral("input_handler"))) {
      return ih;
    }
    if (p->objectName() == QLatin1String("addressBarTextField")) {
      break;
    }
  }
  return nullptr;
}

bool isPopoverVisible(QObject *ih) {
  if (!ih) {
    return false;
  }
  QObject *popObj = ih->property("popover").value<QObject *>();
  return popObj && popObj->property("visible").toBool();
}

void ensureMorphSelectionPopover(QPointer<QQuickWindow> win,
                                 const QPointF &scenePos) {
  if (!win) {
    return;
  }
  QQuickItem *focusItem = win->activeFocusItem();
  QObject *ih = findMorphInputHandler(focusItem);
  if (!ih) {
    return;
  }
  QQuickItem *mainItem = ih->property("main").value<QQuickItem *>();
  QQuickItem *inputItem = ih->property("input").value<QQuickItem *>();
  QQuickItem *flickItem = ih->property("flickable").value<QQuickItem *>();
  if (!mainItem || !inputItem || !mainItem->isVisible()) {
    return;
  }
  if (mainItem->property("mobileHandleDragging").toBool()) {
    return;
  }
  if (!mainItem->property("mobileSelectionMode").toBool() &&
      mainItem->property("suppressDefaultPopover").toBool()) {
    return;
  }
  QQuickItem *hitArea = flickItem ? flickItem : mainItem;
  if (!hitArea->contains(hitArea->mapFromScene(scenePos))) {
    return;
  }
  if (isPopoverVisible(ih)) {
    return;
  }

  // Clear any stale/dangling popover reference before emitting pressAndHold
  // so unpatched Lomiri TextCursor::openPopover() won't abort with
  // TypeError: Property 'hide' of object TextInputPopover is not a function.
  const QVariant popVar = ih->property("popover");
  if (popVar.isValid() && !popVar.isNull()) {
    ih->setProperty("popover", QVariant());
  }

  if (mainItem->property("selectByMouse").toBool() ||
      mainItem->property("mobileSelectionMode").toBool()) {
    const QPointF inputPt = inputItem->mapFromScene(scenePos);
    QVariant posVar;
    const bool ok = QMetaObject::invokeMethod(
        ih, "cursorPosition", Qt::DirectConnection,
        Q_RETURN_ARG(QVariant, posVar), Q_ARG(QVariant, inputPt.x()),
        Q_ARG(QVariant, inputPt.y()));
    const int selStart = inputItem->property("selectionStart").toInt();
    const int selEnd = inputItem->property("selectionEnd").toInt();
    const int minSel = qMin(selStart, selEnd);
    const int maxSel = qMax(selStart, selEnd);
    const QString selectedText = inputItem->property("selectedText").toString();
    if (ok && posVar.isValid()) {
      const int clickedPos = posVar.toInt();
      if (selectedText.isEmpty() || clickedPos < minSel ||
          clickedPos > maxSel) {
        inputItem->setProperty("cursorPosition", clickedPos);
        QMetaObject::invokeMethod(inputItem, "selectWord",
                                  Qt::DirectConnection);
      }
    } else if (selectedText.isEmpty()) {
      QMetaObject::invokeMethod(inputItem, "selectWord", Qt::DirectConnection);
    }
  }

  QMetaObject::invokeMethod(ih, "pressAndHold", Qt::DirectConnection,
                            Q_ARG(int, -1), Q_ARG(bool, false));
}

bool isPointInFocusedMorphTextField(QQuickWindow *win,
                                    const QPointF &scenePos) {
  if (!win) {
    return false;
  }
  QObject *ih = findMorphInputHandler(win->activeFocusItem());
  if (!ih) {
    return false;
  }
  QQuickItem *mainItem = ih->property("main").value<QQuickItem *>();
  QQuickItem *flickItem = ih->property("flickable").value<QQuickItem *>();
  if (!mainItem || !mainItem->isVisible()) {
    return false;
  }
  if (mainItem->property("mobileHandleDragging").toBool()) {
    return false;
  }
  if (!mainItem->property("mobileSelectionMode").toBool() &&
      mainItem->property("suppressDefaultPopover").toBool()) {
    return false;
  }
  QQuickItem *hitArea = flickItem ? flickItem : mainItem;
  return hitArea->contains(hitArea->mapFromScene(scenePos));
}

void clearStaleSelectionState(QPointer<QQuickWindow> win) {
  if (!win) {
    return;
  }
  QQuickItem *focusItem = win->activeFocusItem();
  QObject *ih = findMorphInputHandler(focusItem);
  if (!ih) {
    return;
  }
  const QString st = ih->property("state").toString();
  if ((st == QLatin1String("selection") || st == QLatin1String("inactive")) &&
      !ih->property("suppressReleaseEvent").toBool()) {
    QQuickItem *mainItem = ih->property("main").value<QQuickItem *>();
    if (mainItem && mainItem->hasActiveFocus()) {
      ih->setProperty("state", QString());
    }
  }
}

} // namespace

inputMethodHandler::inputMethodHandler(QObject *parent) : QObject(parent) {
  m_longPressTimer.setSingleShot(true);
  m_longPressTimer.setInterval(480);
  QObject::connect(&m_longPressTimer, &QTimer::timeout, this, [this]() {
    if (m_interactionSeq != m_longPressSeq || !m_longPressWindow) {
      return;
    }
    QObject *ih = findMorphInputHandler(m_longPressWindow->activeFocusItem());
    if (!ih || isPopoverVisible(ih)) {
      return;
    }
    ensureMorphSelectionPopover(m_longPressWindow, m_longPressScenePos);
    if (isPopoverVisible(ih) ||
        ih->property("state").toString() == QLatin1String("selection")) {
      ih->setProperty("suppressReleaseEvent", true);
      QQuickItem *mainItem = ih->property("main").value<QQuickItem *>();
      if (mainItem && mainItem->property("mobileSelectionMode").toBool() &&
          mainItem->property("suppressDefaultPopover").toBool()) {
        m_suppressReleaseButton = Qt::LeftButton;
      }
    }
  });
}

bool inputMethodHandler::eventFilter(QObject *obj, QEvent *event) {
  if (m_autoscrollOverlay) {
    const bool active = m_autoscrollOverlay->property("active").toBool();
    const bool pending =
        m_autoscrollOverlay->property("candidatePending").toBool();
    if (!active && !pending) {
      m_autoscrollOverlay.clear();
      m_autoscrollWindow.clear();
    } else if (auto *win = qobject_cast<QQuickWindow *>(obj);
               win && win == m_autoscrollWindow) {
      if (event->type() == QEvent::MouseMove) {
        auto *me = static_cast<QMouseEvent *>(event);
        const QPointF pt =
            mapSceneToOverlayParent(m_autoscrollOverlay, me->scenePosition());
        QMetaObject::invokeMethod(m_autoscrollOverlay, "updatePointer",
                                  Qt::DirectConnection, Q_ARG(QVariant, pt.x()),
                                  Q_ARG(QVariant, pt.y()));
        if (active) {
          event->accept();
          return true;
        }
      } else if (event->type() == QEvent::HoverMove) {
        auto *he = static_cast<QHoverEvent *>(event);
        const QPointF pt =
            mapSceneToOverlayParent(m_autoscrollOverlay, he->scenePosition());
        QMetaObject::invokeMethod(m_autoscrollOverlay, "updatePointer",
                                  Qt::DirectConnection, Q_ARG(QVariant, pt.x()),
                                  Q_ARG(QVariant, pt.y()));
        if (active) {
          event->accept();
          return true;
        }
      } else if (event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (active) {
          stopAutoscrollOverlay(m_autoscrollOverlay, m_autoscrollWindow);
          m_suppressReleaseButton = me->button();
          event->accept();
          return true;
        } else if (me->button() != Qt::MiddleButton) {
          stopAutoscrollOverlay(m_autoscrollOverlay, m_autoscrollWindow);
        }
      } else if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::MiddleButton) {
          const QPointF pt =
              mapSceneToOverlayParent(m_autoscrollOverlay, me->scenePosition());
          QMetaObject::invokeMethod(m_autoscrollOverlay, "handleMiddleRelease",
                                    Qt::DirectConnection,
                                    Q_ARG(QVariant, pt.x()),
                                    Q_ARG(QVariant, pt.y()));
          if (!m_autoscrollOverlay->property("active").toBool() &&
              !m_autoscrollOverlay->property("candidatePending").toBool()) {
            m_autoscrollOverlay.clear();
            m_autoscrollWindow.clear();
          }
          if (active) {
            event->accept();
            return true;
          }
        }
      } else if (event->type() == QEvent::Wheel) {
        if (!BrowserUtils::s_sendingSyntheticWheel) {
          stopAutoscrollOverlay(m_autoscrollOverlay, m_autoscrollWindow);
        }
      } else if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
          stopAutoscrollOverlay(m_autoscrollOverlay, m_autoscrollWindow);
          if (active) {
            event->accept();
            return true;
          }
        }
      } else if (event->type() == QEvent::WindowDeactivate ||
                 event->type() == QEvent::FocusOut ||
                 event->type() == QEvent::Hide) {
        stopAutoscrollOverlay(m_autoscrollOverlay, m_autoscrollWindow);
      }
    } else if (event->type() == QEvent::ApplicationStateChange &&
               QGuiApplication::applicationState() != Qt::ApplicationActive) {
      stopAutoscrollOverlay(m_autoscrollOverlay, m_autoscrollWindow);
    }
  }

  if (m_suppressReleaseButton != Qt::NoButton) {
    if (qobject_cast<QQuickWindow *>(obj)) {
      if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == m_suppressReleaseButton) {
          m_suppressReleaseButton = Qt::NoButton;
          event->accept();
          return true;
        }
      } else if (event->type() == QEvent::ContextMenu &&
                 m_suppressReleaseButton == Qt::RightButton) {
        event->accept();
        return true;
      } else if (event->type() == QEvent::MouseButtonPress) {
        m_suppressReleaseButton = Qt::NoButton;
      }
    }
  }

  if (event->type() == QEvent::MouseButtonPress) {
    if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
      ++m_interactionSeq;
      m_longPressTimer.stop();
      auto *me = static_cast<QMouseEvent *>(event);
      if (me->button() == Qt::MiddleButton &&
          me->modifiers() == Qt::NoModifier) {
        if (QQuickItem *overlay =
                findAutoscrollOverlayAt(win, me->scenePosition())) {
          const QPointF pt =
              mapSceneToOverlayParent(overlay, me->scenePosition());
          m_autoscrollOverlay = overlay;
          m_autoscrollWindow = win;
          QMetaObject::invokeMethod(overlay, "beginCandidate",
                                    Qt::DirectConnection,
                                    Q_ARG(QVariant, pt.x()),
                                    Q_ARG(QVariant, pt.y()));
          if (overlay->property("active").toBool()) {
            event->accept();
            return true;
          }
          if (!overlay->property("candidatePending").toBool()) {
            m_autoscrollOverlay.clear();
            m_autoscrollWindow.clear();
          }
        }
      } else if (me->button() == Qt::LeftButton) {
        clearStaleSelectionState(win);
        const QPointF scenePos = me->scenePosition();
        if (isPointInFocusedMorphTextField(win, scenePos)) {
          m_longPressWindow = win;
          m_longPressScenePos = scenePos;
          m_longPressSeq = m_interactionSeq;
          m_longPressTimer.start();
        }
      }
    }
  } else if (event->type() == QEvent::MouseMove) {
    if (m_longPressTimer.isActive()) {
      if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
        if (win == m_longPressWindow) {
          auto *me = static_cast<QMouseEvent *>(event);
          const int dragDist =
              qMax(10, QGuiApplication::styleHints()->startDragDistance());
          if ((me->scenePosition() - m_longPressScenePos).manhattanLength() >
              dragDist) {
            m_longPressTimer.stop();
          }
        }
      }
    }
  } else if (event->type() == QEvent::KeyPress ||
             event->type() == QEvent::TouchBegin ||
             event->type() == QEvent::Wheel) {
    if (qobject_cast<QQuickWindow *>(obj)) {
      ++m_interactionSeq;
      m_longPressTimer.stop();
    }
  } else if (event->type() == QEvent::MouseButtonDblClick) {
    if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
      m_longPressTimer.stop();
      auto *me = static_cast<QMouseEvent *>(event);
      if (me->button() == Qt::LeftButton) {
        QObject *ih = findMorphInputHandler(win->activeFocusItem());
        QQuickItem *mainItem =
            ih ? ih->property("main").value<QQuickItem *>() : nullptr;
        if (mainItem && mainItem->property("mobileSelectionMode").toBool()) {
          // In narrow-window mobile selection mode, double-click / double-tap
          // must not select text or open selection UI (long-press triggers word
          // selection).
          if (isPointInFocusedMorphTextField(win, me->scenePosition())) {
            QQuickItem *inputItem =
                ih ? ih->property("input").value<QQuickItem *>() : nullptr;
            if (inputItem &&
                !inputItem->property("selectedText").toString().isEmpty()) {
              QMetaObject::invokeMethod(inputItem, "deselect",
                                        Qt::DirectConnection);
            }
            event->accept();
            return true;
          }
          return false;
        }
        const QPointF scenePos = me->scenePosition();
        const quint64 seq = m_interactionSeq;
        QPointer<QQuickWindow> safeWin(win);
        QPointer<inputMethodHandler> safeSelf(this);
        QTimer::singleShot(0, win, [safeSelf, safeWin, scenePos, seq]() {
          if (!safeSelf || safeSelf->m_interactionSeq != seq) {
            return;
          }
          ensureMorphSelectionPopover(safeWin, scenePos);
        });
      }
    }
  } else if (event->type() == QEvent::MouseButtonRelease) {
    if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
      m_longPressTimer.stop();
      auto *me = static_cast<QMouseEvent *>(event);
      if (me->button() == Qt::LeftButton) {
        const quint64 seq = m_interactionSeq;
        QPointer<QQuickWindow> safeWin(win);
        QPointer<inputMethodHandler> safeSelf(this);
        QTimer::singleShot(0, win, [safeSelf, safeWin, seq]() {
          if (!safeSelf || safeSelf->m_interactionSeq != seq) {
            return;
          }
          clearStaleSelectionState(safeWin);
        });
      }
    }
  } else if (event->type() == QEvent::NativeGesture) {
    auto *ge = static_cast<QNativeGestureEvent *>(event);
    if (ge->gestureType() == Qt::ZoomNativeGesture) {
      if (!BrowserUtils::s_desktopMode) {
        double zoom = BrowserUtils::s_currentZoomFactor;
        // Allow zoom-out when zoom > 1.0; stop only when at or below 1.0 (100%)
        if (ge->value() < 0.0 && zoom <= 1.02) {
          event->accept();
          return true;
        }
        // Allow zoom-in when zoom < 3.0; stop only when at or above 3.0 (300%)
        if (ge->value() > 0.0 && zoom >= 2.98) {
          event->accept();
          return true;
        }
      }
    } else if (ge->gestureType() == Qt::SmartZoomNativeGesture) {
      if (!BrowserUtils::s_desktopMode) {
        event->accept();
        return true;
      }
    }
  } else if (event->type() == QEvent::Wheel) {
    auto *we = static_cast<QWheelEvent *>(event);
    if (we->modifiers() & Qt::ControlModifier) {
      if (!BrowserUtils::s_desktopMode) {
        double zoom = BrowserUtils::s_currentZoomFactor;
        // Allow zoom-out when zoom > 1.0; stop only when at or below 1.0 (100%)
        if (we->angleDelta().y() < 0 && zoom <= 1.02) {
          event->accept();
          return true;
        }
        // Allow zoom-in when zoom < 3.0; stop only when at or above 3.0 (300%)
        if (we->angleDelta().y() > 0 && zoom >= 2.98) {
          event->accept();
          return true;
        }
      }
    }
  }

  // only process input method related events
  if (event->type() != QEvent::InputMethod) {
    return false;
  }

  // the text field objects in the browser do not have object names.
  if (obj->objectName() != "") {
    return false;
  }

  // qDebug() << "input event, object is " << obj->objectName() << " is window ?
  // " << obj->isWindowType() << " is widget ? " << obj->isWidgetType();;

  // get info about the event
  QInputMethodEvent *inputevent = static_cast<QInputMethodEvent *>(event);

  // qDebug() << "input event, predit string: " << inputevent->preeditString()
  // << " commit string: " << inputevent->commitString();

  if (!inputevent->commitString().isEmpty()) {
    QChar lastCharOfCommitString =
        inputevent->commitString()[inputevent->commitString().length() - 1];

    // numbers and special chars do automatically commit, no reset done here as
    // it would change the keyboard mode
    if ((lastCharOfCommitString != QStringLiteral("'")) &&
        (lastCharOfCommitString != QStringLiteral(" ")) &&
        !lastCharOfCommitString.isLetter()) {
      return false;
    }
  }

  // check the request contains information about the text format
  bool hasTextFormatInfo = false;

  for (auto attribute : inputevent->attributes()) {
    if (attribute.type == QInputMethodEvent::TextFormat) {
      // qDebug() << "text format found.";
      hasTextFormatInfo = true;
    }
  }

  // reset if there is no text format provided
  if (!hasTextFormatInfo && QGuiApplication::inputMethod()) {
    QGuiApplication::inputMethod()->reset();
  }

  return false;
}
