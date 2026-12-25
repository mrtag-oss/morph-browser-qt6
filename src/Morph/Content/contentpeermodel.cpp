#include "contentpeermodel.h"
#include "peerregistry.h"

ContentPeerModel::ContentPeerModel(QObject *parent)
    : QObject(parent)
{
}

void ContentPeerModel::classBegin()
{
    m_complete = false;
}

void ContentPeerModel::componentComplete()
{
    m_complete = true;
    if (m_contentType != ContentType::Undefined) {
        findPeers();
    }
}

ContentType::Type ContentPeerModel::contentType() const
{
    return m_contentType;
}

void ContentPeerModel::setContentType(ContentType::Type contentType)
{
    if (m_contentType == contentType) {
        return;
    }
    m_contentType = contentType;
    Q_EMIT contentTypeChanged();
    if (m_complete && m_contentType != ContentType::Undefined) {
        findPeers();
    }
}

ContentHandler::Handler ContentPeerModel::handler() const
{
    return m_handler;
}

void ContentPeerModel::setHandler(ContentHandler::Handler handler)
{
    if (m_handler == handler) {
        return;
    }
    m_handler = handler;
    Q_EMIT handlerChanged();
    if (m_complete && m_contentType != ContentType::Undefined) {
        findPeers();
    }
}

QString ContentPeerModel::mimeType() const
{
    return m_mimeType;
}

void ContentPeerModel::setMimeType(const QString &mimeType)
{
    if (m_mimeType == mimeType) {
        return;
    }
    m_mimeType = mimeType;
    Q_EMIT mimeTypeChanged();
    if (m_complete && m_contentType != ContentType::Undefined) {
        findPeers();
    }
}

QVariantList ContentPeerModel::peers() const
{
    QVariantList list;
    list.reserve(m_peers.size());
    for (ContentPeer *peer : m_peers) {
        list.append(QVariant::fromValue<QObject *>(peer));
    }
    return list;
}

void ContentPeerModel::findPeers()
{
    for (ContentPeer *oldPeer : m_peers) {
        if (oldPeer) {
            oldPeer->deleteLater();
        }
    }
    m_peers.clear();

    const QList<PeerRegistry::PeerInfo> discovered =
        PeerRegistry::instance().findPeers(m_handler, m_contentType, m_mimeType);
    m_peers.reserve(discovered.size());
    for (const PeerRegistry::PeerInfo &info : discovered) {
        m_peers.append(new ContentPeer(info, m_handler, m_contentType, this));
    }

    Q_EMIT peersChanged();
    Q_EMIT findPeersCompleted();
}
