#pragma once

#include "BaseVersion.h"
#include "InstanceTask.h"
#include "minecraft/MinecraftInstance.h"

#include <functional>
#include <memory>
#include <utility>

class VanillaCreationTask final : public InstanceTask {
    Q_OBJECT
   public:
    VanillaCreationTask(BaseVersion::Ptr version) : InstanceTask(), m_version(std::move(version)) {}
    VanillaCreationTask(BaseVersion::Ptr version, QString loader, BaseVersion::Ptr loader_version);
    VanillaCreationTask(QString horizonPath, QString horizonResources)
        : m_horizonPath(std::move(horizonPath)), m_horizonResources(std::move(horizonResources))
    {}

    void setAutomaticHorizon() { m_horizonAutoInstall = true; }

    enum class LocalFile { JarMod, Component };
    void setLocalFile(QString file, LocalFile kind)
    {
        m_localFile = std::move(file);
        m_localKind = kind;
    }

    enum class AutomaticLoader { None, Risugami, Ornithe, Rift };
    void setAutomaticLoader(AutomaticLoader loader) { m_automaticLoader = loader; }

    void executeTask() override;
    bool abort() override;


   private:
    void finishCreation();
    std::unique_ptr<MinecraftInstance> createInstance();
    std::unique_ptr<MinecraftInstance> m_instance;
    void fetchLoader(const QUrl& url, std::function<void(const QByteArray&)> next, const QString& checksum = {});
    void installDownloadedFile(const QString& filename, const QByteArray& bytes, LocalFile kind);
    void installOrnitheProfile(const QByteArray& bytes, const QString& loaderVersion);

    AutomaticLoader m_automaticLoader = AutomaticLoader::None;
    Task::Ptr m_loaderDownload;

    // Version to update to / create of the instance.
    BaseVersion::Ptr m_version;

    bool m_using_loader = false;
    QString m_loader;
    BaseVersion::Ptr m_loader_version;
    bool m_horizonAutoInstall = false;
    QString m_horizonPath;
    QString m_horizonResources;
    QString m_localFile;
    LocalFile m_localKind = LocalFile::JarMod;
};
