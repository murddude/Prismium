// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDir>
#include <QFontDatabase>
#include <QHash>

#include "Application.h"
#include "settings/SettingsObject.h"

namespace LauncherFonts {
inline QDir folder()
{
    const QDir dir(QDir(APPLICATION->dataRoot()).filePath("fonts"));
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
        qWarning() << "Could not create the launcher fonts folder:" << dir.absolutePath();
    return dir;
}

inline QStringList load(const QString& path)
{
    if (path.isEmpty())
        return {};
    const auto key = QFileInfo(path).canonicalFilePath();
    if (key.isEmpty())
        return {};
    static QHash<QString, QStringList> loaded;
    if (const auto found = loaded.constFind(key); found != loaded.constEnd())
        return found.value();
    const auto families = QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(key));
    if (!families.isEmpty())
        loaded.insert(key, families);
    return families;
}

inline void loadFolder()
{
    for (const auto& file : folder().entryInfoList(QDir::Files | QDir::Readable)) {
        const auto suffix = file.suffix().toLower();
        if (suffix == "ttf" || suffix == "otf" || suffix == "ttc")
            load(file.absoluteFilePath());
    }
}
inline void applyStyleSheet(const QString& baseStyleSheet)
{
    constexpr auto property = "launcherThemeStyleSheet";
    APPLICATION->setProperty(property, baseStyleSheet);
    auto family = APPLICATION->settings()->get("LauncherFont").toString();
    if (family.isEmpty()) {
        APPLICATION->setStyleSheet(baseStyleSheet);
        return;
    }
    family.replace('\\', QStringLiteral("\\\\"));
    family.replace('"', QStringLiteral("\\\""));
    family.remove('\n');
    family.remove('\r');
    APPLICATION->setStyleSheet(baseStyleSheet + QStringLiteral("\nQWidget { font-family: \"%1\"; }").arg(family));
}

inline void refreshStyleSheet()
{
    applyStyleSheet(APPLICATION->property("launcherThemeStyleSheet").toString());
}
}  // namespace LauncherFonts
