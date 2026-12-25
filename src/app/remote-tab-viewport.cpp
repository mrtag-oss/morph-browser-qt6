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

#include "remote-tab-viewport.h"
#include "tabhost-client.h"
#include "tabhost-ipc.h"

#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QWheelEvent>

#include <algorithm>
#include <atomic>
#include <cstring>

using namespace Morph;

RemoteTabViewport::RemoteTabViewport(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setFlag(ItemAcceptsInputMethod, true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
}

RemoteTabViewport::~RemoteTabViewport()
{
    if (m_tabId > 0) {
        releaseStuckMouseButtons();
        m_rpcPressedKeys.clear();
        TabHostClient::instance()->unregisterViewport(m_tabId, this);
    }
    delete m_texture;
    m_texture = nullptr;
}

void RemoteTabViewport::setTabId(qulonglong tabId)
{
    if (m_tabId == tabId) {
        return;
    }
    if (m_tabId > 0) {
        releaseStuckMouseButtons();
        m_rpcPressedKeys.clear();
        TabHostClient::instance()->unregisterViewport(m_tabId, this);
    }
    m_tabId = tabId;
    if (m_tabId > 0) {
        TabHostClient::instance()->registerViewport(m_tabId, this);
        m_frameDirty = true;
    }
    Q_EMIT tabIdChanged();
    sendResizeIfActive();
    update();
}

void RemoteTabViewport::setActiveTab(bool active)
{
    if (m_activeTab == active) {
        return;
    }
    m_activeTab = active;
    Q_EMIT activeTabChanged();
    if (m_activeTab) {
        m_frameDirty = true;
        sendResizeIfActive();
        update();
    } else {
        releaseStuckMouseButtons();
        m_rpcPressedKeys.clear();
    }
}

void RemoteTabViewport::setLoading(bool loading)
{
    if (m_loading == loading) {
        return;
    }
    m_loading = loading;
    Q_EMIT loadingStateChanged();
}

void RemoteTabViewport::emitLoadingChanged(const QVariant &loadingInfo)
{
    Q_EMIT loadingChanged(loadingInfo);
}

void RemoteTabViewport::notifyFrameUpdated(uint32_t generation, uint32_t slotIndex, uint64_t seq)
{
    Q_UNUSED(slotIndex);
    if (generation != m_lastGen || seq > m_lastSeq) {
        m_lastGen = generation;
        m_lastSeq = seq;
        m_frameDirty = true;
        update();
    }
}

QImage RemoteTabViewport::captureCurrentImage() const
{
    QMutexLocker locker(&m_captureMutex);
    return m_lastCaptured.flipped(Qt::Vertical);
}

QSGNode *RemoteTabViewport::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(oldNode);
    const std::shared_ptr<SharedShmMapping> shm = TabHostClient::instance()->currentShmMapping();

    if (!shm || !shm->base || !window()) {
        return oldNode;
    }

    auto *hdr = reinterpret_cast<TabHostIpc::ShmControlHeader *>(shm->base);
    if (hdr->magic != TabHostIpc::SHM_MAGIC) {
        return oldNode;
    }

    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setTextureCoordinatesTransform(QSGSimpleTextureNode::MirrorVertically);
        node->setFiltering(QSGTexture::Linear);
    }

    if (m_frameDirty || !m_texture) {
        m_frameDirty = false;
        int32_t slot = hdr->latestSlot.load(std::memory_order_acquire);
        if (slot >= 0 && slot < static_cast<int32_t>(TabHostIpc::SHM_BUFFER_COUNT)) {
            hdr->readingSlot.store(slot, std::memory_order_seq_cst);
            // Re-read in case server switched right before readingSlot became visible.
            const int32_t latestNow = hdr->latestSlot.load(std::memory_order_seq_cst);
            if (latestNow >= 0 && latestNow < static_cast<int32_t>(TabHostIpc::SHM_BUFFER_COUNT) && latestNow != slot) {
                slot = latestNow;
                hdr->readingSlot.store(slot, std::memory_order_seq_cst);
            }
            std::atomic_thread_fence(std::memory_order_acquire);

            const auto *basePtr = reinterpret_cast<const uint8_t *>(shm->base);
            const uint8_t *src = basePtr + TabHostIpc::SHM_HEADER_SIZE + static_cast<size_t>(slot) * hdr->slotSize;

            const QImage frameImg(src,
                                  static_cast<int>(hdr->width),
                                  static_cast<int>(hdr->height),
                                  static_cast<qsizetype>(hdr->stride),
                                  QImage::Format_RGBA8888_Premultiplied);

            QSGTexture *nextTex = window()->createTextureFromImage(frameImg, QQuickWindow::TextureIsOpaque);
            if (nextTex) {
                delete m_texture;
                m_texture = nextTex;
                node->setTexture(m_texture);
                node->markDirty(QSGNode::DirtyMaterial);
            }

            {
                QMutexLocker locker(&m_captureMutex);
                m_lastCaptured = frameImg.copy();
            }

            hdr->readingSlot.store(-1, std::memory_order_release);
        }
    }

    node->setRect(boundingRect());
    return node;
}

