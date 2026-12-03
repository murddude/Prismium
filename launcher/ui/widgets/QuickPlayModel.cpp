// SPDX-License-Identifier: GPL-3.0-only
#include "QuickPlayModel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QIcon>
#include <QMimeData>
#include <QUuid>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QHostAddress>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QRegularExpression>
#include <QUrl>

#include "Application.h"
#include "InstanceList.h"
#include "icons/IconList.h"
#include "LaunchMode.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "settings/Setting.h"
#include "ui/dialogs/IconPickerDialog.h"

namespace {
MinecraftInstance* javaInstance(BaseInstance* instance)
{
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (!minecraft || minecraft->settings()->get("HorizonAutoInstall").toBool() ||
        !minecraft->settings()->get("HorizonClientPath").toString().isEmpty() ||
        !minecraft->settings()->get("HorizonLauncherPath").toString().isEmpty())
        return nullptr;
    return minecraft;
}

bool validServerAddress(const QString& address)
{
    if (address.isEmpty() || address.contains(QRegularExpression(R"([\s/@?#\\])")))
        return false;
    if (!address.startsWith('[') && address.count(':') > 1)
        return QHostAddress(address).protocol() == QAbstractSocket::IPv6Protocol;
    const QUrl url("minecraft://" + address, QUrl::StrictMode);
    return url.isValid() && !url.host().isEmpty() && !address.endsWith(':') && url.port() != 0;
}

QString instanceKey(BaseInstance* instance)
{
    return instance->uuid().isEmpty() ? instance->id() : instance->uuid();
}
QJsonArray readShortcuts()
{
    return QJsonDocument::fromJson(APPLICATION->settings()->get("QuickPlayShortcuts").toString().toUtf8()).array();
}

void writeShortcuts(const QJsonArray& shortcuts)
{
    APPLICATION->settings()->set("QuickPlayShortcuts", QString::fromUtf8(QJsonDocument(shortcuts).toJson(QJsonDocument::Compact)));
}

constexpr auto shortcutPrefix = "quick-play/";

bool configureShortcut(QWidget* parent, const QString& title, QJsonObject& shortcut)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    QFormLayout form(&dialog);
    QLineEdit name(shortcut.value("name").toString(), &dialog);
    QComboBox group(&dialog);
    group.setEditable(true);
    group.addItem(QuickPlayModel::tr("No group"), QString());
    for (const auto& item : QuickPlayModel::groups())
        group.addItem(item, item);
    const auto savedGroup = shortcut.value("group").toString();
    const auto groupIndex = group.findData(savedGroup);
    if (groupIndex >= 0)
        group.setCurrentIndex(groupIndex);
    else
        group.setEditText(savedGroup);
    QCheckBox version(QuickPlayModel::tr("Show version on shortcut"), &dialog);
    version.setChecked(shortcut.value("showVersion").toBool());
    QCheckBox address(QuickPlayModel::tr("Show address on shortcut"), &dialog);
    const bool server = !shortcut.value("world").toBool();
    address.setChecked(server && shortcut.value("showAddress").toBool());
    address.setVisible(server);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form.addRow(QuickPlayModel::tr("Name"), &name);
    form.addRow(QuickPlayModel::tr("Group"), &group);
    form.addRow(&version);
    if (server)
        form.addRow(&address);
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    if (!name.text().trimmed().isEmpty())
        shortcut.insert("name", name.text().trimmed());
    const bool choseNoGroup = group.currentIndex() == 0 && group.currentText() == group.itemText(0);
    shortcut.insert("group", choseNoGroup ? QString() : group.currentText().trimmed());
    shortcut.insert("showVersion", version.isChecked());
    shortcut.insert("showAddress", address.isChecked());
    return true;
}
}  // namespace

