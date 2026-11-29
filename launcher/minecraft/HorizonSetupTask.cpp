// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonSetupTask.h"

#ifdef Q_OS_LINUX
#include <openssl/evp.h>
#endif
#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <memory>

#include "Application.h"
#include "Json.h"
#include "archive/ExtractZipTask.h"
#include "java/download/ArchiveDownloadTask.h"
#include "launch/LaunchStep.h"
#include "minecraft/HorizonLaunch.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/MinecraftLoadAndCheck.h"
#include "net/ChecksumValidator.h"
#include "net/NetJob.h"
#include "tasks/SequentialTask.h"

namespace {
const QString releaseUrl = "https://github.com/horizon-rust/horizon/releases/download/nightly/";
const QString archiveName = "horizon-linux-x86_64.tar.gz";
const QString gameVersion = "26.3";

bool isHexDigest(const QString& text, int length)
{
    static const QRegularExpression hex("^[a-fA-F0-9]+$");
    return text.size() == length && hex.match(text).hasMatch();
}

bool verifyRelease(const QByteArray& sums, const QByteArray& signatures)
{
#ifdef Q_OS_LINUX
    // Horizon's published release key. A release or mirror cannot substitute its own key.
    const auto keyBytes = QByteArray::fromBase64("MU4oiIQcCxkZvbwSjjXs7SySCuM6ywRQ3nGaJYZG0gw=");
    const auto message = "horizon release nightly\n" + sums;
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
        EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char*>(keyBytes.constData()),
                                    keyBytes.size()),
        EVP_PKEY_free);
    if (!key)
        return false;
    for (const auto& line : signatures.split('\n')) {
        const auto signature = QByteArray::fromBase64(line.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
        if (signature.size() != 64)
            continue;
        const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        if (context && EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) == 1 &&
            EVP_DigestVerify(context.get(), reinterpret_cast<const unsigned char*>(signature.constData()), signature.size(),
                             reinterpret_cast<const unsigned char*>(message.constData()), message.size()) == 1)
            return true;
    }
#endif
    return false;
}

Net::Download::Ptr checkedFile(const QUrl& url, const QString& path, const QString& digest, QCryptographicHash::Algorithm algorithm)
{
    const auto action = Net::Download::makeFile(url, path);
    action->addValidator(new Net::ChecksumValidator(algorithm, digest));
    return action;
}
}  // namespace

HorizonSetupTask::HorizonSetupTask(MinecraftInstance* instance)
    : m_instance(instance), m_directory(QDir(instance->instanceRoot()).filePath("horizon-XXXXXX"))
{}

bool HorizonSetupTask::isSupported()
{
#if defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return true;
#else
    return false;
#endif
}

void HorizonSetupTask::executeTask()
{
    if (!isSupported() || !m_directory.isValid()) {
        emitFailed(tr("Could not create a folder for automatic Horizon setup."));
        return;
    }
    setAbortable(true);
    downloadBuild();
}

void HorizonSetupTask::runStage(Task::Ptr task, std::function<void()> next, const QString& error)
{
    m_step = std::move(task);
    // Keep the current job alive through its finished callback when the next step replaces it.
    connect(m_step.get(), &Task::finished, this, [this, next = std::move(next), error, step = m_step.get()] {
        const auto current = m_step;
        if (m_aborted)
            emitAborted();
        else if (!step->wasSuccessful())
            emitFailed(error.arg(step->failReason()));
        else
            next();
    });
    connect(m_step.get(), &Task::progress, this, &Task::setProgress);
    connect(m_step.get(), &Task::stepProgress, this, &HorizonSetupTask::propagateStepProgress);
    connect(m_step.get(), &Task::status, this, &Task::setDetails);
    m_step->start();
}

