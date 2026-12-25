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

#ifndef __CHILD_ENVIRONMENT_H__
#define __CHILD_ENVIRONMENT_H__

#include <QCoreApplication>
#include <QDir>
#include <QProcessEnvironment>
#include <QStringList>

namespace Morph
{

/**
 * Returns a child process environment stripped of morph-browser's bundled Qt/QML
 * and Lomiri confinement overrides so external desktop applications launch with
 * system libraries and plugins cleanly.
 */
inline QProcessEnvironment sanitizedChildEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    static const char * const kUnsetVars[] = {
        "QT_PLUGIN_PATH",
        "QML_IMPORT_PATH",
        "QML2_IMPORT_PATH",
        "QTWEBENGINEPROCESS_PATH",
        "QTWEBENGINE_RESOURCES_PATH",
        "QT_QUICK_CONTROLS_STYLE",
        "MORPH_BROWSER_DIR",
        "MORPH_BROWSER_IMPORTS_DIR",
        "MORPH_BROWSER_LOCALE_DIR",
        "DESKTOP_FILE_HINT",
        "APP_ID",
        "APP_DESKTOP_FILE_PATH",
        "LOMIRI_APP_LAUNCH_ARCH"
    };
    for (const char *var : kUnsetVars) {
        env.remove(QString::fromLatin1(var));
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString portableRoot = QDir(appDir + QStringLiteral("/..")).canonicalPath();
    if (env.contains(QStringLiteral("LD_LIBRARY_PATH"))) {
        const QStringList paths = env.value(QStringLiteral("LD_LIBRARY_PATH"))
            .split(QLatin1Char(':'), Qt::SkipEmptyParts);
        QStringList filtered;
        for (const QString &entry : paths) {
            const QString canon = QDir(entry).canonicalPath();
            if (entry.contains(QLatin1String("morph-browser-portable"))) {
                continue;
            }
            if (!portableRoot.isEmpty() && !canon.isEmpty() && canon.startsWith(portableRoot)) {
                continue;
            }
            if (entry.contains(QLatin1String("/Qt/6.")) && entry.contains(QLatin1String("/gcc_64/lib"))) {
                continue;
            }
            filtered.append(entry);
        }
        if (filtered.isEmpty()) {
            env.remove(QStringLiteral("LD_LIBRARY_PATH"));
        } else {
            env.insert(QStringLiteral("LD_LIBRARY_PATH"), filtered.join(QLatin1Char(':')));
        }
    }
    return env;
}

} // namespace Morph

#endif // __CHILD_ENVIRONMENT_H__
