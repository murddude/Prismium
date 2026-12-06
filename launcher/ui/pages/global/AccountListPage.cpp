// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#include "AccountListPage.h"
#include "ui/dialogs/skins/SkinManageDialog.h"
#include "ui_AccountListPage.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QItemSelectionModel>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QUuid>
#include <QtEndian>

#include <QDebug>

#include "ui/dialogs/ChooseOfflineNameDialog.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ElyByLoginDialog.h"
#include "ui/dialogs/MSALoginDialog.h"

#include "Application.h"

namespace {
QColor locatorBrightness(QColor rgb)
{
    constexpr float brightness = 0.9f;
    const auto toChannel = [](float channel) { return static_cast<int>(std::lround(channel * 255.0f)); };
    const int red = rgb.red();
    const int green = rgb.green();
    const int blue = rgb.blue();
    const int peak = std::max({red, green, blue});
    const int minimum = std::min({red, green, blue});
    if (peak == minimum) {
        const auto gray = toChannel(brightness);
        return QColor(gray, gray, gray);
    }

    const float range = static_cast<float>(peak - minimum);
    const float saturation = range / static_cast<float>(peak);
    const float redDistance = static_cast<float>(peak - red) / range;
    const float greenDistance = static_cast<float>(peak - green) / range;
    const float blueDistance = static_cast<float>(peak - blue) / range;
    float hue;
    if (red == peak)
        hue = blueDistance - greenDistance;
    else if (green == peak)
        hue = 2.0f + redDistance - blueDistance;
    else
        hue = 4.0f + greenDistance - redDistance;
    hue /= 6.0f;
    if (hue < 0.0f)
        hue += 1.0f;

    const float sector = hue * 6.0f;
    const int index = static_cast<int>(sector);
    const float fraction = sector - static_cast<float>(index);
    const int high = toChannel(brightness);
    const int low = toChannel(brightness * (1.0f - saturation));
    const int descending = toChannel(brightness * (1.0f - saturation * fraction));
    const int ascending = toChannel(brightness * (1.0f - saturation * (1.0f - fraction)));
    const std::array colors{QColor(high, ascending, low), QColor(descending, high, low), QColor(low, high, ascending),
                            QColor(low, descending, high), QColor(ascending, low, high), QColor(high, low, descending)};
    return colors[index % 6];
}

QColor defaultLocatorColor(const QUuid& uuid)
{
    const auto bytes = uuid.toRfc4122();
    const auto* data = bytes.constData();
    // Minecraft uses Java's UUID.hashCode() as RGB and sets HSV brightness to 90%.
    const auto hash = qFromBigEndian<quint32>(data) ^ qFromBigEndian<quint32>(data + 4) ^ qFromBigEndian<quint32>(data + 8) ^
                      qFromBigEndian<quint32>(data + 12);
    return locatorBrightness(QColor::fromRgb(hash & 0xffffffu));
}
}  // namespace

