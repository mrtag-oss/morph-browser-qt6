#include "contenthubplugin.h"

#include "contenthandler.h"
#include "contenthub.h"
#include "contenticonprovider.h"
#include "contentitem.h"
#include "contentpeer.h"
#include "contentpeermodel.h"
#include "contentscope.h"
#include "contentstore.h"
#include "contenttransfer.h"
#include "contenttype.h"

#include <QIcon>
#include <QQmlEngine>
#include <QStringList>
#include <QtQml>

static QObject *qmlContentHubSingleton(QQmlEngine *engine, QJSEngine *scriptEngine)
{
    Q_UNUSED(engine)
    Q_UNUSED(scriptEngine)
    return ContentHub::instance();
}

void ContentHubPlugin::initializeEngine(QQmlEngine *engine, const char *uri)
{
    Q_UNUSED(uri)
    if (!engine) {
        return;
    }

    QStringList searchPaths = QIcon::themeSearchPaths();
    if (!searchPaths.contains(QStringLiteral("/usr/share/icons"))) {
        searchPaths.append(QStringLiteral("/usr/share/icons"));
    }
    QIcon::setThemeSearchPaths(searchPaths);
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("suru")) {
        QIcon::setThemeName(QStringLiteral("Adwaita"));
    }

    // QQmlEngine takes ownership per addImageProvider call; register lightweight
    // delegating wrappers backed by ContentIconProvider::instance().
    class DelegatingIconProvider : public QQuickImageProvider {
    public:
        DelegatingIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
        QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override {
            return ContentIconProvider::instance()->requestImage(id, size, requestedSize);
        }
    };

    if (!engine->imageProvider(QStringLiteral("morph-content"))) {
        engine->addImageProvider(QStringLiteral("morph-content"), new DelegatingIconProvider());
    }
}

void ContentHubPlugin::registerTypes(const char *uri)
{
    Q_ASSERT(QLatin1String(uri) == QLatin1String("Morph.Content"));

    static constexpr int kVersions[][2] = {
        { 1, 0 },
        { 2, 0 }
    };

    for (const auto &ver : kVersions) {
        const int major = ver[0];
        const int minor = ver[1];

        qmlRegisterUncreatableType<ContentHandler>(
            uri, major, minor, "ContentHandler",
            QStringLiteral("Not creatable; use ContentHandler enums"));
        qmlRegisterSingletonType<ContentHub>(
            uri, major, minor, "ContentHub", qmlContentHubSingleton);
        qmlRegisterType<ContentItem>(uri, major, minor, "ContentItem");
        qmlRegisterType<ContentPeer>(uri, major, minor, "ContentPeer");
        qmlRegisterType<ContentPeerModel>(uri, major, minor, "ContentPeerModel");
        qmlRegisterType<ContentScope>(uri, major, minor, "ContentScope");
        qmlRegisterType<ContentStore>(uri, major, minor, "ContentStore");
        qmlRegisterUncreatableType<ContentTransfer>(
            uri, major, minor, "ContentTransfer",
            QStringLiteral("Not creatable; use ContentPeer::request()"));
        qmlRegisterUncreatableType<ContentType>(
            uri, major, minor, "ContentType",
            QStringLiteral("Not creatable; use ContentType enums"));
    }
}
