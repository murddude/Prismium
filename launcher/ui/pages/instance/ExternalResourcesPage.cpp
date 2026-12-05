// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023 Trial97 <alexandru.tripon97@gmail.com>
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

#include "ExternalResourcesPage.h"
#include "ui/MultiDecorationItemDelegate.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui_ExternalResourcesPage.h"

#include "DesktopServices.h"
#include "ResourceDownloadTask.h"
#include "Version.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "ui/GuiUtil.h"
#include "ui/MainWindow.h"
#include "ui/widgets/DownloadMenu.h"

#include <QComboBox>
#include <QFile>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QStyledItemDelegate>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <algorithm>

ExternalResourcesPage::ExternalResourcesPage(MinecraftInstance* instance, ResourceFolderModel* model, QWidget* parent)
    : QMainWindow(parent)
    , m_instance(instance)
    , m_ui(new Ui::ExternalResourcesPage)
    , m_model(model)
    , m_filterModel(new ResourceFolderModel::ProxyModel(this))
{
    m_ui->setupUi(this);

    m_ui->actionsToolbar->insertSpacer(m_ui->actionViewFolder);

    m_filterModel->setDynamicSortFilter(true);
    m_filterModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_filterModel->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_filterModel->setSourceModel(m_model);
    m_filterModel->setFilterKeyColumn(-1);
    m_ui->treeView->setModel(m_filterModel);

    m_ui->treeView->setItemDelegate(new MultiDecorationItemDelegate(this));
    // must come after setModel
    const auto& resizeModes = m_model->columnResizeModes();
    for (int i = 0; i < resizeModes.count(); ++i) {
        m_ui->treeView->header()->setSectionResizeMode(i, resizeModes[i]);
    }

    m_ui->treeView->installEventFilter(this);
    m_ui->treeView->sortByColumn(1, Qt::AscendingOrder);
    m_ui->treeView->setContextMenuPolicy(Qt::CustomContextMenu);

    // The default function names by Qt are pretty ugly, so let's just connect the actions manually,
    // to make it easier to read :)
    connect(m_ui->actionAddItem, &QAction::triggered, this, &ExternalResourcesPage::addItem);
    connect(m_ui->actionRemoveItem, &QAction::triggered, this, &ExternalResourcesPage::removeItem);
    connect(m_ui->actionEnableItem, &QAction::triggered, this, &ExternalResourcesPage::enableItem);
    connect(m_ui->actionDisableItem, &QAction::triggered, this, &ExternalResourcesPage::disableItem);
    connect(m_ui->actionViewHomepage, &QAction::triggered, this, &ExternalResourcesPage::viewHomepage);
    connect(m_ui->actionViewConfigs, &QAction::triggered, this, &ExternalResourcesPage::viewConfigs);
    connect(m_ui->actionViewFolder, &QAction::triggered, this, &ExternalResourcesPage::viewFolder);

    connect(m_ui->treeView, &QWidget::customContextMenuRequested, this, &ExternalResourcesPage::showContextMenu);
    connect(m_ui->treeView, &QAbstractItemView::activated, this, &ExternalResourcesPage::itemActivated);

    connect(m_ui->actionLockUpdates, &QAction::triggered, this, &ExternalResourcesPage::lockUpdates);
    connect(m_ui->actionUnlockUpdates, &QAction::triggered, this, &ExternalResourcesPage::unlockUpdates);

    auto* selectionModel = m_ui->treeView->selectionModel();

    connect(selectionModel, &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current, const QModelIndex& previous) {
        if (!current.isValid()) {
            m_ui->frame->clear();
            return;
        }

        updateFrame(current, previous);
    });

    auto updateExtra = [this]() {
        if (updateExtraInfo) {
            updateExtraInfo(id(), extraHeaderInfoString());
        }
    };

    connect(selectionModel, &QItemSelectionModel::selectionChanged, this, updateExtra);
    connect(model, &ResourceFolderModel::updateFinished, this, updateExtra);
    connect(model, &ResourceFolderModel::parseFinished, this, updateExtra);

    connect(selectionModel, &QItemSelectionModel::selectionChanged, this, [this] { updateActions(); });
    connect(m_model, &ResourceFolderModel::rowsInserted, this, [this] { updateActions(); });
    connect(m_model, &ResourceFolderModel::rowsRemoved, this, [this] { updateActions(); });
    connect(m_model, &ResourceFolderModel::dataChanged, this, [this] { updateActions(); });
    connect(m_model, &ResourceFolderModel::sizeHintChanged, m_ui->treeView->itemDelegate(),
            [this] { m_ui->treeView->itemDelegate()->sizeHintChanged(QModelIndex()); });

    auto* viewHeader = m_ui->treeView->header();
    viewHeader->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(viewHeader, &QHeaderView::customContextMenuRequested, this, &ExternalResourcesPage::showHeaderContextMenu);

    // always use the smallest possible size to avoid wasted space
    m_ui->treeView->header()->resizeSection(0, 0);

    m_model->loadColumns(m_ui->treeView);
    connect(m_ui->treeView->header(), &QHeaderView::sectionResized, this, [this] { m_model->saveColumns(m_ui->treeView); });
    connect(m_ui->filterEdit, &QLineEdit::textChanged, this, &ExternalResourcesPage::filterTextChanged);
    updateActions();
}

