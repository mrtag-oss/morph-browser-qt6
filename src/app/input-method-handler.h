#ifndef INPUTMETHODHANDLER_H
#define INPUTMETHODHANDLER_H

#include <QObject>
#include <QEvent>
#include <QKeyEvent>
#include <QPointF>
#include <QPointer>
#include <QTimer>
#include <QtGlobal>

class QQuickItem;
class QQuickWindow;

class inputMethodHandler : public QObject
{
// Q_OBJECT
public:
    explicit inputMethodHandler(QObject *parent = 0);

public:
    bool eventFilter(QObject* obj, QEvent* event);

private:
    quint64 m_interactionSeq = 0;
    QTimer m_longPressTimer;
    QPointer<QQuickWindow> m_longPressWindow;
    QPointF m_longPressScenePos;
    quint64 m_longPressSeq = 0;
    QPointer<QQuickItem> m_autoscrollOverlay;
    QPointer<QQuickWindow> m_autoscrollWindow;
    Qt::MouseButton m_suppressReleaseButton = Qt::NoButton;
};

#endif
