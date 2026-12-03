// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "CustomPage.h"
#include "ui_CustomPage.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QUrlQuery>

#include "Application.h"
#include "Filter.h"
#include "InstanceImportTask.h"
#include "Version.h"
#include "meta/Index.h"
#include "meta/VersionList.h"
#include "minecraft/HorizonSetupTask.h"
#include "minecraft/LegacyLoaderInstall.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "ui/dialogs/NewInstanceDialog.h"

namespace {
enum Loader { NoLoader, NeoForge, Forge, Fabric, Quilt, LiteLoader, Risugami, Ornithe, Rift, Babric, BtaBabric };
const QStringList nativeLoaders{
    "", "net.neoforged", "net.minecraftforge", "net.fabricmc.fabric-loader", "org.quiltmc.quilt-loader", "com.mumfrey.liteloader"
};

bool isAprilFools(const QString& id)
{
    static const QSet<QString> versions{ "15w14a",      "1.RV-Pre1",   "3D Shareware v1.34", "20w14infinite", "22w13oneblockatatime",
                                         "23w13a_or_b", "24w14potato", "25w14craftmine",     "26w14a" };
    return versions.contains(id) || id.startsWith("2.0-");
}

bool isArchived(const QString& id, const QString& type)
{
    return type == "old_snapshot" || id.startsWith("rd-") || id.startsWith("c0.") || id.startsWith("in-") || id.startsWith("inf-");
}

const QSet<QString> risugamiVersions{ "1.6.2", "1.6.1", "1.5.2", "1.5.1", "1.5",   "1.4.7", "1.4.6",  "1.4.5",  "1.4.4",   "1.4.2",
                                      "1.3.2", "1.3.1", "1.2.5", "1.2.4", "1.2.3", "1.1",   "b1.8.1", "b1.7.3", "b1.5_01", "b1.3_01" };

const QString babricZip = "https://github.com/babric/prism-instance/releases/download/ebff13d/babric-b1.7.3.zip";
const QString btaZip = "https://github.com/Turnip-Labs/bta-fabric-instance-repo/releases/download/v8.0.1/bta_fabric_instance_8.0.1.zip";
}  // namespace

