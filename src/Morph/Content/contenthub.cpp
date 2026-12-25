#include "contenthub.h"

ContentHub::ContentHub(QObject *parent)
    : QObject(parent)
    , m_defaultStore(new ContentStore(this))
{
}

ContentHub *ContentHub::instance()
{
    static ContentHub *s_instance = new ContentHub(nullptr);
    return s_instance;
}

bool ContentHub::hasPending() const
{
    return m_hasPending;
}

ContentStore *ContentHub::defaultStore() const
{
    return m_defaultStore;
}

QObject *ContentHub::importExportHandler() const
{
    return nullptr;
}

void ContentHub::restoreImports()
{
}

QObject *ContentHub::getStoreForScope(int scope)
{
    auto *store = new ContentStore(this);
    store->setScope(static_cast<ContentScope::Scope>(scope));
    return store;
}