void HorizonSetupTask::downloadBuild()
{
    setStatus(tr("Verifying the Horizon release"));
    auto job = makeShared<NetJob>("Horizon signed release", APPLICATION->network());
    const auto [sumsAction, sums] = Net::Download::makeByteArray(QUrl(releaseUrl + "SHA256SUMS"));
    const auto [signatureAction, signature] = Net::Download::makeByteArray(QUrl(releaseUrl + "SHA256SUMS.sig"));
    job->addNetAction(sumsAction);
    job->addNetAction(signatureAction);
    runStage(
        job,
        [this, sums, signature] {
            if (!verifyRelease(*sums, *signature)) {
                emitFailed(tr("The Horizon release signature could not be verified."));
                return;
            }
            const QRegularExpression checksum(QStringLiteral("^([0-9a-fA-F]{64}) [ *]%1$").arg(QRegularExpression::escape(archiveName)));
            QString hash;
            for (const auto& line : sums->split('\n')) {
                const auto match = checksum.match(QString::fromLatin1(line));
                if (match.hasMatch()) {
                    hash = match.captured(1);
                    break;
                }
            }
            if (hash.isEmpty()) {
                emitFailed(tr("The signed Horizon release has no build for Linux x86-64."));
                return;
            }
            setStatus(tr("Downloading Horizon"));
            const auto archive = m_directory.filePath(archiveName);
            auto download = makeShared<NetJob>("Horizon client", APPLICATION->network());
            download->addNetAction(checkedFile(QUrl(releaseUrl + archiveName), archive, hash, QCryptographicHash::Sha256));
            const QDir output(m_directory.filePath("client"));
            runStage(
                download,
                [this, archive, output] {
                    runStage(
                        makeShared<MMCZip::ExtractZipTask>(archive, output),
                        [this, archive, output] {
                            QFile::remove(archive);
                            QDirIterator entries(output.absolutePath(), { "horizon-client" }, QDir::Files, QDirIterator::Subdirectories);
                            while (entries.hasNext()) {
                                const auto path = QFileInfo(entries.next()).canonicalFilePath();
                                const auto preparer = Horizon::preparerFor(path);
                                if (path.startsWith(output.absolutePath() + '/') && QFileInfo(path).isExecutable() &&
                                    preparer.startsWith(output.absolutePath() + '/') && QFileInfo(preparer).isExecutable()) {
                                    m_client = path;
                                    break;
                                }
                            }
                            if (m_client.isEmpty()) {
                                emitFailed(tr("The Horizon build is missing horizon-client or horizon-prepare."));
                                return;
                            }
                            loadMinecraftFiles();
                        },
                        tr("Could not unpack Horizon: %1"));
                },
                tr("Could not download the verified Horizon build: %1"));
        },
        tr("The official Horizon release is unavailable: %1"));
}

void HorizonSetupTask::loadMinecraftFiles()
{
    setStatus(tr("Downloading Minecraft files for Horizon"));
    auto findVersion = makeShared<NetJob>("Minecraft version manifest", APPLICATION->network());
    const auto [manifestAction, manifest] =
        Net::Download::makeByteArray(QUrl("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"));
    findVersion->addNetAction(manifestAction);
    runStage(
        findVersion,
        [this, manifest] {
            QJsonObject entry;
            const auto versions = QJsonDocument::fromJson(*manifest).object().value("versions").toArray();
            for (const auto& version : versions) {
                if (version.toObject().value("id").toString() == gameVersion) {
                    entry = version.toObject();
                    break;
                }
            }
            const QUrl url(entry.value("url").toString());
            const auto sha = entry.value("sha1").toString();
            if (url.scheme() != "https" || !isHexDigest(sha, 40)) {
                emitFailed(tr("Minecraft 26.3 was not found in Mojang's version manifest."));
                return;
            }
            auto metadata = makeShared<NetJob>("Minecraft 26.3 metadata", APPLICATION->network());
            const auto versionFile = m_directory.filePath("26.3.json");
            metadata->addNetAction(checkedFile(url, versionFile, sha, QCryptographicHash::Sha1));
            runStage(
                metadata,
                [this, versionFile] {
                    QFile file(versionFile);
                    if (!file.open(QIODevice::ReadOnly)) {
                        emitFailed(tr("Could not read the Minecraft version manifest."));
                        return;
                    }
                    const auto artifacts = QJsonDocument::fromJson(file.readAll()).object().value("downloads").toObject();
                    auto jars = makeShared<NetJob>("Minecraft client and server jars", APPLICATION->network());
                    for (const auto& name : { QStringLiteral("client"), QStringLiteral("server") }) {
                        const auto artifact = artifacts.value(name).toObject();
                        const QUrl url(artifact.value("url").toString());
                        const auto sha = artifact.value("sha1").toString();
                        if (url.scheme() != "https" || !isHexDigest(sha, 40)) {
                            emitFailed(tr("Minecraft download information is missing for %1.").arg(name));
                            return;
                        }
                        jars->addNetAction(checkedFile(url, m_directory.filePath(name + ".jar"), sha, QCryptographicHash::Sha1));
                    }
                    auto files = makeShared<SequentialTask>();
                    files->addTask(makeShared<MinecraftLoadAndCheck>(m_instance, Net::Mode::Online));
                    for (const auto& task : m_instance->createUpdateTask())
                        files->addTask(task);
                    files->addTask(jars);
                    runStage(files, [this] { loadJava(); }, tr("Could not download Minecraft files: %1"));
                },
                tr("Could not download Minecraft 26.3 metadata: %1"));
        },
        tr("Could not download Mojang's version manifest: %1"));
}