CustomPage::CustomPage(NewInstanceDialog* dialog, QWidget* parent) : QWidget(parent), dialog(dialog), ui(new Ui::CustomPage)
{
    ui->setupUi(this);
    m_compatibleVersions.insert(Ornithe, { QStringLiteral("1.7.2") });
    for (auto* filter : { ui->alphaFilter, ui->betaFilter, ui->snapshotFilter, ui->releaseFilter, ui->experimentsFilter, ui->jokeFilter })
        connect(filter, &QCheckBox::toggled, this, &CustomPage::filterChanged);

    connect(ui->versionList, &VersionSelectWidget::selectedVersionChanged, this, &CustomPage::selectionChanged);
    connect(ui->loaderVersionList, &VersionSelectWidget::selectedVersionChanged, this, &CustomPage::suggestCurrent);
    ui->loaderBtnGroup->setId(ui->noneFilter, NoLoader);
    ui->loaderBtnGroup->setId(ui->neoForgeFilter, NeoForge);
    ui->loaderBtnGroup->setId(ui->forgeFilter, Forge);
    ui->loaderBtnGroup->setId(ui->fabricFilter, Fabric);
    ui->loaderBtnGroup->setId(ui->quiltFilter, Quilt);
    ui->loaderBtnGroup->setId(ui->liteLoaderFilter, LiteLoader);
    ui->loaderBtnGroup->setId(ui->risugamiFilter, Risugami);
    ui->loaderBtnGroup->setId(ui->ornitheFilter, Ornithe);
    ui->loaderBtnGroup->setId(ui->riftFilter, Rift);
    ui->loaderBtnGroup->setId(ui->babricFilter, Babric);
    ui->loaderBtnGroup->setId(ui->btaBabricFilter, BtaBabric);
    ui->loaderInstallLayout->setAlignment(Qt::AlignTop);
    connect(ui->loaderBtnGroup, &QButtonGroup::idToggled, this, [this](int, bool checked) {
        if (checked)
            loaderFilterChanged();
    });
    connect(ui->refreshBtn, &QPushButton::clicked, this, &CustomPage::refresh);
    connect(ui->loaderRefreshBtn, &QPushButton::clicked, this, &CustomPage::loaderRefresh);
    connect(ui->edition, &QComboBox::currentIndexChanged, this, &CustomPage::loaderFilterChanged);

    const auto updateHorizonMode = [this] {
        const auto automatic = ui->horizonAutoInstall->isChecked();
        ui->horizonFiles->setEnabled(!automatic);
        suggestCurrent();
    };
    ui->horizonAutoInstall->setVisible(HorizonSetupTask::isSupported());
    ui->horizonAutoInstall->setChecked(HorizonSetupTask::isSupported());
    connect(ui->horizonAutoInstall, &QCheckBox::toggled, this, updateHorizonMode);
    updateHorizonMode();
    const auto horizon = QStandardPaths::findExecutable("horizon-client");
    ui->horizonExecutable->setText(horizon);
    connect(ui->horizonExecutable, &QLineEdit::textChanged, this, &CustomPage::suggestCurrent);
    connect(ui->browseHorizon, &QPushButton::clicked, this, [this] {
        const auto file = QFileDialog::getOpenFileName(this, tr("Choose the Horizon client"));
        if (!file.isEmpty())
            ui->horizonExecutable->setText(file);
    });
    connect(ui->horizonResources, &QLineEdit::textChanged, this, &CustomPage::suggestCurrent);
    connect(ui->browseHorizonResources, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getExistingDirectory(this, tr("Choose the prepared Horizon resources"), ui->horizonResources->text());
        if (!path.isEmpty())
            ui->horizonResources->setText(path);
    });
    connect(ui->horizonWebsite, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl("https://playhorizon.dev/docs/install")); });
    connect(ui->loaderSource, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(loaderWebsite()); });
    connect(ui->loaderFile, &QPushButton::clicked, this, [this] {
        const auto game = ui->versionList->selectedVersion();
        if (!game)
            return;
        const int loader = ui->loaderBtnGroup->checkedId();
        const auto filters = loader == Rift      ? tr("Prism component (*.json)")
                             : loader == Ornithe ? tr("Prism instance (*.zip)")
                                                 : tr("ModLoader archive (*.zip *.jar)");
        const auto file = QFileDialog::getOpenFileName(this, tr("Choose loader file"), {}, filters);
        if (!file.isEmpty()) {
            m_loaderFile = file;
            m_fileForGameVersion = game->descriptor();
            selectionChanged();
        }
    });
    loaderFilterChanged();
}

CustomPage::~CustomPage()
{
    delete ui;
}

bool CustomPage::shouldDisplay() const
{
    return true;
}

void CustomPage::openedImpl()
{
    if (!initialized) {
        m_gameList = APPLICATION->metadataIndex()->get("net.minecraft").get();
        initialized = true;
        connect(m_gameList, &QAbstractItemModel::modelReset, this, &CustomPage::filterChanged, Qt::QueuedConnection);
        ui->versionList->initialize(m_gameList);
        filterChanged();
    }
    suggestCurrent();
}

void CustomPage::retranslate()
{
    ui->retranslateUi(this);
    selectionChanged();
}

void CustomPage::refresh()
{
    if (m_gameList)
        ui->versionList->loadList(true);
}

void CustomPage::loaderRefresh()
{
    const int loader = ui->loaderBtnGroup->checkedId();
    if (m_loaderList)
        ui->loaderVersionList->loadList(true);
    loadCompatibleVersions(loader, true);
}

