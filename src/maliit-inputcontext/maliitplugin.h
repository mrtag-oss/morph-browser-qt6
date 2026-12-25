/*
 * Qt 6 Maliit D-Bus Platform Input Context Plugin for morph-browser on Lomiri.
 */

#ifndef MORPH_MALIIT_PLUGIN_H
#define MORPH_MALIIT_PLUGIN_H

#include <QtGui/qpa/qplatforminputcontextplugin_p.h>

class MaliitPlatformInputContextPlugin : public QPlatformInputContextPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformInputContextFactoryInterface_iid FILE "maliit.json")

public:
    QPlatformInputContext *create(const QString &key, const QStringList &paramList) override;
};

#endif // MORPH_MALIIT_PLUGIN_H
