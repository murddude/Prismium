#include "VanillaInstanceCreationTask.h"

#include "minecraft/HorizonLaunch.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUrl>
#include <utility>

#include "Application.h"
#include "FileSystem.h"
#include "Json.h"
#include "minecraft/LegacyLoaderInstall.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "net/ChecksumValidator.h"
#include "net/NetJob.h"
#include "settings/INISettingsObject.h"

VanillaCreationTask::VanillaCreationTask(BaseVersion::Ptr version, QString loader, BaseVersion::Ptr loader_version)
    : InstanceCreationTask()
    , m_version(std::move(version))
    , m_using_loader(true)
    , m_loader(std::move(loader))
    , m_loader_version(std::move(loader_version))
{}

namespace {
QJsonObject component(const QString& game,
                      const QString& uid,
                      const QString& name,
                      const QString& version,
                      const QString& mainClass,
                      const QJsonArray& libraries)
{
    return { { "formatVersion", 1 },
             { "uid", uid },
             { "name", name },
             { "version", version },
             { "mainClass", mainClass },
             { "+libraries", libraries },
             { "requires", QJsonArray{ QJsonObject{ { "uid", "net.minecraft" }, { "equals", game } } } } };
}

QJsonObject riftComponent()
{
    const QJsonArray libraries{
        QJsonObject{ { "name", "com.github.Chocohead:rift:2d8bb9bd56" }, { "url", "https://jitpack.io/" } },
        QJsonObject{ { "name", "org.dimdev:mixin:0.7.11-SNAPSHOT" }, { "url", "https://www.dimdev.org/maven/" } },
        QJsonObject{ { "name", "org.ow2.asm:asm:6.2" }, { "url", "https://repo.maven.apache.org/maven2/" } },
        QJsonObject{ { "name", "org.ow2.asm:asm-commons:6.2" }, { "url", "https://repo.maven.apache.org/maven2/" } },
        QJsonObject{ { "name", "org.ow2.asm:asm-tree:6.2" }, { "url", "https://repo.maven.apache.org/maven2/" } },
        QJsonObject{ { "name", "net.minecraft:launchwrapper:1.12" } },
    };
    auto patch = component("1.13.2", "org.dimdev.rift", "Rift", "1.0.4-2d8bb9bd56", "net.minecraft.launchwrapper.Launch", libraries);
    patch.insert("+tweakers", QJsonArray{ "org.dimdev.riftloader.launch.RiftLoaderClientTweaker" });
    return patch;
}
}  // namespace

void VanillaCreationTask::executeTask()
{
    if (m_automaticLoader == AutomaticLoader::None) {
        finishCreation();
        return;
    }
    const auto game = m_version->descriptor();
    if (m_automaticLoader == AutomaticLoader::Rift) {
        installDownloadedFile("org.dimdev.rift.json", QJsonDocument(riftComponent()).toJson(), LocalFile::Component);
        return;
    }
    if (m_automaticLoader == AutomaticLoader::Risugami) {
        const auto digest = LegacyLoaderInstall::risugamiDigests.value(game);
        if (digest.isEmpty()) {
            emitFailed(tr("No verified archive is available for this ModLoader version."));
            return;
        }
        const auto filename = QStringLiteral("ModLoader %1.zip").arg(game.startsWith('b') ? game.toUpper() : game);
        auto url =
            QUrl::fromEncoded("https://b2.mcarchive.net/file/mcarchive/" + digest.toLatin1() + '/' + QUrl::toPercentEncoding(filename));
        if (game == "b1.7.3") {
            url = QUrl::fromEncoded(
                "https://downloads.sourceforge.net/project/minecraft-mod-archive/Mods/b1.7.3/"
                "Modloader%20%2B%20Forge/%5BJARMOD%5D%5B1%5DModloader%201.7.3.jar");
        }
        fetchLoader(url, [this, filename](const QByteArray& bytes) { installDownloadedFile(filename, bytes, LocalFile::JarMod); }, digest);
        return;
    }

    const auto endpoint = QByteArray("https://meta.ornithemc.net/v3/versions/fabric-loader");
    fetchLoader(QUrl::fromEncoded(endpoint), [this, endpoint, game](const QByteArray& bytes) {
        QString version;
        const auto entries = QJsonDocument::fromJson(bytes).array();
        for (const auto& entry : entries) {
            const auto item = entry.toObject();
            const auto nested = item.value("loader").toObject();
            const auto loader = nested.isEmpty() ? item : nested;
            const auto candidate = loader.value("version").toString();
            if (!candidate.isEmpty() && (version.isEmpty() || loader.value("stable").toBool()))
                version = candidate;
            if (!version.isEmpty() && loader.value("stable").toBool())
                break;
        }
        if (version.isEmpty()) {
            emitFailed(tr("Ornithe did not return a loader for this Minecraft version."));
            return;
        }
        const auto intermediaryUrl = QUrl("https://meta.ornithemc.net/v3/versions/intermediary");
        fetchLoader(intermediaryUrl, [this, endpoint, game, version](const QByteArray& mappings) {
            const auto catalog = QJsonDocument::fromJson(mappings);
            if (!catalog.isArray()) {
                emitFailed(tr("Ornithe returned an invalid mappings list."));
                return;
            }
            // The upstream installer uses the client mapping ID when available.
            auto profileGame = game;
            for (const auto& entry : catalog.array()) {
                const auto mapping = entry.toObject();
                const auto id = mapping.value("version").toString();
                if ((id == game || id == game + "-client") && mapping.value("environment").toString() != "server") {
                    profileGame = id;
                    break;
                }
            }
            fetchLoader(QUrl::fromEncoded(endpoint + '/' + QUrl::toPercentEncoding(profileGame) + '/' +
                                         QUrl::toPercentEncoding(version) + "/profile/json"),
                        [this, version](const QByteArray& profile) { installOrnitheProfile(profile, version); });
        });
    });
}