void CustomPage::loadCompatibleVersions(int loader, bool refresh)
{
    const QHash<int, QUrl> endpoints{
        { Fabric, QUrl("https://meta.fabricmc.net/v2/versions/game") },
        { Quilt, QUrl("https://meta.quiltmc.org/v3/versions/game") },
        { Ornithe, QUrl("https://meta.ornithemc.net/v3/versions/game") },
    };
    if (!endpoints.contains(loader) || m_pendingCompatibility.contains(loader) ||
        (!refresh && loader != Ornithe && m_compatibleVersions.contains(loader)))
        return;
    m_pendingCompatibility.insert(loader);
    auto* reply = APPLICATION->network()->get(QNetworkRequest(endpoints.value(loader)));
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    connect(reply, &QNetworkReply::finished, this, [this, reply, loader] {
        m_pendingCompatibility.remove(loader);
        if (reply->error() == QNetworkReply::NoError) {
            QSet<QString> supported;
            for (const auto& entry : QJsonDocument::fromJson(reply->readAll()).array()) {
                const auto item = entry.toObject();
                if (loader == Ornithe && item.value("environment").toString() == "server")
                    continue;
                const auto version = item.value("version").toString();
                if (!version.isEmpty())
                    supported.insert(version);
            }
            if (!supported.isEmpty())
                m_compatibleVersions.insert(loader, std::move(supported));
        }
        if (ui->loaderBtnGroup->checkedId() == loader)
            filterChanged();
    });
}

void CustomPage::filterChanged()
{
    if (!m_gameList)
        return;

    const int loader = ui->loaderBtnGroup->checkedId();
    QSet<QString> supported;
    if (m_loaderList) {
        for (int i = 0; i < m_loaderList->rowCount({}); ++i) {
            const auto parent = m_loaderList->index(i, 0).data(BaseVersionList::ParentVersionRole).toString();
            if (!parent.isEmpty())
                supported.insert(parent);
        }
    }
    const auto upstream = m_compatibleVersions.constFind(loader);
    QSet<QString> visible;
    for (int i = 0; i < m_gameList->rowCount({}); ++i) {
        const auto entry = m_gameList->index(i, 0);
        const auto id = entry.data(BaseVersionList::VersionIdRole).toString();
        const auto type = entry.data(BaseVersionList::TypeRole).toString();
        const bool joke = isAprilFools(id);
        if (isArchived(id, type) && !joke)
            continue;
        const bool category = joke                         ? ui->jokeFilter->isChecked()
                              : type == "release"                      ? ui->releaseFilter->isChecked()
                              : type == "snapshot"                     ? ui->snapshotFilter->isChecked()
                              : type == "beta" || type == "old_beta"   ? ui->betaFilter->isChecked()
                              : type == "alpha" || type == "old_alpha" ? ui->alphaFilter->isChecked()
                                                                       : type == "experiment" && ui->experimentsFilter->isChecked();
        if (!category)
            continue;

        const bool compatible =
            loader == NoLoader || ((loader == Forge || loader == NeoForge || loader == LiteLoader) && supported.contains(id)) ||
            ((loader == Fabric || loader == Quilt) &&
             (upstream == m_compatibleVersions.cend() ? type == "release" && Version(id) >= Version("1.14") : upstream->contains(id))) ||
            (loader == Risugami && risugamiVersions.contains(id)) ||
            (loader == Ornithe && upstream != m_compatibleVersions.cend() && upstream->contains(id)) ||
            (loader == Rift && (id == "1.13" || id == "1.13.2")) || ((loader == Babric || loader == BtaBabric) && id == "b1.7.3");
        if (compatible)
            visible.insert(id);
    }
    ui->versionList->setFilter(BaseVersionList::VersionIdRole, [visible](const QString& version) { return visible.contains(version); });
    if (!ui->versionList->selectedVersion() && ui->versionList->view()->model()->rowCount() != 0)
        ui->versionList->view()->setCurrentIndex(ui->versionList->view()->model()->index(0, 0));
    selectionChanged();
}