QuickPlayModel::QuickPlayModel(QObject* parent) : QAbstractListModel(parent)
{
    m_shortcuts = readShortcuts();
    bool migrated = false;
    for (qsizetype row = 0; row < m_shortcuts.size(); ++row) {
        auto shortcut = m_shortcuts.at(row).toObject();
        if (shortcut.value("id").toString().isEmpty()) {
            shortcut.insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_shortcuts.replace(row, shortcut);
            migrated = true;
        }
    }
    if (migrated)
        writeShortcuts(m_shortcuts);

    auto* instances = APPLICATION->instances();
    connect(instances, &QAbstractItemModel::rowsInserted, this, &QuickPlayModel::refreshPresentation, Qt::QueuedConnection);
    connect(instances, &QAbstractItemModel::rowsRemoved, this, &QuickPlayModel::refreshPresentation, Qt::QueuedConnection);
    connect(instances, &QAbstractItemModel::modelReset, this, &QuickPlayModel::refreshPresentation, Qt::QueuedConnection);
    connect(instances, &QAbstractItemModel::dataChanged, this, &QuickPlayModel::refreshPresentation, Qt::QueuedConnection);
    const auto setting = APPLICATION->settings()->getSetting("QuickPlayShortcuts");
    connect(setting.get(), &Setting::SettingChanged, this, &QuickPlayModel::readSettings);
    refreshPresentation();
}

void QuickPlayModel::readSettings()
{
    const auto updated = readShortcuts();
    bool sameRows = updated.size() == m_shortcuts.size();
    for (qsizetype row = 0; sameRows && row < updated.size(); ++row)
        sameRows = updated.at(row).toObject().value("id") == m_shortcuts.at(row).toObject().value("id");
    if (updated.size() == m_shortcuts.size() + 1) {
        auto prefix = updated;
        prefix.removeLast();
        if (prefix == m_shortcuts) {
            const auto row = rowCount();
            beginInsertRows({}, row, row);
            m_shortcuts = updated;
            endInsertRows();
            refreshPresentation();
            return;
        }
    }
    if (!sameRows)
        beginResetModel();
    m_shortcuts = updated;
    if (!sameRows)
        endResetModel();
    refreshPresentation();
}

void QuickPlayModel::refreshPresentation()
{
    for (const auto& value : m_shortcuts) {
        const auto shortcut = value.toObject();
        if (!shortcut.value("showVersion").toBool() || !shortcut.value("version").toString().isEmpty())
            continue;
        if (auto* instance = javaInstance(APPLICATION->instances()->getInstanceById(shortcut.value("instance").toString()))) {
            auto* profile = instance->getPackProfile();
            if (profile->getComponentVersion("net.minecraft").isEmpty() && !profile->getCurrentTask())
                static_cast<void>(profile->reload(Net::Mode::Offline));
        }
    }
    if (!m_shortcuts.isEmpty())
        emit dataChanged(index(0), index(rowCount() - 1));
}

int QuickPlayModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_shortcuts.size());
}

Qt::ItemFlags QuickPlayModel::flags(const QModelIndex& index) const
{
    return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled : Qt::NoItemFlags;
}

QMimeData* QuickPlayModel::mimeData(const QModelIndexList& indexes) const
{
    if (indexes.size() != 1)
        return nullptr;
    auto* mime = new QMimeData;
    mime->setData("application/x-instanceid", indexes.first().data(InstanceList::InstanceIDRole).toString().toUtf8());
    return mime;
}

int QuickPlayModel::rowForId(const QString& id) const
{
    if (!id.startsWith(shortcutPrefix))
        return -1;
    for (int row = 0; row < rowCount(); ++row) {
        if (id == shortcutPrefix + m_shortcuts.at(row).toObject().value("id").toString())
            return row;
    }
    return -1;
}