void RemoteTabViewport::sendResizeIfActive()
{
    if (!m_activeTab || m_tabId == 0) {
        return;
    }
    const int w = static_cast<int>(qRound(width()));
    const int h = static_cast<int>(qRound(height()));
    if (w < 2 || h < 2) {
        return;
    }
    const double dpr = (window() && window()->effectiveDevicePixelRatio() > 0.1)
        ? window()->effectiveDevicePixelRatio()
        : 1.0;

    TabHostIpc::ShmPacket pkt;
    pkt.type = static_cast<uint32_t>(TabHostIpc::PacketType::ViewportResize);
    pkt.tabId = m_tabId;
    pkt.width = static_cast<uint32_t>(w);
    pkt.height = static_cast<uint32_t>(h);
    pkt.dpr = dpr;
    TabHostClient::instance()->sendShmInputPacket(pkt);
}

void RemoteTabViewport::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        sendResizeIfActive();
    }
}

void RemoteTabViewport::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange && value.window) {
        sendResizeIfActive();
    }
}

void RemoteTabViewport::sendMousePacket(uint32_t type, QMouseEvent *event)
{
    if (m_tabId == 0 || !event) {
        return;
    }
    TabHostIpc::ShmPacket pkt;
    pkt.type = type;
    pkt.tabId = m_tabId;
    pkt.x = event->position().x();
    pkt.y = event->position().y();
    pkt.button = static_cast<uint32_t>(event->button());
    pkt.buttons = static_cast<uint32_t>(event->buttons());
    pkt.modifiers = static_cast<uint32_t>(event->modifiers());
    TabHostClient::instance()->sendShmInputPacket(pkt);
}

void RemoteTabViewport::sendHoverPacket(uint32_t type, QHoverEvent *event)
{
    if (m_tabId == 0 || !event) {
        return;
    }
    TabHostIpc::ShmPacket pkt;
    pkt.type = type;
    pkt.tabId = m_tabId;
    pkt.x = event->position().x();
    pkt.y = event->position().y();
    pkt.dx = event->oldPosF().x();
    pkt.dy = event->oldPosF().y();
    pkt.modifiers = static_cast<uint32_t>(event->modifiers());
    TabHostClient::instance()->sendShmInputPacket(pkt);
}