ExternalResourcesPage::~ExternalResourcesPage()
{
    delete m_ui;
}

QMenu* ExternalResourcesPage::createPopupMenu()
{
    QMenu* filteredMenu = QMainWindow::createPopupMenu();
    filteredMenu->removeAction(m_ui->actionsToolbar->toggleViewAction());
    return filteredMenu;
}

void ExternalResourcesPage::showContextMenu(const QPoint& pos)
{
    auto menu = m_ui->actionsToolbar->createContextMenu(this, tr("Context menu"));
    if (m_assignGroup && m_assignGroup->isEnabled()) {
        menu->addSeparator();
        menu->addAction(m_assignGroup->text(), this, &ExternalResourcesPage::assignGroup);
    }
    menu->exec(m_ui->treeView->mapToGlobal(pos));
    delete menu;
}

void ExternalResourcesPage::showHeaderContextMenu(const QPoint& pos)
{
    auto menu = m_model->createHeaderContextMenu(m_ui->treeView);
    if (m_assignGroup && m_assignGroup->isEnabled()) {
        menu->addSeparator();
        menu->addAction(m_assignGroup->text(), this, &ExternalResourcesPage::assignGroup);
    }
    menu->exec(m_ui->treeView->mapToGlobal(pos));
    menu->deleteLater();
}

void ExternalResourcesPage::openedImpl()
{
    if (!m_groupFilter && (id() == "mods" || id() == "resourcepacks" || id() == "shaderpacks"))
        setupGroups();

    m_model->startWatching();
}

void ExternalResourcesPage::closedImpl()
{
    m_model->stopWatching();
}

void ExternalResourcesPage::retranslate()
{
    m_ui->retranslateUi(this);
    if (m_groupFilter) {
        m_groupFilter->setAccessibleName(tr("Group filter"));
        m_assignGroup->setText(tr("Assign Group…"));
        m_deleteGroup->setText(tr("Delete Group…"));
        refreshGroupFilter();
    }
}

namespace {
QString groupResourceKey(const Resource& resource)
{
    auto fileName = resource.internalId();
    if (fileName.endsWith(".disabled"))
        fileName.chop(9);
    return fileName;
}
}  // namespace

QString ExternalResourcesPage::groupsPath() const
{
    return QDir(m_instance->instanceRoot()).filePath(QStringLiteral("%1-groups.json").arg(id()));
}