QVariant QuickPlayModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const auto shortcut = m_shortcuts.at(index.row()).toObject();
    const auto name = shortcut.value("name").toString();
    switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
            return name;
        case Qt::DecorationRole: {
            const auto icon = shortcut.value("icon").toString();
            if (!icon.isEmpty())
                return APPLICATION->icons()->getIcon(icon);
            return QIcon::fromTheme(shortcut.value("world").toBool() ? "worlds" : "server");
        }
        case InstanceList::InstanceIDRole:
            return shortcutPrefix + shortcut.value("id").toString();
        case InstanceList::GroupRole:
            return shortcut.value("group").toString();
        case SearchRole: {
            auto version = shortcut.value("version").toString();
            if (version.isEmpty()) {
                if (const auto* instance = javaInstance(APPLICATION->instances()->getInstanceById(shortcut.value("instance").toString())))
                    version = instance->getPackProfile()->getComponentVersion("net.minecraft");
            }
            return QStringList{version, shortcut.value("target").toString()};
        }
        case DetailsRole:
        case Qt::ToolTipRole: {
            const auto* instance = javaInstance(APPLICATION->instances()->getInstanceById(shortcut.value("instance").toString()));
            QStringList details;
            if (shortcut.value("showVersion").toBool()) {
                auto version = shortcut.value("version").toString();
                if (version.isEmpty() && instance)
                    version = instance->getPackProfile()->getComponentVersion("net.minecraft");
                if (!version.isEmpty())
                    details.append(version);
            }
            if (!shortcut.value("world").toBool() && shortcut.value("showAddress").toBool())
                details.append(shortcut.value("target").toString());
            if (!instance)
                details.append(tr("Instance unavailable"));
            else if (instance->name() != name)
                details.append(instance->name());
            if (role == DetailsRole)
                return details;
            return details.isEmpty() ? name : name + '\n' + details.join('\n');
        }
    }
    return {};
}