void VanillaCreationTask::fetchLoader(const QUrl& url, std::function<void(const QByteArray&)> next, const QString& checksum)
{
    auto job = makeShared<NetJob>(tr("Downloading mod loader"), APPLICATION->network());
    const auto [download, bytes] = Net::Request::makeByteArray(url);
    if (!checksum.isEmpty())
        download->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha256, checksum));
    job->addNetAction(download);
    connect(job.get(), &Task::succeeded, this, [this, bytes, next = std::move(next)] {
        const auto finishedDownload = m_loaderDownload;
        m_loaderDownload.reset();
        next(*bytes);
    });
    connect(job.get(), &Task::failed, this, [this, url](const QString& reason) {
        emitFailed(tr("Could not download mod loader from %1. %2").arg(url.host() + url.path(), reason));
    });
    connect(job.get(), &Task::aborted, this, &VanillaCreationTask::emitAborted);
    propagateFromOther(job.get());
    setStatus(tr("Downloading mod loader"));
    setAbortable(true);
    m_loaderDownload = job;
    job->start();
}

bool VanillaCreationTask::abort()
{
    return m_loaderDownload ? m_loaderDownload->abort() : InstanceTask::abort();
}

void VanillaCreationTask::installDownloadedFile(const QString& filename, const QByteArray& bytes, LocalFile kind)
{
    QTemporaryDir directory;
    QFile file(directory.filePath(filename));
    if (bytes.isEmpty() || !directory.isValid() || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.flush()) {
        emitFailed(tr("Could not save the downloaded mod loader."));
        return;
    }
    file.close();
    setLocalFile(file.fileName(), kind);
    finishCreation();
}

void VanillaCreationTask::installOrnitheProfile(const QByteArray& bytes, const QString& loaderVersion)
{
    const auto profile = QJsonDocument::fromJson(bytes).object();
    const auto game = m_version->descriptor();
    const auto main = profile.value("mainClass").toString();
    const auto upstreamLibraries = profile.value("libraries").toArray();
    // This profile is fetched from the game-specific endpoint. Its vanilla inheritance ID belongs to Ornithe's catalog.
    if (profile.value("id").toString().isEmpty() || main.isEmpty() || upstreamLibraries.isEmpty()) {
        emitFailed(tr("Ornithe returned an incompatible game profile."));
        return;
    }

    QJsonArray libraries;
    const QString fabricIntermediary = "net.fabricmc:intermediary:";
    for (const auto& value : upstreamLibraries) {
        auto library = value.toObject();
        const auto coordinate = library.value("name").toString();
        if (coordinate.startsWith(fabricIntermediary)) {
            library = QJsonObject{ { "name", "net.ornithemc:calamus-intermediary:" + coordinate.mid(fabricIntermediary.size()) },
                                   { "url", "https://maven.ornithemc.net/releases/" } };
        }
        libraries.append(library);
    }
    const auto endpoint = QByteArray("https://meta.ornithemc.net/v3/versions/libraries/") + QUrl::toPercentEncoding(game);
    fetchLoader(QUrl::fromEncoded(endpoint), [this, game, main, loaderVersion, profile, libraries](const QByteArray& upgrades) mutable {
        const auto document = QJsonDocument::fromJson(upgrades);
        if (!document.isArray()) {
            emitFailed(tr("Ornithe returned an incompatible game profile."));
            return;
        }
        for (const auto& library : document.array())
            libraries.append(library);
        auto patch = component(game, "net.ornithemc.ornithe", "Ornithe", loaderVersion, main, libraries);
        QJsonArray jvmArgs;
        for (const auto& argument : profile.value("arguments").toObject().value("jvm").toArray()) {
            if (argument.isString())
                jvmArgs.append(argument);
        }
        if (!jvmArgs.isEmpty())
            patch.insert("+jvmArgs", jvmArgs);
        installDownloadedFile("net.ornithemc.ornithe.json", QJsonDocument(patch).toJson(), LocalFile::Component);
    });
}