void ExternalResourcesPage::setupGroups()
{
    QFile file(groupsPath());
    if (file.open(QIODevice::ReadOnly))
        m_groups = QJsonDocument::fromJson(file.readAll()).object();

    m_groupFilter = new QComboBox(this);
    m_groupFilter->setAccessibleName(tr("Group filter"));
    m_ui->gridLayout->addWidget(m_groupFilter, 0, 1);

    m_assignGroup = new QPushButton(tr("Assign Group…"), this);
    m_assignGroup->setEnabled(m_ui->treeView->selectionModel()->hasSelection());
    m_deleteGroup = new QPushButton(tr("Delete Group…"), this);
    m_deleteGroup->setObjectName("deleteResourceGroup");
    auto* groupActions = new QHBoxLayout;
    groupActions->addWidget(m_assignGroup);
    groupActions->addWidget(m_deleteGroup);
    m_ui->gridLayout->addLayout(groupActions, 0, 2);

    refreshGroupFilter();
    auto* proxy = static_cast<ResourceFolderModel::ProxyModel*>(m_filterModel);
    proxy->setResourceFilter([this](const Resource& resource) {
        return m_groupFilter->currentIndex() <= 0 ||
               m_groups.value(groupResourceKey(resource)).toString() == m_groupFilter->currentData().toString();
    });
    connect(m_groupFilter, &QComboBox::currentIndexChanged, proxy, &QSortFilterProxyModel::invalidate);
    connect(m_groupFilter, &QComboBox::currentIndexChanged, this, [this](int index) { m_deleteGroup->setEnabled(index >= 2); });
    connect(m_assignGroup, &QPushButton::clicked, this, &ExternalResourcesPage::assignGroup);
    connect(m_deleteGroup, &QPushButton::clicked, this, &ExternalResourcesPage::deleteGroup);
}

void ExternalResourcesPage::refreshGroupFilter()
{
    const int previousIndex = m_groupFilter->currentIndex();
    const auto previousGroup = m_groupFilter->currentData();
    QStringList groups;
    for (const auto& group : m_groups) {
        const auto name = group.toString();
        if (!name.isEmpty() && !groups.contains(name))
            groups.append(name);
    }
    std::sort(groups.begin(), groups.end(), [](const QString& a, const QString& b) { return a.localeAwareCompare(b) < 0; });

    const QSignalBlocker blocker(m_groupFilter);
    m_groupFilter->clear();
    m_groupFilter->addItem(tr("All"));
    m_groupFilter->addItem(tr("Ungrouped"), QString());
    for (const auto& group : groups)
        m_groupFilter->addItem(group, group);

    const int newIndex = previousIndex > 0 ? m_groupFilter->findData(previousGroup) : 0;
    m_groupFilter->setCurrentIndex(qMax(0, newIndex));
    m_deleteGroup->setEnabled(m_groupFilter->currentIndex() >= 2);
    m_filterModel->invalidate();
}

void ExternalResourcesPage::assignGroup()
{
    QStringList resources;
    for (const auto& row : m_ui->treeView->selectionModel()->selectedRows())
        resources.append(groupResourceKey(m_model->at(m_filterModel->mapToSource(row).row())));
    if (resources.isEmpty())
        return;

    QStringList groups{ QString() };
    for (int i = 2; i < m_groupFilter->count(); ++i)
        groups.append(m_groupFilter->itemData(i).toString());

    const auto currentGroup = m_groups.value(resources.first()).toString();
    const bool sameGroup = std::all_of(resources.cbegin(), resources.cend(), [this, &currentGroup](const QString& resource) {
        return m_groups.value(resource).toString() == currentGroup;
    });
    bool accepted = false;
    const auto group = QInputDialog::getItem(this, tr("Assign Group"),
                                             tr("Choose or type a group name. Leave blank to remove the selection from its group."), groups,
                                             sameGroup ? qMax(0, int(groups.indexOf(currentGroup))) : 0, true, &accepted)
                           .trimmed();
    if (!accepted)
        return;

    updateGroups(tr("Assign Group"), [&](QJsonObject& updated) {
        for (const auto& resource : resources) {
            if (group.isEmpty())
                updated.remove(resource);
            else
                updated.insert(resource, group);
        }
    });
}