AccountListPage::AccountListPage(QWidget* parent) : QMainWindow(parent), ui(new Ui::AccountListPage)
{
    ui->setupUi(this);
    connect(ui->copyUuidButton, &QToolButton::clicked, this, [this] { QApplication::clipboard()->setText(ui->profileUuid->text()); });
    connect(ui->copyLocatorColorButton, &QToolButton::clicked, this, [this] { QApplication::clipboard()->setText(ui->locatorColor->text()); });
    ui->listView->setEmptyString(
        tr("Welcome!\n"
           "Select a sign-in option to add your account."));
    ui->listView->setEmptyMode(VersionListView::String);
    ui->listView->setContextMenuPolicy(Qt::CustomContextMenu);

    m_accounts = APPLICATION->accounts();

    ui->listView->setModel(m_accounts);
    ui->listView->header()->setSectionResizeMode(AccountList::VListColumns::ProfileNameColumn, QHeaderView::Stretch);
    ui->listView->header()->setSectionResizeMode(AccountList::VListColumns::TypeColumn, QHeaderView::ResizeToContents);
    ui->listView->header()->setSectionResizeMode(AccountList::VListColumns::StatusColumn, QHeaderView::ResizeToContents);
    ui->listView->setSelectionMode(QAbstractItemView::SingleSelection);

    // Expand the account column

    QItemSelectionModel* selectionModel = ui->listView->selectionModel();

    connect(selectionModel, &QItemSelectionModel::selectionChanged, this,
            [this]([[maybe_unused]] const QItemSelection& sel, [[maybe_unused]] const QItemSelection& dsel) { updateButtonStates(); });
    connect(ui->listView, &VersionListView::customContextMenuRequested, this, &AccountListPage::ShowContextMenu);
    connect(ui->listView, &VersionListView::activated, this,
            [this](const QModelIndex& index) { m_accounts->setDefaultAccount(m_accounts->at(index.row())); });

    connect(m_accounts, &AccountList::listChanged, this, &AccountListPage::listChanged);
    connect(m_accounts, &AccountList::listActivityChanged, this, &AccountListPage::listChanged);
    connect(m_accounts, &AccountList::defaultAccountChanged, this, &AccountListPage::listChanged);

    updateButtonStates();

    // Xbox authentication won't work without a client identifier, so disable the button if it is missing
    if (~APPLICATION->capabilities() & Application::SupportsMSA) {
        ui->actionAddMicrosoft->setVisible(false);
        ui->actionAddMicrosoft->setToolTip(tr("No Microsoft Authentication client ID was set."));
    }
}

AccountListPage::~AccountListPage()
{
    delete ui;
}

void AccountListPage::retranslate()
{
    ui->retranslateUi(this);
}

void AccountListPage::ShowContextMenu(const QPoint& pos)
{
    auto menu = ui->toolBar->createContextMenu(this, tr("Context menu"));
    menu->exec(ui->listView->mapToGlobal(pos));
    delete menu;
}

void AccountListPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange) {
        ui->retranslateUi(this);
    }
    QMainWindow::changeEvent(event);
}

QMenu* AccountListPage::createPopupMenu()
{
    QMenu* filteredMenu = QMainWindow::createPopupMenu();
    filteredMenu->removeAction(ui->toolBar->toggleViewAction());
    return filteredMenu;
}

void AccountListPage::listChanged()
{
    updateButtonStates();
}

void AccountListPage::on_actionAddMicrosoft_triggered()
{
    auto account = MSALoginDialog::newAccount(this);
    if (account) {
        m_accounts->addAccount(account);
        if (m_accounts->count() == 1) {
            m_accounts->setDefaultAccount(account);
        }
    }
}