void RemoteTabViewport::sendKeyPacket(uint32_t type, QKeyEvent *event)
{
    if (m_tabId == 0 || !event) {
        return;
    }
    const QByteArray textUtf8 = event->text().toUtf8();
    const bool isKeyPress = (type == static_cast<uint32_t>(TabHostIpc::PacketType::KeyPress));
    const int key = event->key();
    const bool isModKey = (key == Qt::Key_Shift || key == Qt::Key_Control
                           || key == Qt::Key_Alt || key == Qt::Key_Meta);
    const bool isPasteKey = isKeyPress && (
        event->matches(QKeySequence::Paste)
        || ((event->modifiers() & Qt::ControlModifier) && key == Qt::Key_V)
        || ((event->modifiers() & Qt::ShiftModifier) && key == Qt::Key_Insert));
    if (isPasteKey) {
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            const QString txt = cb->text();
            if (!txt.isEmpty()) {
                TabHostClient::instance()->sendRpcMessage(QVariantMap{
                    {QStringLiteral("type"), QStringLiteral("setClipboard")},
                    {QStringLiteral("text"), txt},
                });
            }
        }
        m_rpcPressedKeys.insert(key);
        // Send the paste key on the same ordered RPC channel as setClipboard so
        // morph-tab-host always updates its clipboard before Chromium handles Ctrl+V.
        TabHostClient::instance()->sendRpcMessage(QVariantMap{
            {QStringLiteral("type"), QStringLiteral("keyEventText")},
            {QStringLiteral("eventType"), QStringLiteral("press")},
            {QStringLiteral("tabId"), m_tabId},
            {QStringLiteral("key"), key},
            {QStringLiteral("modifiers"), static_cast<int>(event->modifiers())},
            {QStringLiteral("text"), event->text()},
            {QStringLiteral("isAutoRepeat"), event->isAutoRepeat()},
        });
        return;
    }

    if (!isKeyPress) {
        const bool wasRpcKey = m_rpcPressedKeys.remove(key);
        if (wasRpcKey || (!m_rpcPressedKeys.isEmpty() && isModKey)) {
            TabHostClient::instance()->sendRpcMessage(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("keyEventText")},
                {QStringLiteral("eventType"), QStringLiteral("release")},
                {QStringLiteral("tabId"), m_tabId},
                {QStringLiteral("key"), key},
                {QStringLiteral("modifiers"), static_cast<int>(event->modifiers())},
                {QStringLiteral("text"), event->text()},
                {QStringLiteral("isAutoRepeat"), event->isAutoRepeat()},
            });
            return;
        }
    }

    if (static_cast<size_t>(textUtf8.size()) > sizeof(TabHostIpc::ShmPacket::text)) {
        if (isKeyPress) {
            m_rpcPressedKeys.insert(key);
            TabHostClient::instance()->sendRpcMessage(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("keyEventText")},
                {QStringLiteral("eventType"), QStringLiteral("press")},
                {QStringLiteral("tabId"), m_tabId},
                {QStringLiteral("key"), key},
                {QStringLiteral("modifiers"), static_cast<int>(event->modifiers())},
                {QStringLiteral("text"), event->text()},
                {QStringLiteral("isAutoRepeat"), event->isAutoRepeat()},
            });
        }
        return;
    }

    TabHostIpc::ShmPacket pkt;
    pkt.type = type;
    pkt.tabId = m_tabId;
    pkt.key = key;
    pkt.modifiers = static_cast<uint32_t>(event->modifiers());
    pkt.flags = event->isAutoRepeat() ? 1U : 0U;
    pkt.textLen = static_cast<uint32_t>(textUtf8.size());
    if (!textUtf8.isEmpty()) {
        std::memcpy(pkt.text, textUtf8.constData(), static_cast<size_t>(textUtf8.size()));
    }
    TabHostClient::instance()->sendShmInputPacket(pkt);
}

void RemoteTabViewport::releaseStuckMouseButtons()
{
    m_pressSawQpaButton = false;
    if (m_tabId == 0 || m_pressedButtons == Qt::NoButton) {
        m_pressedButtons = Qt::NoButton;
        return;
    }
    static constexpr Qt::MouseButton kButtons[] = {
        Qt::LeftButton, Qt::RightButton, Qt::MiddleButton,
        Qt::BackButton, Qt::ForwardButton,
    };
    Qt::MouseButtons remaining = m_pressedButtons;
    m_pressedButtons = Qt::NoButton;
    for (Qt::MouseButton btn : kButtons) {
        if (!(remaining & btn)) {
            continue;
        }
        remaining &= ~btn;
        TabHostIpc::ShmPacket pkt;
        pkt.type = static_cast<uint32_t>(TabHostIpc::PacketType::MouseRelease);
        pkt.tabId = m_tabId;
        pkt.x = m_lastMousePos.x();
        pkt.y = m_lastMousePos.y();
        pkt.button = static_cast<uint32_t>(btn);
        pkt.buttons = static_cast<uint32_t>(remaining);
        pkt.modifiers = static_cast<uint32_t>(Qt::NoModifier);
        TabHostClient::instance()->sendShmInputPacket(pkt);
    }
}