void ExternalResourcesPage::deleteGroup()
{
    const auto group = m_groupFilter->currentData().toString();
    if (group.isEmpty())
        return;

    const auto title = tr("Delete Group");
    QMessageBox confirm(QMessageBox::Question, title,
                        tr("Delete the group “%1”? Its files will move to Ungrouped.").arg(group),
                        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::Cancel);
    if (confirm.exec() != QMessageBox::Yes)
        return;

    updateGroups(title, [&](QJsonObject& updated) {
        for (auto it = updated.begin(); it != updated.end();) {
            if (it.value().toString() == group)
                it = updated.erase(it);
            else
                ++it;
        }
    });
}

void ExternalResourcesPage::updateGroups(const QString& title, const std::function<void(QJsonObject&)>& edit)
{
    // Read the latest assignments before saving, in case another page edited them.
    const auto path = groupsPath();
    QFile existing(path);
    QJsonObject updated;
    if (existing.exists()) {
        QJsonDocument document;
        if (existing.open(QIODevice::ReadOnly)) {
            document = QJsonDocument::fromJson(existing.readAll());
            existing.close();
        }
        if (!document.isObject()) {
            QMessageBox::warning(this, title, tr("Could not read the existing groups for this instance."));
            return;
        }
        updated = document.object();
    }
    edit(updated);

    QSaveFile file(path);
    const auto encodedGroups = QJsonDocument(updated).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(encodedGroups) != encodedGroups.size() || !file.commit()) {
        QMessageBox::warning(this, title, tr("Could not save groups for this instance."));
        return;
    }

    m_groups = updated;
    refreshGroupFilter();
}

void ExternalResourcesPage::itemActivated(const QModelIndex& /*unused*/)
{
    if (downloadInProgress())
        return;

    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection());
    m_model->setResourceEnabled(selection.indexes(), EnableAction::TOGGLE);
}

void ExternalResourcesPage::filterTextChanged(const QString& newContents)
{
    m_viewFilter = newContents;
    m_filterModel->setFilterRegularExpression(m_viewFilter);
}

bool ExternalResourcesPage::shouldDisplay() const
{
    return true;
}

bool ExternalResourcesPage::listFilter(QKeyEvent* keyEvent)
{
    switch (keyEvent->key()) {
        case Qt::Key_Delete:
            removeItem();
            return true;
        case Qt::Key_Plus:
            addItem();
            return true;
        default:
            break;
    }
    return QWidget::eventFilter(m_ui->treeView, keyEvent);
}

bool ExternalResourcesPage::event(QEvent* ev)
{
    if (ev->type() == QEvent::StyleChange) {
        // NOTE: style can change minimum size
        m_ui->treeView->header()->resizeSection(0, 0);
    }
    return true;
}

bool ExternalResourcesPage::eventFilter(QObject* obj, QEvent* ev)
{
    if (ev->type() != QEvent::KeyPress) {
        return QWidget::eventFilter(obj, ev);
    }

    auto* keyEvent = static_cast<QKeyEvent*>(ev);
    if (obj == m_ui->treeView) {
        return listFilter(keyEvent);
    }

    return QWidget::eventFilter(obj, ev);
}

bool ExternalResourcesPage::downloadInProgress() const
{
    return DownloadMenu::isBusy(m_instance);
}

