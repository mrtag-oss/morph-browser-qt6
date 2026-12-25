#include "contentstore.h"

#include <QStandardPaths>

ContentStore::ContentStore(QObject *parent)
    : QObject(parent)
    , m_scope(ContentScope::User)
    , m_uri(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation))
{
}

QString ContentStore::uri() const
{
    return m_uri;
}

void ContentStore::setUri(const QString &uri)
{
    if (m_uri == uri) {
        return;
    }
    m_uri = uri;
    Q_EMIT uriChanged();
}

ContentScope::Scope ContentStore::scope() const
{
    return m_scope;
}

void ContentStore::setScope(ContentScope::Scope scope)
{
    if (m_scope == scope) {
        return;
    }
    m_scope = scope;
    Q_EMIT scopeChanged();
}