void RemoteTabViewport::mousePressEvent(QMouseEvent *event)
{
    m_lastHoverX = event->position().x();
    m_lastHoverY = event->position().y();
    m_lastMousePos = event->position();
    m_pressedButtons |= event->button();
    if (QGuiApplication::mouseButtons() & event->button()) {
        m_pressSawQpaButton = true;
    }
    Q_EMIT lastHoverChanged();
    Q_EMIT pointerDismissed();
    forceActiveFocus(Qt::MouseFocusReason);
    sendMousePacket(static_cast<uint32_t>(TabHostIpc::PacketType::MousePress), event);
    event->accept();
}

void RemoteTabViewport::mouseMoveEvent(QMouseEvent *event)
{
    m_lastHoverX = event->position().x();
    m_lastHoverY = event->position().y();
    m_lastMousePos = event->position();
    if (event->buttons() == Qt::NoButton && m_pressedButtons != Qt::NoButton) {
        releaseStuckMouseButtons();
    }
    Q_EMIT lastHoverChanged();
    sendMousePacket(static_cast<uint32_t>(TabHostIpc::PacketType::MouseMove), event);
    event->accept();
}

void RemoteTabViewport::mouseReleaseEvent(QMouseEvent *event)
{
    m_lastMousePos = event->position();
    m_pressedButtons &= ~event->button();
    if (m_pressedButtons == Qt::NoButton) {
        m_pressSawQpaButton = false;
    }
    sendMousePacket(static_cast<uint32_t>(TabHostIpc::PacketType::MouseRelease), event);
    event->accept();
}

void RemoteTabViewport::mouseDoubleClickEvent(QMouseEvent *event)
{
    m_lastMousePos = event->position();
    m_pressedButtons |= event->button();
    if (QGuiApplication::mouseButtons() & event->button()) {
        m_pressSawQpaButton = true;
    }
    sendMousePacket(static_cast<uint32_t>(TabHostIpc::PacketType::MouseDoubleClick), event);
    event->accept();
}

void RemoteTabViewport::mouseUngrabEvent()
{
    releaseStuckMouseButtons();
    QQuickItem::mouseUngrabEvent();
}

void RemoteTabViewport::hoverEnterEvent(QHoverEvent *event)
{
    if (m_pressedButtons != Qt::NoButton) {
        if (m_pressSawQpaButton && QGuiApplication::mouseButtons() == Qt::NoButton) {
            releaseStuckMouseButtons();
        } else {
            return;
        }
    }
    m_lastHoverX = event->position().x();
    m_lastHoverY = event->position().y();
    Q_EMIT lastHoverChanged();
    sendHoverPacket(static_cast<uint32_t>(TabHostIpc::PacketType::HoverEnter), event);
}

void RemoteTabViewport::hoverMoveEvent(QHoverEvent *event)
{
    if (m_pressedButtons != Qt::NoButton) {
        if (m_pressSawQpaButton && QGuiApplication::mouseButtons() == Qt::NoButton) {
            releaseStuckMouseButtons();
        } else {
            return;
        }
    }
    m_lastHoverX = event->position().x();
    m_lastHoverY = event->position().y();
    Q_EMIT lastHoverChanged();
    sendHoverPacket(static_cast<uint32_t>(TabHostIpc::PacketType::HoverMove), event);
}

void RemoteTabViewport::hoverLeaveEvent(QHoverEvent *event)
{
    if (m_pressedButtons != Qt::NoButton) {
        if (m_pressSawQpaButton && QGuiApplication::mouseButtons() == Qt::NoButton) {
            releaseStuckMouseButtons();
        } else {
            return;
        }
    }
    Q_EMIT pointerDismissed();
    setCursorShape(Qt::ArrowCursor);
    sendHoverPacket(static_cast<uint32_t>(TabHostIpc::PacketType::HoverLeave), event);
}