void VanillaCreationTask::finishCreation()
{
    m_instance = createInstance();
    if (!m_instance)
        return;

    m_instance->getPackProfile()->saveNow();
    if (m_horizonAutoInstall || !m_horizonPath.isEmpty())
        emitSucceeded();
    else
        downloadFiles(m_instance.get());
}

std::unique_ptr<MinecraftInstance> VanillaCreationTask::createInstance()
{
    const auto gameVersion = m_horizonAutoInstall || !m_horizonPath.isEmpty() ? QStringLiteral("26.3") : m_version->descriptor();
    setStatus(tr("Creating instance from version %1").arg(gameVersion));

    auto inst = std::make_unique<MinecraftInstance>(
        m_globalSettings, std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg")), m_stagingPath);
    SettingsObject::Lock lock(inst->settings());

    auto components = inst->getPackProfile();
    components->buildingFromScratch();
    components->setComponentVersion("net.minecraft", gameVersion, true);
    if (m_horizonAutoInstall)
        inst->settings()->set("HorizonAutoInstall", true);
    if (!m_horizonPath.isEmpty()) {
        const QFileInfo executable(m_horizonPath);
        const auto path = executable.canonicalFilePath();
        const auto preparer = Horizon::preparerFor(path);
        const auto clientIdentity = Horizon::executableIdentity(path);
        const auto prepareIdentity = Horizon::executableIdentity(preparer);
        const QFileInfo resources(m_horizonResources);
        if (clientIdentity.isEmpty() || prepareIdentity.isEmpty() || !resources.isDir()) {
            emitFailed(tr("Choose horizon-client and horizon-prepare from the same build and a prepared resources folder."));
            return nullptr;
        }
        auto trusted = Json::toStringList(m_globalSettings->get("TrustedHorizonPrograms").toString());
        for (const auto& identity : { clientIdentity, prepareIdentity }) {
            if (!trusted.contains(identity))
                trusted.append(identity);
        }
        m_globalSettings->set("TrustedHorizonPrograms", Json::fromStringList(trusted));
        inst->settings()->set("HorizonClientPath", path);
        inst->settings()->set("HorizonResourcesPath", resources.canonicalFilePath());
    }
    if (m_using_loader)
        components->setComponentVersion(m_loader, m_loader_version->descriptor());

    if (!m_localFile.isEmpty()) {
        bool installed = false;
        switch (m_localKind) {
            case LocalFile::JarMod:
                installed = components->installJarMods({ m_localFile });
                break;
            case LocalFile::Component: {
                QFile file(m_localFile);
                if (!file.open(QIODevice::ReadOnly))
                    break;
                const auto patch = QJsonDocument::fromJson(file.readAll()).object();
                const auto uid = patch.value("uid").toString();
                bool compatible = true;
                for (const auto& dependency : patch.value("requires").toArray()) {
                    const auto requirement = dependency.toObject();
                    const auto expected = requirement.value("equals").toString();
                    if (requirement.value("uid").toString() == "net.minecraft" && !expected.isEmpty() && expected != gameVersion)
                        compatible = false;
                }
                static const QRegularExpression validUid(R"(^[A-Za-z0-9]+(?:[._-][A-Za-z0-9]+)+$)");
                if (compatible && validUid.match(uid).hasMatch() && uid != "net.minecraft" && patch.value("formatVersion").toInt() == 1) {
                    installed = components->installComponents({ m_localFile });
                    if (installed) {
                        inst->settings()->set("OverrideModDownloadLoaders", true);
                        inst->settings()->set("ModDownloadLoaders",
                                              Json::fromStringList({ m_automaticLoader == AutomaticLoader::Ornithe ? "ornithe" : "rift" }));
                    }
                }
                break;
            }
        }
        if (!installed) {
            emitFailed(tr("Could not install the selected game or loader file."));
            return nullptr;
        }
    }

    inst->setName(name());
    inst->setIconKey(m_instIcon);

    return inst;
}
