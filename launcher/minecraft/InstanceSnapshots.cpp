// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSnapshots.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUuid>
#include <QVBoxLayout>

#include <filesystem>

#include "Application.h"
#include "InstanceList.h"
#include "StringUtils.h"
#include "minecraft/MinecraftInstance.h"
#include "ui/widgets/DownloadMenu.h"

namespace {
namespace fs = std::filesystem;

QString caption(const char* text)
{
    return QCoreApplication::translate("InstanceSnapshots", text);
}

QString storage(BaseInstance* instance)
{
    const auto key = instance->uuid().isEmpty() ? instance->id() : instance->uuid();
    const auto safeKey = QString::fromLatin1(key.toUtf8().toHex());
    return QFileInfo(instance->instanceRoot()).dir().filePath(".snapshots/" + safeKey);
}

QString worldsPath(BaseInstance* instance)
{
    if (auto* java = dynamic_cast<MinecraftInstance*>(instance))
        return QDir(instance->instanceRoot()).relativeFilePath(java->worldDir());
    return {};
}

bool copyTree(const QString& source, const QString& target, const QString& exclude = {})
{
    const auto options = fs::copy_options::recursive | fs::copy_options::copy_symlinks;
    if (exclude.isEmpty()) {
        std::error_code error;
        fs::copy(StringUtils::toStdString(source), StringUtils::toStdString(target), options, error);
        return !error;
    }
    if (QFileInfo(source).isSymLink() || !QDir().mkpath(target))
        return false;

    const auto split = exclude.indexOf('/');
    const auto top = exclude.section('/', 0, 0);
    const auto entries = QDir(source).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const auto& entry : entries) {
        const auto name = entry.fileName();
        if (name == top && split < 0)
            continue;
        if (!copyTree(entry.absoluteFilePath(), QDir(target).filePath(name), name == top ? exclude.mid(split + 1) : QString()))
            return false;
    }
    return true;
}

bool busy(QWidget* parent, BaseInstance* instance, bool restoring)
{
    if (!instance->isRunning() && !DownloadMenu::isBusy(instance) && (!restoring || !APPLICATION->hasInstanceWindow(instance->id())))
        return false;
    QMessageBox::warning(parent, caption("Snapshots"),
                         caption("Close the game and finish active downloads first. To restore a snapshot, close the instance window as well."));
    return true;
}

bool writeSnapshot(QWidget* parent, BaseInstance* instance, const QString& description, bool worlds)
{
    if (busy(parent, instance, false))
        return false;
    instance->saveNow();
    const auto folder = storage(instance);
    const auto date = QDateTime::currentDateTimeUtc();
    bool saved = false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (QDir().mkpath(folder)) {
        QTemporaryDir staging(QDir(folder).filePath(".creating-XXXXXX"));
        if (staging.isValid() && !QFileInfo(instance->instanceRoot()).isSymLink() &&
            copyTree(instance->instanceRoot(), staging.filePath("instance"), worlds ? QString() : worldsPath(instance))) {
            QSaveFile metadata(staging.filePath("snapshot.json"));
            const QJsonObject info{{"date", date.toString(Qt::ISODateWithMs)}, {"description", description}, {"worlds", worlds}};
            const auto encoded = QJsonDocument(info).toJson();
            if (metadata.open(QIODevice::WriteOnly) && metadata.write(encoded) == encoded.size() && metadata.commit()) {
                const auto name = date.toString("yyyyMMdd-hhmmss-zzz") + "-" + QUuid::createUuid().toString(QUuid::Id128);
                saved = QDir().rename(staging.path(), QDir(folder).filePath(name));
            }
        }
    }
    QApplication::restoreOverrideCursor();
    if (!saved)
        QMessageBox::warning(parent, caption("Snapshots"), caption("The snapshot could not be saved."));
    return saved;
}
}  // namespace

bool InstanceSnapshots::beforeUpdate(QWidget* parent, BaseInstance* instance, const QString& description)
{
    return writeSnapshot(parent, instance, description, false);
}