void HorizonSetupTask::loadJava()
{
    setStatus(tr("Downloading Java 25 for Horizon preparation"));
    auto job = makeShared<NetJob>("Temurin Java 25 metadata", APPLICATION->network());
    const auto [action, body] = Net::Download::makeByteArray(
        QUrl("https://api.adoptium.net/v3/assets/latest/25/hotspot?architecture=x64&image_type=jdk&os=linux&vendor=eclipse"));
    job->addNetAction(action);
    runStage(
        job,
        [this, body] {
            const auto assets = QJsonDocument::fromJson(*body).array();
            if (!assets.isEmpty()) {
                const auto package = assets.first().toObject().value("binary").toObject().value("package").toObject();
                const QUrl url(package.value("link").toString());
                const auto sha = package.value("checksum").toString();
                if (url.scheme() == "https" && isHexDigest(sha, 64)) {
                    auto java = makeShared<Java::ArchiveDownloadTask>(url, m_directory.filePath("jdk"), "sha256", sha);
                    runStage(java, [this] { prepareResources(); }, tr("Could not install Java 25: %1"));
                    return;
                }
            }
            emitFailed(tr("No Java 25 package for Linux x86-64 was returned by Adoptium."));
        },
        tr("Could not retrieve Java 25 from Adoptium: %1"));
}

void HorizonSetupTask::prepareResources()
{
    setStatus(tr("Preparing Horizon resources"));
    const auto preparer = Horizon::preparerFor(m_client);
    const auto resources = m_directory.filePath("resources");
    m_preparer = new QProcess(this);
    m_preparer->setWorkingDirectory(QFileInfo(preparer).absolutePath());
    auto output = std::make_shared<QByteArray>();
    connect(m_preparer, &QProcess::readyReadStandardOutput, this, [this, output] {
        output->append(m_preparer->readAllStandardOutput());
        while (const auto index = output->indexOf('\n') + 1) {
            const auto record = QJsonDocument::fromJson(output->left(index)).object();
            output->remove(0, index);
            if (const auto fraction = record.value("fraction"); fraction.isDouble())
                setProgress(qBound(0, int(100 * fraction.toDouble()), 100), 100);
            if (const auto message = record.value("message").toString(); !message.isEmpty())
                setDetails(message);
        }
    });
    connect(m_preparer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            emitFailed(tr("Could not start horizon-prepare."));
    });
    connect(m_preparer, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, resources](int code, QProcess::ExitStatus status) {
                if (m_aborted) {
                    emitAborted();
                    return;
                }
                if (status != QProcess::NormalExit || code != 0 || !QFileInfo(resources).isDir()) {
                    emitFailed(
                        tr("horizon-prepare failed: %1").arg(QString::fromUtf8(m_preparer->readAllStandardError()).trimmed().right(2048)));
                    return;
                }
                const auto client = Horizon::executableIdentity(m_client);
                const auto prepare = Horizon::executableIdentity(Horizon::preparerFor(m_client));
                if (client.isEmpty() || prepare.isEmpty()) {
                    emitFailed(tr("The installed Horizon executables could not be verified."));
                    return;
                }
                auto trusted = Json::toStringList(APPLICATION->settings()->get("TrustedHorizonPrograms").toString());
                for (const auto& identity : { client, prepare }) {
                    if (!trusted.contains(identity))
                        trusted.append(identity);
                }
                APPLICATION->settings()->set("TrustedHorizonPrograms", Json::fromStringList(trusted));
                {
                    const SettingsObject::Lock lock(m_instance->settings());
                    m_instance->settings()->set("HorizonClientPath", m_client);
                    m_instance->settings()->set("HorizonResourcesPath", resources);
                }
                QDir(m_directory.filePath("jdk")).removeRecursively();
                for (const auto& file : { "client.jar", "server.jar", "26.3.json" })
                    QFile::remove(m_directory.filePath(file));
                m_directory.setAutoRemove(false);
                emitSucceeded();
            });
    const QDir root(APPLICATION->dataRoot());
    m_preparer->start(preparer, { "--prepare", "--complete", "--progress", "json", "--output", resources, "--version-json",
                                  m_directory.filePath("26.3.json"), "--client-jar", m_directory.filePath("client.jar"), "--server-jar",
                                  m_directory.filePath("server.jar"), "--assets-dir", root.filePath("assets"), "--libraries-dir",
                                  root.filePath("libraries"), "--java-home", m_directory.filePath("jdk") });
    m_preparer->closeWriteChannel();
}

bool HorizonSetupTask::abort()
{
    if (m_preparer && m_preparer->state() != QProcess::NotRunning) {
        m_aborted = true;
        m_preparer->kill();
        return true;
    }
    if (!m_step || !m_step->canAbort())
        return false;
    m_aborted = true;
    if (m_step->abort())
        return true;
    m_aborted = false;
    return false;
}
