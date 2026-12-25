#include "contentpeer.h"
#include "contenthub.h"

ContentPeer::ContentPeer(QObject *parent)
    : QObject(parent)
{
}

ContentPeer::ContentPeer(const PeerRegistry::PeerInfo &info,
                         ContentHandler::Handler handler,
                         ContentType::Type contentType,
                         QObject *parent)
    : QObject(parent)
    , m_info(info)
    , m_handler(handler)
    , m_contentType(contentType)
{
}

QString ContentPeer::appId() const
{
    return m_info.id;
}

void ContentPeer::setAppId(const QString &appId)
{
    if (m_info.id == appId) {
        return;
    }
    m_info = PeerRegistry::instance().peerForId(appId, m_handler);
    Q_EMIT appIdChanged();
}

QString ContentPeer::name() const
{
    return m_info.name.isEmpty() ? m_info.id : m_info.name;
}

ContentHandler::Handler ContentPeer::handler() const
{
    return m_handler;
}

void ContentPeer::setHandler(ContentHandler::Handler handler)
{
    if (m_handler == handler) {
        return;
    }
    m_handler = handler;
    if (!m_info.id.isEmpty()) {
        m_info = PeerRegistry::instance().peerForId(m_info.id, m_handler);
    }
    Q_EMIT handlerChanged();
}

ContentType::Type ContentPeer::contentType() const
{
    return m_contentType;
}

void ContentPeer::setContentType(ContentType::Type contentType)
{
    if (m_contentType == contentType) {
        return;
    }
    m_contentType = contentType;
    Q_EMIT contentTypeChanged();
}

ContentTransfer::SelectionType ContentPeer::selectionType() const
{
    return m_selectionType;
}

void ContentPeer::setSelectionType(ContentTransfer::SelectionType selectionType)
{
    if (m_selectionType == selectionType) {
        return;
    }
    m_selectionType = selectionType;
    Q_EMIT selectionTypeChanged();
}

bool ContentPeer::isDefaultPeer() const
{
    return m_info.isDefault;
}

QString ContentPeer::iconSource() const
{
    if (m_info.id.isEmpty()) {
        return QString();
    }
    return QStringLiteral("image://morph-content/") + m_info.id;
}

const PeerRegistry::PeerInfo &ContentPeer::peerInfo() const
{
    return m_info;
}

ContentTransfer *ContentPeer::request()
{
    return request(nullptr);
}

ContentTransfer *ContentPeer::request(ContentStore *store)
{
    auto *transfer = new ContentTransfer(m_info, m_handler, m_contentType, ContentHub::instance());
    transfer->setSelectionType(m_selectionType);
    if (store) {
        transfer->setStore(store);
    }
    if (m_handler == ContentHandler::Source) {
        transfer->beginSourceRequest();
    }
    return transfer;
}