void CustomPage::loaderFilterChanged()
{
    const int loader = ui->loaderBtnGroup->checkedId();
    auto* list =
        loader > NoLoader && loader < nativeLoaders.size() ? APPLICATION->metadataIndex()->get(nativeLoaders.at(loader)).get() : nullptr;
    if (m_loaderList != list) {
        disconnect(m_loaderReset);
        m_loaderList = list;
        if (list) {
            ui->loaderVersionList->setExactFilter(BaseVersionList::ParentVersionRole, QStringLiteral("no-selected-version"));
            m_loaderReset = connect(list, &QAbstractItemModel::modelReset, this, &CustomPage::filterChanged, Qt::QueuedConnection);
            ui->loaderVersionList->initialize(list);
        }
    }
    loadCompatibleVersions(loader);
    if (sender() == ui->loaderBtnGroup) {
        m_loaderFile.clear();
        m_fileForGameVersion.clear();
        if (loader == Risugami || loader == Babric || loader == BtaBabric)
            ui->betaFilter->setChecked(true);
    }
    ui->javaOptions->setVisible(ui->edition->currentIndex() == 0);
    ui->horizonOptions->setVisible(ui->edition->currentIndex() == 1);
    ui->loaderVersionList->setVisible(loader < Risugami);
    ui->loaderInstallOptions->setVisible(loader >= Risugami);
    ui->loaderRefreshBtn->setEnabled(list || loader == Ornithe);
    ui->loaderFile->setVisible(loader == Risugami || loader == Ornithe || loader == Rift);
    filterChanged();
    selectionChanged();
}

QUrl CustomPage::loaderWebsite() const
{
    const int loader = ui->loaderBtnGroup->checkedId();
    const auto game = ui->versionList->selectedVersion();
    if (loader == Risugami) {
        QUrl url("https://mcarchive.net/mods/modloader");
        if (game) {
            QUrlQuery query;
            query.addQueryItem("gvsn", game->descriptor());
            url.setQuery(query);
        }
        return url;
    }
    if (loader == Ornithe) {
        QUrl url("https://ornithemc.net/ornithe-installer-rs/");
        if (game) {
            QUrlQuery query;
            query.addQueryItem("prism", QString());
            query.addQueryItem("minecraft-version", game->descriptor());
            url.setQuery(query);
        }
        return url;
    }
    if (loader == Rift)
        return QUrl(game && game->descriptor() == "1.13.2" ? "https://github.com/Chocohead/Rift"
                                                           : "https://github.com/DimensionalDevelopment/Rift");
    return QUrl(loader == Babric ? "https://github.com/babric/prism-instance/releases/tag/ebff13d"
                                 : "https://github.com/Turnip-Labs/bta-fabric-instance-repo/releases/tag/v8.0.1");
}

void CustomPage::selectionChanged()
{
    const int loader = ui->loaderBtnGroup->checkedId();
    const auto game = ui->versionList->selectedVersion();
    const auto id = game ? game->descriptor() : QString();
    ui->loaderFile->setEnabled(game != nullptr);
    ui->loaderFile->setText(m_fileForGameVersion == id && !m_loaderFile.isEmpty() ? QFileInfo(m_loaderFile).fileName()
                                                                                  : tr("Choose loader file…"));
    if (m_loaderList) {
        const bool generic = loader == Fabric || loader == Quilt;
        ui->loaderVersionList->setExactFilter(BaseVersionList::ParentVersionRole, id.isEmpty() ? "no-selected-version" : generic ? "" : id);
        if (!ui->loaderVersionList->selectedVersion())
            ui->loaderVersionList->selectRecommended();
        ui->loaderVersionList->setEmptyString(id.isEmpty() ? tr("No Minecraft version is selected.")
                                                           : tr("No versions are currently available for Minecraft %1").arg(id));
    } else if (loader == NoLoader) {
        ui->loaderVersionList->setExactFilter(BaseVersionList::ParentVersionRole, QStringLiteral("no-selected-version"));
        ui->loaderVersionList->setEmptyString(tr("No mod loader is selected."));
        ui->loaderVersionList->setEmptyMode(VersionListView::String);
    }
    if (loader == Risugami && !LegacyLoaderInstall::risugamiDigests.contains(id))
        ui->loaderHelp->setText(tr("Choose the ModLoader ZIP for the selected version."));
    else if (loader == Risugami || loader == Ornithe || loader == Rift)
        ui->loaderHelp->setText(tr("The loader downloads automatically. You can also choose a local file."));
    else if (loader == Babric || loader == BtaBabric)
        ui->loaderHelp->setText(loader == Babric ? tr("Imports the Babric project’s Beta 1.7.3 instance.")
                                                 : tr("Imports Better than Adventure! 8.0.1 with Babric."));
    suggestCurrent();
}

