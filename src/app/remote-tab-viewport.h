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

#ifndef __REMOTE_TAB_VIEWPORT_H__
#define __REMOTE_TAB_VIEWPORT_H__

#include <QImage>
#include <QMutex>
#include <QQuickItem>
#include <QSGTexture>
#include <QSet>

#include <cstdint>

class RemoteTabViewport : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(qulonglong tabId READ tabId WRITE setTabId NOTIFY tabIdChanged)
    Q_PROPERTY(bool activeTab READ activeTab WRITE setActiveTab NOTIFY activeTabChanged)
    Q_PROPERTY(bool loading READ loading WRITE setLoading NOTIFY loadingStateChanged)
    Q_PROPERTY(qreal lastHoverX READ lastHoverX NOTIFY lastHoverChanged)
    Q_PROPERTY(qreal lastHoverY READ lastHoverY NOTIFY lastHoverChanged)

public:
    explicit RemoteTabViewport(QQuickItem *parent = nullptr);
    ~RemoteTabViewport() override;

    qulonglong tabId() const { return m_tabId; }
    void setTabId(qulonglong tabId);

    bool activeTab() const { return m_activeTab; }
    void setActiveTab(bool active);

    bool loading() const { return m_loading; }
    void setLoading(bool loading);
    Q_INVOKABLE void emitLoadingChanged(const QVariant &loadingInfo);

    void notifyFrameUpdated(uint32_t generation, uint32_t slotIndex, uint64_t seq);
    Q_INVOKABLE QImage captureCurrentImage() const;
    Q_INVOKABLE void forwardWheelDelta(double pixelX, double pixelY,
                                       int angleX, int angleY,
                                       int buttons, int modifiers,
                                       bool inverted);
    Q_INVOKABLE void forwardWheelDeltaAt(double x, double y,
                                         double pixelX, double pixelY,
                                         int angleX, int angleY,
                                         int buttons, int modifiers,
                                         bool inverted);
    Q_INVOKABLE void setInputMethodState(bool editable, int hints, const QRectF &cursorRect, int tapSeq = 0);
    Q_INVOKABLE void setCursorShape(int shape);
    qreal lastHoverX() const { return m_lastHoverX; }
    qreal lastHoverY() const { return m_lastHoverY; }

Q_SIGNALS:
    void tabIdChanged();
    void activeTabChanged();
    void loadingStateChanged();
    void loadingChanged(const QVariant &loadingInfo);
    void lastHoverChanged();
    void pointerDismissed();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *ev) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

private:
    void sendResizeIfActive();
    void sendMousePacket(uint32_t type, QMouseEvent *event);
    void sendHoverPacket(uint32_t type, QHoverEvent *event);
    void sendKeyPacket(uint32_t type, QKeyEvent *event);
    void releaseStuckMouseButtons();

    qulonglong m_tabId = 0;
    bool m_activeTab = false;
    bool m_loading = false;
    bool m_editableFocused = false;
    int m_imHints = 0;
    int m_lastTapSeq = 0;
    QRectF m_imCursorRect;
    qreal m_lastHoverX = -1.0;
    qreal m_lastHoverY = -1.0;
    QPointF m_lastMousePos{0.0, 0.0};
    Qt::MouseButtons m_pressedButtons = Qt::NoButton;
    bool m_pressSawQpaButton = false;
    QSet<int> m_rpcPressedKeys;
    int m_lastCursorShape = Qt::ArrowCursor;
    uint32_t m_lastGen = 0;
    uint64_t m_lastSeq = 0;
    bool m_frameDirty = false;
    QSGTexture *m_texture = nullptr;
    mutable QMutex m_captureMutex;
    QImage m_lastCaptured;
};

#endif // __REMOTE_TAB_VIEWPORT_H__