void RemoteTabViewport::forwardWheelDelta(double pixelX, double pixelY,
                                          int angleX, int angleY,
                                          int buttons, int modifiers,
                                          bool inverted)
{
    forwardWheelDeltaAt(width() * 0.5, height() * 0.5,
                        pixelX, pixelY, angleX, angleY,
                        buttons, modifiers, inverted);
}

void RemoteTabViewport::forwardWheelDeltaAt(double x, double y,
                                            double pixelX, double pixelY,
                                            int angleX, int angleY,
                                            int buttons, int modifiers,
                                            bool inverted)
{
    if (m_tabId == 0) {
        return;
    }
    TabHostIpc::ShmPacket pkt;
    pkt.type = static_cast<uint32_t>(TabHostIpc::PacketType::Wheel);
    pkt.tabId = m_tabId;
    pkt.x = x;
    pkt.y = y;
    pkt.dx = pixelX;
    pkt.dy = pixelY;
    pkt.width = static_cast<uint32_t>(static_cast<int32_t>(angleX));
    pkt.height = static_cast<uint32_t>(static_cast<int32_t>(angleY));
    pkt.buttons = static_cast<uint32_t>(buttons);
    pkt.modifiers = static_cast<uint32_t>(modifiers);
    pkt.flags = (static_cast<uint32_t>(Qt::NoScrollPhase) & 0xFFU)
              | ((inverted ? 1U : 0U) << 8)
              | ((static_cast<uint32_t>(Qt::MouseEventNotSynthesized) & 0xFFU) << 16);
    TabHostClient::instance()->sendShmInputPacket(pkt);
}

void RemoteTabViewport::wheelEvent(QWheelEvent *event)
{
    if (m_tabId == 0 || !event) {
        return;
    }
    Q_EMIT pointerDismissed();
    TabHostIpc::ShmPacket pkt;
    pkt.type = static_cast<uint32_t>(TabHostIpc::PacketType::Wheel);
    pkt.tabId = m_tabId;
    pkt.x = event->position().x();
    pkt.y = event->position().y();
    pkt.dx = event->pixelDelta().x();
    pkt.dy = event->pixelDelta().y();
    pkt.width = static_cast<uint32_t>(static_cast<int32_t>(event->angleDelta().x()));
    pkt.height = static_cast<uint32_t>(static_cast<int32_t>(event->angleDelta().y()));
    pkt.buttons = static_cast<uint32_t>(event->buttons());
    pkt.modifiers = static_cast<uint32_t>(event->modifiers());
    pkt.flags = (static_cast<uint32_t>(event->phase()) & 0xFFU)
              | ((event->inverted() ? 1U : 0U) << 8)
              | ((static_cast<uint32_t>(event->source()) & 0xFFU) << 16);
    TabHostClient::instance()->sendShmInputPacket(pkt);
    event->accept();
}

bool RemoteTabViewport::event(QEvent *ev)
{
    if (ev && ev->type() == QEvent::ShortcutOverride && hasActiveFocus()) {
        auto *ke = static_cast<QKeyEvent *>(ev);
        const Qt::KeyboardModifiers mods = ke->modifiers();
        const int key = ke->key();
        const bool isWebEditKey =
            ke->matches(QKeySequence::Paste)
            || ke->matches(QKeySequence::Copy)
            || ke->matches(QKeySequence::Cut)
            || ke->matches(QKeySequence::Undo)
            || ke->matches(QKeySequence::Redo)
            || ke->matches(QKeySequence::SelectAll)
            || ke->matches(QKeySequence::Delete)
            || ((mods & Qt::ControlModifier) && !(mods & Qt::AltModifier) &&
                (key == Qt::Key_V || key == Qt::Key_C || key == Qt::Key_X
                 || key == Qt::Key_A || key == Qt::Key_Z || key == Qt::Key_Y))
            || ((mods & Qt::ShiftModifier) && (key == Qt::Key_Insert || key == Qt::Key_Delete))
            || ((mods & Qt::ControlModifier) && key == Qt::Key_Insert)
            || (m_editableFocused && key == Qt::Key_Backspace && !(mods & (Qt::ControlModifier | Qt::AltModifier)));
        if (isWebEditKey) {
            ev->accept();
            return true;
        }
    }
    return QQuickItem::event(ev);
}