void CustomPage::suggestCurrent()
{
    if (!isOpened)
        return;
    dialog->setSuggestedPack();
    if (ui->edition->currentIndex() == 1) {
        if (ui->horizonAutoInstall->isChecked()) {
            auto* task = new VanillaCreationTask(QString(), QString());
            task->setAutomaticHorizon();
            dialog->setSuggestedPack(tr("Horizon (Rust)"), task);
            dialog->setSuggestedIcon("default");
            return;
        }
        const QFileInfo executable(ui->horizonExecutable->text().trimmed());
        const QFileInfo resources(ui->horizonResources->text().trimmed());
        if (executable.isFile() && executable.isExecutable() && resources.isDir()) {
            dialog->setSuggestedPack(tr("Horizon (Rust)"), new VanillaCreationTask(executable.absoluteFilePath(), resources.absoluteFilePath()));
            dialog->setSuggestedIcon("default");
        }
        return;
    }

    const auto game = ui->versionList->selectedVersion();
    if (!game)
        return;
    const auto version = game->descriptor();
    const int loader = ui->loaderBtnGroup->checkedId();
    InstanceTask* task = nullptr;
    if (loader == NoLoader) {
        task = new VanillaCreationTask(game);
    } else if (loader == Babric || loader == BtaBabric) {
        task = new InstanceImportTask(QUrl(loader == Babric ? babricZip : btaZip), false, this);
    } else if (loader == Risugami || loader == Rift || loader == Ornithe) {
        const bool local = m_fileForGameVersion == version && QFileInfo::exists(m_loaderFile);
        using AutomaticLoader = VanillaCreationTask::AutomaticLoader;
        if (local && loader == Ornithe) {
            task = new InstanceImportTask(QUrl::fromLocalFile(m_loaderFile), false, this);
        } else if (!local && loader == Rift && version == "1.13") {
            task = new InstanceImportTask(QUrl("https://media.forgecdn.net/files/2610/746/rift-1.0.4-66.zip"), false, this);
        } else {
            if (!local && loader == Risugami && !LegacyLoaderInstall::risugamiDigests.contains(version))
                return;
            auto* vanilla = new VanillaCreationTask(game);
            if (local)
                vanilla->setLocalFile(m_loaderFile, loader == Rift ? VanillaCreationTask::LocalFile::Component
                                                                 : VanillaCreationTask::LocalFile::JarMod);
            else
                vanilla->setAutomaticLoader(loader == Risugami ? AutomaticLoader::Risugami
                                            : loader == Rift   ? AutomaticLoader::Rift
                                                               : AutomaticLoader::Ornithe);
            task = vanilla;
        }
    } else if (const auto selectedLoader = ui->loaderVersionList->selectedVersion()) {
        task = new VanillaCreationTask(game, nativeLoaders.at(loader), selectedLoader);
    }
    if (task) {
        const auto name = loader == BtaBabric ? QStringLiteral("Better than Adventure! 8.0.1") : version;
        dialog->setSuggestedPack(name, task);
        dialog->setSuggestedIcon("default");
    }
}