namespace {
bool startResourceDownloads(DownloadMenu* menu, ResourceFolderModel* model, const QList<Task::Ptr>& tasks, const QString& title)
{
    auto* instance = model->instance();
    if (tasks.isEmpty() || DownloadMenu::isBusy(instance))
        return false;

    auto* batch = new ConcurrentTask(title, qMax(1, APPLICATION->settings()->get("NumberOfConcurrentDownloads").toInt()));
    QList<shared_qobject_ptr<ResourceDownloadTask>> resources;
    for (const auto& task : tasks) {
        batch->addTask(task);
        if (auto resource = task.dynamicCast<ResourceDownloadTask>())
            resources.append(resource);
    }

    DownloadMenu::Retry retry;
    if (resources.size() == tasks.size()) {
        retry = [menu, model = QPointer<ResourceFolderModel>(model), resources, title] {
            if (!model || model->instance()->isRunning() || DownloadMenu::isBusy(model->instance()))
                return false;

            QList<Task::Ptr> pending;
            for (const auto& resource : resources) {
                if (!resource->wasSuccessful())
                    pending.append(resource->retryCopy());
            }
            return startResourceDownloads(menu, model, pending, title);
        };
    }

    QObject::connect(batch, &Task::finished, model, &ResourceFolderModel::update);
    menu->start(batch, ExternalResourcesPage::tr("%1 — %2").arg(title, instance->name()), instance, nullptr, std::move(retry));
    return true;
}
}  // namespace

void ExternalResourcesPage::queueDownloads(const QList<Task::Ptr>& tasks, const QString& title)
{
    startResourceDownloads(APPLICATION->showMainWindow()->downloads(), m_model, tasks, title);
}

void ExternalResourcesPage::addItem()
{
    if (downloadInProgress())
        return;

    auto list = GuiUtil::browseForFiles(
        helpPage(), tr("Select %1", "Select whatever type of files the page contains. Example: 'Loader Mods'").arg(displayName()),
        m_fileSelectionFilter.arg(displayName()), APPLICATION->settings()->get("CentralModsDir").toString(), this->parentWidget());

    if (!list.isEmpty()) {
        for (const auto& filename : list) {
            m_model->installResource(filename);
        }
    }
}

void ExternalResourcesPage::removeItem()
{
    if (downloadInProgress())
        return;

    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection());

    int count = 0;
    bool folder = false;
    for (auto& i : selection.indexes()) {
        if (i.column() == 0) {
            count++;

            // if a folder is selected, show the confirmation dialog
            if (m_model->at(i.row()).fileinfo().isDir()) {
                folder = true;
            }
        }
    }

    QString text;
    bool multiple = count > 1;

    if (multiple) {
        text =
            tr("You are about to remove %n items.\n"
               "This may be permanent and they will be gone from the folder.\n\n"
               "Are you sure?",
               "", count);
    } else if (folder) {
        text = tr("You are about to remove the folder \"%1\".\n"
                  "This may be permanent and it will be gone from the parent folder.\n\n"
                  "Are you sure?")
                   .arg(m_model->at(selection.indexes().at(0).row()).fileinfo().fileName());
    }

    if (!text.isEmpty()) {
        auto response = CustomMessageBox::selectable(this, tr("Confirm Removal"), text, QMessageBox::Warning,
                                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                            ->exec();

        if (response != QMessageBox::Yes) {
            return;
        }
    }

    removeItems(selection);
}

void ExternalResourcesPage::removeItems(const QItemSelection& selection)
{
    if (m_instance != nullptr && m_instance->isRunning()) {
        auto response = CustomMessageBox::selectable(this, tr("Confirm Delete"),
                                                     tr("If you remove this resource while the game is running it may crash your game.\n"
                                                        "Are you sure you want to do this?"),
                                                     QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                            ->exec();

        if (response != QMessageBox::Yes) {
            return;
        }
    }
    m_model->deleteResources(selection.indexes());
}

void ExternalResourcesPage::enableItem()
{
    if (downloadInProgress())
        return;

    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection());
    m_model->setResourceEnabled(selection.indexes(), EnableAction::ENABLE);
}

void ExternalResourcesPage::disableItem()
{
    if (downloadInProgress())
        return;

    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection());
    m_model->setResourceEnabled(selection.indexes(), EnableAction::DISABLE);
}

void ExternalResourcesPage::viewHomepage()
{
    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection()).indexes();
    for (auto* resource : m_model->selectedResources(selection)) {
        auto url = resource->homepage();
        if (!url.isEmpty()) {
            DesktopServices::openUrl(url);
        }
    }
}