void AccountListPage::on_actionAddOffline_triggered()
{
    ChooseOfflineNameDialog dialog(tr("Please enter your desired username to add your offline account."), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    if (const MinecraftAccountPtr account = MinecraftAccount::createOffline(dialog.getUsername())) {
        account->login()->start();  // The task will complete here.
        m_accounts->addAccount(account);
        if (m_accounts->count() == 1) {
            m_accounts->setDefaultAccount(account);
        }
    }
}

void AccountListPage::on_actionAddCustom_triggered()
{
    if (auto account = ElyByLoginDialog::newAccount(this, {}, true)) {
        m_accounts->addAccount(account);
        if (m_accounts->count() == 1)
            m_accounts->setDefaultAccount(account);
    }
}

void AccountListPage::on_actionAddElyBy_triggered()
{
    if (auto account = ElyByLoginDialog::newAccount(this)) {
        m_accounts->addAccount(account);
        if (m_accounts->count() == 1)
            m_accounts->setDefaultAccount(account);
    }
}

void AccountListPage::on_actionRemove_triggered()
{
    auto response = CustomMessageBox::selectable(this, tr("Remove account?"), tr("Do you really want to delete this account?"),
                                                 QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                        ->exec();
    if (response != QMessageBox::Yes) {
        return;
    }
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    if (selection.size() > 0) {
        QModelIndex selected = selection.first();
        m_accounts->removeAccount(selected);
    }
}

void AccountListPage::on_actionRefresh_triggered()
{
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    if (selection.size() > 0) {
        QModelIndex selected = selection.first();
        MinecraftAccountPtr account = selected.data(AccountList::PointerRole).value<MinecraftAccountPtr>();
        m_accounts->requestRefresh(account->internalId());
    }
}

void AccountListPage::on_actionSetDefault_triggered()
{
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    if (selection.size() > 0) {
        QModelIndex selected = selection.first();
        MinecraftAccountPtr account = selected.data(AccountList::PointerRole).value<MinecraftAccountPtr>();
        m_accounts->setDefaultAccount(account);
    }
}

void AccountListPage::on_actionNoDefault_triggered()
{
    m_accounts->setDefaultAccount(nullptr);
}

void AccountListPage::updateButtonStates()
{
    // If there is no selection, disable buttons that require something selected.
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    bool hasSelection = !selection.empty();
    bool accountIsReady = false;
    bool accountIsOnline = false;
    bool accountIsMicrosoft = false;
    bool accountCanMoveUp = false;
    bool accountCanMoveDown = false;
    ui->accountDetails->setVisible(hasSelection);
    if (hasSelection) {
        QModelIndex selected = selection.first();
        MinecraftAccountPtr account = selected.data(AccountList::PointerRole).value<MinecraftAccountPtr>();
        accountIsReady = !account->isActive();
        accountIsOnline = account->accountType() != AccountType::Offline;
        accountIsMicrosoft = account->accountType() == AccountType::MSA;

        auto profileId = account->profileId();
        profileId.remove(u'-');
        static const QRegularExpression uuidPattern(QStringLiteral("^[a-fA-F0-9]{32}$"));
        const auto uuid = uuidPattern.match(profileId).hasMatch() ? QUuid::fromRfc4122(QByteArray::fromHex(profileId.toLatin1())) : QUuid{};
        const bool hasUuid = !uuid.isNull();
        const auto unavailable = QStringLiteral("—");
        const auto color = hasUuid ? defaultLocatorColor(uuid).name().toUpper() : unavailable;
        ui->profileUuid->setText(hasUuid ? uuid.toString(QUuid::WithoutBraces) : unavailable);
        ui->locatorColor->setText(color);
        ui->copyUuidButton->setEnabled(hasUuid);
        ui->copyLocatorColorButton->setEnabled(hasUuid);
        ui->locatorColorSwatch->setVisible(hasUuid);
        if (hasUuid)
            ui->locatorColorSwatch->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 7px;").arg(color));

        accountCanMoveUp = selected.row() > 0;
        int indexOfLast = m_accounts->count() - 1;
        accountCanMoveDown = selected.row() < indexOfLast;
    }
    ui->actionRemove->setEnabled(accountIsReady);
    ui->actionSetDefault->setEnabled(accountIsReady);
    ui->actionManageSkins->setEnabled(accountIsReady && accountIsMicrosoft);
    ui->actionRefresh->setEnabled(accountIsReady && accountIsOnline);

    if (m_accounts->defaultAccount().get() == nullptr) {
        ui->actionNoDefault->setEnabled(false);
        ui->actionNoDefault->setChecked(true);
    } else {
        ui->actionNoDefault->setEnabled(true);
        ui->actionNoDefault->setChecked(false);
    }
    ui->actionMoveUp->setEnabled(accountCanMoveUp);
    ui->actionMoveDown->setEnabled(accountCanMoveDown);
    ui->listView->resizeColumnToContents(3);
}

void AccountListPage::on_actionManageSkins_triggered()
{
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    if (selection.size() > 0) {
        QModelIndex selected = selection.first();
        MinecraftAccountPtr account = selected.data(AccountList::PointerRole).value<MinecraftAccountPtr>();
        SkinManageDialog dialog(this, account);
        dialog.exec();
    }
}

void AccountListPage::on_actionMoveUp_triggered()
{
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    if (selection.size() > 0) {
        QModelIndex selected = selection.first();
        m_accounts->moveAccount(selected, -1);
    }
}

void AccountListPage::on_actionMoveDown_triggered()
{
    QModelIndexList selection = ui->listView->selectionModel()->selectedIndexes();
    if (selection.size() > 0) {
        QModelIndex selected = selection.first();
        m_accounts->moveAccount(selected, 1);
    }
}
