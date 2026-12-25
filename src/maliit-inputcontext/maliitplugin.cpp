#include "maliitplugin.h"
#include "maliitinputcontext.h"

QPlatformInputContext *MaliitPlatformInputContextPlugin::create(const QString &key, const QStringList &paramList)
{
    Q_UNUSED(paramList);
    if (key.compare(QLatin1String("maliit"), Qt::CaseInsensitive) == 0) {
        return new MaliitInputContext();
    }
    return nullptr;
}