void ExternalResourcesPage::viewConfigs()
{
    DesktopServices::openPath(m_instance->instanceConfigFolder(), true);
}

void ExternalResourcesPage::viewFolder()
{
    DesktopServices::openPath(m_model->dir().absolutePath(), true);
}

void ExternalResourcesPage::updateActions()
{
    const bool hasSelection = m_ui->treeView->selectionModel()->hasSelection();
    if (m_assignGroup)
        m_assignGroup->setEnabled(hasSelection);
    const QModelIndexList selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection()).indexes();
    const QList<Resource*> selectedResources = m_model->selectedResources(selection);
    const bool hasUpdatesUnlocked = hasSelection && std::ranges::any_of(selectedResources, [](Resource* resource) {
                                        return resource->metadata() && !resource->lockUpdate();
                                    });
    const bool hasUpdatesLocked = hasSelection && std::ranges::any_of(selectedResources, [](Resource* resource) {
                                      return resource->metadata() && resource->lockUpdate();
                                  });
    const bool allSelectedUpdatesLocked =
        hasSelection && std::ranges::all_of(selectedResources, [](Resource* resource) { return resource->lockUpdate(); });

    m_ui->actionUpdateItem->setEnabled(!m_model->empty() && !allSelectedUpdatesLocked);
    m_ui->actionResetItemMetadata->setEnabled(hasSelection);

    m_ui->actionChangeVersion->setEnabled(selectedResources.size() == 1 && selectedResources[0]->metadata() != nullptr);

    m_ui->actionRemoveItem->setEnabled(hasSelection);
    m_ui->actionEnableItem->setEnabled(hasSelection);
    m_ui->actionDisableItem->setEnabled(hasSelection);

    m_ui->actionViewHomepage->setEnabled(hasSelection && std::any_of(selectedResources.begin(), selectedResources.end(),
                                                                     [](Resource* resource) { return !resource->homepage().isEmpty(); }));

    m_ui->actionLockUpdates->setEnabled(hasUpdatesUnlocked);
    m_ui->actionUnlockUpdates->setEnabled(hasUpdatesLocked);
    m_ui->actionExportMetadata->setEnabled(!m_model->empty());
}

void ExternalResourcesPage::updateFrame(const QModelIndex& current, [[maybe_unused]] const QModelIndex& previous)
{
    auto sourceCurrent = m_filterModel->mapToSource(current);
    int row = sourceCurrent.row();
    const Resource& resource = m_model->at(row);
    m_ui->frame->updateWithResource(resource);
}

QString ExternalResourcesPage::extraHeaderInfoString()
{
    auto all = m_model->allResources();
    auto enabledCount = std::ranges::count_if(all, [](Resource* res) { return res->enabled(); });
    auto installedCount = m_model->size();

    if (m_ui && m_ui->treeView && m_ui->treeView->selectionModel()) {
        auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection()).indexes();
        if (auto count = std::count_if(selection.cbegin(), selection.cend(), [](auto v) { return v.column() == 0; }); count != 0) {
            return tr(" (%1 installed, %2 enabled, %3 selected)").arg(installedCount).arg(enabledCount).arg(count);
        }
    }

    if (enabledCount != 0) {
        return tr(" (%1 installed, %2 enabled)").arg(installedCount).arg(enabledCount);
    }

    return tr(" (%1 installed)").arg(installedCount);
}

void ExternalResourcesPage::lockUpdates()
{
    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection());
    m_model->setUpdateLock(selection.indexes(), EnableAction::ENABLE);
    updateActions();
}

void ExternalResourcesPage::unlockUpdates()
{
    auto selection = m_filterModel->mapSelectionToSource(m_ui->treeView->selectionModel()->selection());
    m_model->setUpdateLock(selection.indexes(), EnableAction::DISABLE);
    updateActions();
}
