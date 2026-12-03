// SPDX-FileCopyrightText: 2022-2023 flowln <flowlnlnln@gmail.com>
//
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "BuildConfig.h"
#include "Result.h"
#include "modplatform/ModIndex.h"
#include "modplatform/ResourceAPI.h"
#include "modplatform/modrinth/ModrinthPackIndex.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <utility>

class ModrinthAPI final : public ResourceAPI {
   public:
    static const ModrinthAPI& get()
    {
        static const ModrinthAPI s_instance;
        return s_instance;
    }

    static std::pair<Task::Ptr, QByteArray*> currentVersion(const QString& hash, const QString& hashFormat);

    static std::pair<Task::Ptr, QByteArray*> currentVersions(const QStringList& hashes, const QString& hashFormat);

    std::pair<Task::Ptr, QByteArray*> latestVersion(
        const QString& hash,
        const QString& hashFormat,
        std::optional<std::vector<Version>> mcVersions,
        std::optional<ModPlatform::ModLoaderTypes> loaders,
        std::optional<std::vector<ModPlatform::IndexedVersionType>> releaseTypes = std::nullopt) const;

    std::pair<Task::Ptr, QByteArray*> latestVersions(
        const QStringList& hashes,
        const QString& hashFormat,
        std::optional<std::vector<Version>> mcVersions,
        std::optional<ModPlatform::ModLoaderTypes> loaders,
        std::optional<std::vector<ModPlatform::IndexedVersionType>> releaseTypes = std::nullopt) const;

    std::pair<Task::Ptr, QByteArray*> getProjects(QStringList addonIds) const override;

    static QString getModpackIdFromUrl(const QUrl& url);

    std::pair<Task::Ptr, QByteArray*> getModCategories() const override;
    static QList<ModPlatform::Category> loadCategories(const QByteArray& response, const QString& projectType);
    QList<ModPlatform::Category> loadModCategories(const QByteArray& response) const override;

   public:
    auto getSortingMethods() const -> QList<ResourceAPI::SortingMethod> override;

    static auto getAuthorURL(const QString& name) -> QString { return "https://modrinth.com/user/" + name; };

    static auto getModLoaderStrings(const ModPlatform::ModLoaderTypes types) -> QStringList
    {
        QStringList l;
        for (auto loader : { ModPlatform::NeoForge, ModPlatform::Forge, ModPlatform::Fabric, ModPlatform::Quilt, ModPlatform::LiteLoader,
                             ModPlatform::DataPack, ModPlatform::Babric, ModPlatform::BTA, ModPlatform::LegacyFabric, ModPlatform::Ornithe,
                             ModPlatform::Rift, ModPlatform::Risugami }) {
            if ((types & loader) != 0U) {
                l << getModLoaderAsString(loader);
            }
        }
        return l;
    }

    static auto getModLoaderFilters(ModPlatform::ModLoaderTypes types) -> QString
    {
        QStringList l;
        for (const auto& loader : getModLoaderStrings(types)) {
            l << QString("\"categories:%1\"").arg(loader);
        }
        return l.join(',');
    }

    static auto getCategoriesFilters(const QStringList& categories) -> QString
    {
        QStringList l;
        for (const auto& cat : categories) {
            l << QString("\"categories:%1\"").arg(cat);
        }
        return l.join(',');
    }

    static QString getSideFilters(ModPlatform::Side side)
    {
        switch (side) {
            case ModPlatform::Side::ClientSide:
                return { R"("client_side:required","client_side:optional"],["server_side:optional","server_side:unsupported")" };
            case ModPlatform::Side::ServerSide:
                return { R"("server_side:required","server_side:optional"],["client_side:optional","client_side:unsupported")" };
            case ModPlatform::Side::UniversalSide:
                return { R"("client_side:required"],["server_side:required")" };
            case ModPlatform::Side::NoSide:
            // fallthrough
            default:
                return {};
        }
    }

    static QString mapMCVersionFromModrinth(QString v)
    {
        static const QString s_preString = " Pre-Release ";
        bool pre = false;
        if (v.contains("-pre")) {
            pre = true;
            v.replace("-pre", s_preString);
        }
        v.replace("-", " ");
        if (pre) {
            v.replace(" Pre Release ", s_preString);
        }
        return v;
    }

   private:
    static auto getMultipleModInfoURL(const QStringList& ids) -> QString
    {
        return BuildConfig.MODRINTH_PROD_URL + QString("/projects?ids=[\"%1\"]").arg(ids.join("\",\""));
    };

    auto getVersionsURL(const VersionSearchArgs& args) const -> std::optional<QString> override;

    std::optional<QString> getDependencyURL(const DependencySearchArgs& args) const override;

    QString getGameVersionsArray(const std::vector<Version>& mcVersions) const
    {
        QString s;
        for (const auto& ver : mcVersions) {
            s += QString(R"("versions:%1",)").arg(mapMCVersionToModrinth(ver));
        }
        s.remove(s.length() - 1, 1);  // remove last comma
        return s.isEmpty() ? QString() : s;
    }

    static auto validateModLoaders(ModPlatform::ModLoaderTypes loaders) -> bool
    {
        return (loaders & (ModPlatform::NeoForge | ModPlatform::Forge | ModPlatform::Fabric | ModPlatform::Quilt | ModPlatform::LiteLoader |
                           ModPlatform::DataPack | ModPlatform::Babric | ModPlatform::BTA | ModPlatform::LegacyFabric |
                           ModPlatform::Ornithe | ModPlatform::Rift | ModPlatform::Risugami)) != 0;
    }

    std::optional<QString> getDependencyURL(const DependencySearchArgs& args) const override
    {
        return args.dependency.version.length() != 0
                   ? QString("%1/version/%2").arg(BuildConfig.MODRINTH_PROD_URL, args.dependency.version)
                   : QString(R"(%1/project/%2/version?game_versions=["%3"]&loaders=["%4"]&include_changelog=%5)")
                         .arg(BuildConfig.MODRINTH_PROD_URL)
                         .arg(args.dependency.addonId.toString())
                         .arg(mapMCVersionToModrinth(args.mcVersion))
                         .arg(getModLoaderStrings(args.loader).join("\",\""))
                         .arg(args.includeChangelog ? "true" : "false");
    };

    QJsonArray documentToArray(QJsonDocument& obj) const override { return obj.object().value("hits").toArray(); }
    void loadIndexedPack(ModPlatform::IndexedPack& m, QJsonObject& obj) const override { Modrinth::loadIndexedPack(m, obj); }
    ModPlatform::IndexedVersion loadIndexedPackVersion(QJsonObject& obj, ModPlatform::ResourceType /*unused*/) const override
    {
        return Modrinth::loadIndexedPackVersion(obj);
    };

   public:
    static bool validateModLoaders(ModPlatform::ModLoaderTypes loaders);

   public slots:
    Net::RPC::Spec<ModPlatform::IndexedPack> getProject(const QString& id) const override;
    Net::RPC::Spec<QList<ModPlatform::IndexedPack>> searchProjects(const SearchArgs& args) const override;

   private:
    static QUrl searchProjectsURL(const SearchArgs& args);
};