QStringList QuickPlayModel::groups()
{
    auto names = APPLICATION->instances()->getGroups();
    for (const auto& value : readShortcuts()) {
        const auto group = value.toObject().value("group").toString();
        if (!group.isEmpty() && !names.contains(group))
            names.append(group);
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

void QuickPlayModel::renameGroup(const QString& from, const QString& to)
{
    auto shortcuts = readShortcuts();
    bool changed = false;
    for (qsizetype row = 0; row < shortcuts.size(); ++row) {
        auto shortcut = shortcuts.at(row).toObject();
        if (shortcut.value("group").toString() != from)
            continue;
        shortcut.insert("group", to);
        shortcuts.replace(row, shortcut);
        changed = true;
    }
    if (changed)
        writeShortcuts(shortcuts);
}

bool QuickPlayModel::moveToGroup(const QString& id, const QString& group)
{
    if (!id.startsWith(shortcutPrefix))
        return false;
    auto shortcuts = readShortcuts();
    for (qsizetype row = 0; row < shortcuts.size(); ++row) {
        auto shortcut = shortcuts.at(row).toObject();
        if (id != shortcutPrefix + shortcut.value("id").toString())
            continue;
        shortcut.insert("group", group);
        shortcuts.replace(row, shortcut);
        writeShortcuts(shortcuts);
        break;
    }
    return true;
}

void QuickPlayModel::addShortcut(QWidget* parent,
                                  BaseInstance* instance,
                                  const QString& name,
                                  const QString& target,
                                  bool world,
                                  const QString& version)
{
    if (!javaInstance(instance))
        return;
    if (!world && !validServerAddress(target)) {
        QMessageBox::warning(parent, tr("Could not open shortcut"), tr("The server address is invalid."));
        return;
    }
    const auto key = instanceKey(instance);
    auto shortcuts = readShortcuts();
    for (qsizetype row = 0; row < shortcuts.size(); ++row) {
        auto existing = shortcuts.at(row).toObject();
        if (existing.value("instance").toString() == key && existing.value("target").toString() == target &&
            existing.value("world").toBool() == world) {
            if (!version.isEmpty())
                existing.insert("version", version);
            if (configureShortcut(parent, tr("Edit shortcut"), existing)) {
                shortcuts.replace(row, existing);
                writeShortcuts(shortcuts);
            }
            return;
        }
    }

    QJsonObject shortcut{
        { "id", QUuid::createUuid().toString(QUuid::WithoutBraces) },
        { "name", name.trimmed().isEmpty() ? target : name },
        { "group", APPLICATION->instances()->getInstanceGroup(instance->id()) },
        { "instance", key },
        { "target", target },
        { "world", world },
        { "version", version },
    };
    if (configureShortcut(parent, tr("Add as shortcut"), shortcut)) {
        shortcuts.append(shortcut);
        writeShortcuts(shortcuts);
    }
}

void QuickPlayModel::editShortcut(QWidget* parent, const QString& id)
{
    const auto row = rowForId(id);
    if (row < 0)
        return;
    auto shortcut = m_shortcuts.at(row).toObject();
    if (!configureShortcut(parent, tr("Edit shortcut"), shortcut))
        return;
    const auto currentRow = rowForId(id);
    if (currentRow < 0)
        return;
    auto updated = m_shortcuts;
    updated.replace(currentRow, shortcut);
    writeShortcuts(updated);
}

BaseInstance* QuickPlayModel::linkedInstance(const QString& id) const
{
    const auto row = rowForId(id);
    if (row < 0)
        return nullptr;
    return javaInstance(APPLICATION->instances()->getInstanceById(m_shortcuts.at(row).toObject().value("instance").toString()));
}

void QuickPlayModel::setShortcutValue(const QString& id, const QString& key, const QString& value)
{
    const auto row = rowForId(id);
    if (row < 0)
        return;
    auto updated = m_shortcuts;
    auto shortcut = updated.at(row).toObject();
    shortcut.insert(key, value);
    updated.replace(row, shortcut);
    writeShortcuts(updated);
}

void QuickPlayModel::renameShortcut(QWidget* parent, const QString& id)
{
    const auto row = rowForId(id);
    if (row < 0)
        return;
    bool accepted = false;
    const auto name = QInputDialog::getText(parent, tr("Rename shortcut"), tr("Name"), QLineEdit::Normal,
                                            m_shortcuts.at(row).toObject().value("name").toString(), &accepted).trimmed();
    if (accepted && !name.isEmpty())
        setShortcutValue(id, "name", name);
}

void QuickPlayModel::changeShortcutIcon(QWidget* parent, const QString& id)
{
    const auto row = rowForId(id);
    if (row < 0)
        return;
    IconPickerDialog dialog(parent);
    if (dialog.execWithSelection(m_shortcuts.at(row).toObject().value("icon").toString()) == QDialog::Accepted)
        setShortcutValue(id, "icon", dialog.selectedIconKey);
}

void QuickPlayModel::copyShortcut(QWidget* parent, const QString& id)
{
    const auto row = rowForId(id);
    if (row < 0)
        return;
    auto shortcut = m_shortcuts.at(row).toObject();
    shortcut.insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!configureShortcut(parent, tr("Copy shortcut"), shortcut))
        return;
    auto updated = m_shortcuts;
    updated.append(shortcut);
    writeShortcuts(updated);
}

void QuickPlayModel::removeShortcut(const QString& id)
{
    const auto row = rowForId(id);
    if (row >= 0) {
        auto updated = m_shortcuts;
        updated.removeAt(row);
        writeShortcuts(updated);
    }
}

void QuickPlayModel::launchShortcut(QWidget* parent, const QString& id)
{
    const auto row = rowForId(id);
    if (row < 0)
        return;
    const auto shortcut = m_shortcuts.at(row).toObject();
    auto* instance = static_cast<MinecraftInstance*>(linkedInstance(id));
    const auto target = shortcut.value("target").toString();
    const bool world = shortcut.value("world").toBool();
    QString error;
    if (!instance)
        error = tr("The instance for this shortcut is unavailable.");
    else if (instance->isRunning())
        error = tr("Close the running game before using this shortcut.");
    else if (world) {
        if (target.isEmpty() || target.contains('\n') || target.contains('\r') || QFileInfo(target).fileName() != target ||
            !QFileInfo::exists(QDir(instance->worldDir()).filePath(target + "/level.dat")))
            error = tr("This world is no longer in the selected instance.");
        else if (!instance->traits().contains("feature:is_quick_play_singleplayer")) {
            auto* profile = instance->getPackProfile();
            if (!profile->getCurrentTask())
                static_cast<void>(profile->reload(Net::Mode::Offline));
            if (!instance->traits().contains("feature:is_quick_play_singleplayer"))
                error = tr("This Minecraft version does not support opening a world directly.");
        }
    } else if (!validServerAddress(target)) {
        error = tr("The server address is invalid.");
    }

    if (!error.isEmpty()) {
        QMessageBox::warning(parent, tr("Could not open shortcut"), error);
        return;
    }

    APPLICATION->launch(instance, LaunchMode::Normal, std::make_shared<MinecraftTarget>(MinecraftTarget::parse(target, world)));
}
