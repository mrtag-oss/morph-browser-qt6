#ifndef MORPH_CONTENT_CONTENTHUBPLUGIN_H
#define MORPH_CONTENT_CONTENTHUBPLUGIN_H

#include <QQmlExtensionPlugin>

/**
 * Pure Qt 6 QML extension plugin providing the Morph.Content module (XDG + Qt native peers).
 */
class ContentHubPlugin : public QQmlExtensionPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QQmlExtensionInterface")

public:
    void initializeEngine(QQmlEngine *engine, const char *uri) override;
    void registerTypes(const char *uri) override;
};

#endif // MORPH_CONTENT_CONTENTHUBPLUGIN_H