void RemoteTabViewport::keyPressEvent(QKeyEvent *event)
{
    sendKeyPacket(static_cast<uint32_t>(TabHostIpc::PacketType::KeyPress), event);
    event->accept();
}

void RemoteTabViewport::keyReleaseEvent(QKeyEvent *event)
{
    sendKeyPacket(static_cast<uint32_t>(TabHostIpc::PacketType::KeyRelease), event);
    event->accept();
}

void RemoteTabViewport::focusInEvent(QFocusEvent *event)
{
    QQuickItem::focusInEvent(event);
    if (m_tabId > 0) {
        TabHostIpc::ShmPacket pkt;
        pkt.type = static_cast<uint32_t>(TabHostIpc::PacketType::FocusIn);
        pkt.tabId = m_tabId;
        TabHostClient::instance()->sendShmInputPacket(pkt);
    }
    if (m_activeTab && m_editableFocused) {
        if (QInputMethod *im = QGuiApplication::inputMethod()) {
            im->update(Qt::ImEnabled | Qt::ImHints | Qt::ImCursorRectangle);
            if ((!event || event->reason() != Qt::MouseFocusReason) && !im->isVisible()) {
                im->show();
            }
        }
    }
}

void RemoteTabViewport::focusOutEvent(QFocusEvent *event)
{
    releaseStuckMouseButtons();
    m_rpcPressedKeys.clear();
    QQuickItem::focusOutEvent(event);
    if (m_tabId > 0) {
        TabHostIpc::ShmPacket pkt;
        pkt.type = static_cast<uint32_t>(TabHostIpc::PacketType::FocusOut);
        pkt.tabId = m_tabId;
        TabHostClient::instance()->sendShmInputPacket(pkt);
    }
}

void RemoteTabViewport::setInputMethodState(bool editable, int hints, const QRectF &cursorRect, int tapSeq)
{
    const bool wasEditable = m_editableFocused;
    const bool tapChanged = (tapSeq > 0 && tapSeq != m_lastTapSeq);
    m_editableFocused = editable;
    m_imHints = hints;
    m_imCursorRect = cursorRect;
    if (tapSeq > 0) {
        m_lastTapSeq = tapSeq;
    }

    if (!m_activeTab || !hasActiveFocus()) {
        return;
    }
    if (QInputMethod *im = QGuiApplication::inputMethod()) {
        im->update(Qt::ImEnabled | Qt::ImHints | Qt::ImCursorRectangle);
        if (editable && (!wasEditable || (tapChanged && !im->isVisible()))) {
            im->show();
        } else if (!editable && wasEditable) {
            im->hide();
        }
    }
}

void RemoteTabViewport::setCursorShape(int shape)
{
    if (shape < 0 || shape > static_cast<int>(Qt::LastCursor)) {
        shape = static_cast<int>(Qt::ArrowCursor);
    }
    if (m_lastCursorShape == shape) {
        return;
    }
    m_lastCursorShape = shape;
    if (shape == static_cast<int>(Qt::ArrowCursor)) {
        unsetCursor();
    } else {
        setCursor(QCursor(static_cast<Qt::CursorShape>(shape)));
    }
}

void RemoteTabViewport::inputMethodEvent(QInputMethodEvent *event)
{
    if (!event || m_tabId == 0) {
        return;
    }
    TabHostClient::instance()->sendRpcMessage(QVariantMap{
        {QStringLiteral("type"), QStringLiteral("inputMethodEvent")},
        {QStringLiteral("tabId"), m_tabId},
        {QStringLiteral("commitString"), event->commitString()},
        {QStringLiteral("preeditString"), event->preeditString()},
        {QStringLiteral("replacementStart"), event->replacementStart()},
        {QStringLiteral("replacementLength"), event->replacementLength()},
    });
    event->accept();
}

QVariant RemoteTabViewport::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled:
        return m_editableFocused && m_activeTab;
    case Qt::ImHints:
        return m_imHints;
    case Qt::ImCursorRectangle:
        return m_imCursorRect.isValid() ? m_imCursorRect : QRectF(0, 0, 1, 1);
    default:
        return QQuickItem::inputMethodQuery(query);
    }
}