void InstanceSnapshots::create(QWidget* parent, BaseInstance* instance)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(caption("Create snapshot"));
    QVBoxLayout layout(&dialog);
    QCheckBox worlds(caption("Include worlds"), &dialog);
    layout.addWidget(&worlds);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout.addWidget(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted && writeSnapshot(parent, instance, caption("Manual snapshot"), worlds.isChecked()))
        QMessageBox::information(parent, caption("Snapshots"), caption("Snapshot saved."));
}

void InstanceSnapshots::restore(QWidget* parent, BaseInstance* instance)
{
    if (busy(parent, instance, true))
        return;
    const auto id = instance->id();
    const auto dir = QDir(storage(instance));
    const auto entries = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    QList<QPair<QString, bool>> snapshots;
    QStringList labels;
    for (const auto& entry : entries) {
        QFile meta(dir.filePath(entry + "/snapshot.json"));
        if (!meta.open(QIODevice::ReadOnly))
            continue;
        const auto info = QJsonDocument::fromJson(meta.readAll()).object();
        const auto date = QDateTime::fromString(info.value("date").toString(), Qt::ISODateWithMs);
        if (!date.isValid())
            continue;
        const bool worlds = info.value("worlds").toBool();
        labels.append(date.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz") + " — " + info.value("description").toString());
        snapshots.append({dir.filePath(entry + "/instance"), worlds});
    }
    if (labels.isEmpty()) {
        QMessageBox::information(parent, caption("Snapshots"), caption("This instance has no snapshots yet."));
        return;
    }
    bool accepted = false;
    const auto label = QInputDialog::getItem(parent, caption("Restore snapshot"), caption("Snapshot"), labels, 0, false, &accepted);
    const auto index = labels.indexOf(label);
    if (!accepted || index < 0)
        return;
    const auto [source, includesWorlds] = snapshots.at(index);
    const auto message = includesWorlds ? caption("Restore this snapshot? This also restores the worlds stored in it.")
                                        : caption("Restore this snapshot? Your current worlds will be kept.");
    if (QMessageBox::question(parent, caption("Restore snapshot"), message, QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;

    instance = APPLICATION->instances()->getInstanceById(id);
    if (!instance || busy(parent, instance, true))
        return;
    // Keep a complete recovery snapshot before changing the active instance.
    if (!writeSnapshot(parent, instance, caption("Before restoring a snapshot"), true))
        return;

    const auto root = instance->instanceRoot();
    QTemporaryDir staging(QFileInfo(root).dir().filePath(".restoring-XXXXXX"));
    const auto restored = staging.filePath("instance");
    bool success = false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (staging.isValid() && copyTree(source, restored)) {
        bool ready = true;
        const auto worlds = worldsPath(instance);
        if (!includesWorlds && !worlds.isEmpty() && QFileInfo(QDir(root).filePath(worlds)).exists()) {
            const auto snapshot = QDir(restored);
            const auto gameDir = snapshot.filePath(snapshot.exists("minecraft") || !snapshot.exists(".minecraft")
                                                       ? "minecraft" : ".minecraft");
            const auto destination = QDir(gameDir).filePath("saves");
            ready = !QFileInfo(gameDir).isSymLink() && QDir().mkpath(gameDir) &&
                    copyTree(QDir(root).filePath(worlds), destination);
        }
        if (ready)
            success = APPLICATION->instances()->replaceWithSnapshot(id, restored);
    }
    QApplication::restoreOverrideCursor();
    if (!success) {
        const auto backup = staging.filePath("original");
        if (staging.isValid() && QFileInfo::exists(backup)) {
            staging.setAutoRemove(false);
            QMessageBox::warning(parent, caption("Snapshots"), caption("Could not restore the selected snapshot. The original files are in %1.").arg(backup));
        } else {
            QMessageBox::warning(parent, caption("Snapshots"), caption("Could not restore the selected snapshot."));
        }
    }
}
