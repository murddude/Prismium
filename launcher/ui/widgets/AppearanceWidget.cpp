// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2025 TheKodeToad <TheKodeToad@proton.me>
 *  Copyright (C) 2022 Tayou <git@tayou.org>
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

#include "AppearanceWidget.h"
#include "ui_AppearanceWidget.h"

#include <DesktopServices.h>
#include <QAbstractItemView>
#include <QContextMenuEvent>
#include <QFile>
#include <QFontDatabase>
#include <QGraphicsOpacityEffect>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSettings>
#include <QSignalBlocker>
#include <iterator>
#include <utility>
#include "LauncherFonts.h"
#include "BuildConfig.h"
#include "ui/themes/ITheme.h"
#include "ui/themes/ThemeManager.h"

#include <Application.h>
#include "settings/SettingsObject.h"

namespace {
constexpr int presetReferenceRole = Qt::UserRole + 1;

struct PresetLayout {
    const char* toolbarSide;
    const char* instanceView;
    bool showInstanceDetails;
    bool showPlayTime;
    bool showStatusBar;
};

struct AppearancePreset {
    const char* id;
    const char* name;
    const char* theme;
    const char* icons;
    const char* logo;
    const char* fontFamily;
    const char* background;
    bool menuBar;
    const char* previewPath = nullptr;
    const PresetLayout* layout = nullptr;
    bool showCat = true;
    const char* fallbackTheme = "bright";

    QString themeId() const
    {
        const auto applicationThemeId = QString::fromLatin1(theme);
        return APPLICATION->themeManager()->isValidApplicationTheme(applicationThemeId) ? applicationThemeId : QString::fromLatin1(fallbackTheme);
    }

    QString availableFont() const
    {
        const auto family = QString::fromLatin1(fontFamily);
        if (family.isEmpty() || QFontDatabase::hasFamily(family))
            return family;
        return menuBar ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family() : QString();
    }
};

constexpr PresetLayout rightGroupedLayout{ "Right", "Grouped", false, false, false };
constexpr PresetLayout leftGroupedLayout{ "Left", "Grouped", false, false, false };
constexpr AppearancePreset appearancePresets[]{
    { "classic", QT_TRANSLATE_NOOP("AppearanceWidget", "Classic"), "Windows", "multimc", "original", "Iosevka Nerd Font", "", true,
      ":/icons/multimc/22x22/settings.png" },
    { "prismium", "Prismium", "Prismium Lime", "Ore UI", "lime", "Minecraft", "kitteh", false },
    { "copper", QT_TRANSLATE_NOOP("AppearanceWidget", "Copper"), "Prismium Copper", "graphite", "copper", "Noto Serif", "rory", false,
      ":/icons/graphite/scalable/resourcepacks.svg" },
    { "original", QT_TRANSLATE_NOOP("AppearanceWidget", "Original"), "dark", "pe_colored", "original", "", "kitteh", false, nullptr,
      &rightGroupedLayout },
    { "night", QT_TRANSLATE_NOOP("AppearanceWidget", "Night"), "Kanagawa", "flat_white", "lime", "Open Sans ExtraBold", "kitteh", false,
      ":/icons/flat_white/scalable/cat.svg", &rightGroupedLayout },
    { "cute", QT_TRANSLATE_NOOP("AppearanceWidget", "Cute"), "Prismium Pink", "pink", "original", "", "teawie", false,
      ":/icons/pink/scalable/cat.svg" },
    { "amoled", "Темный", "Amoled", "Fluent-Dark", "cobalt", "Google Sans", "kitteh", false, ":/icons/flat_white/scalable/star.svg",
      &leftGroupedLayout, false, "dark" },
    { "winter", "Зимний", "Nord-Polar-Night", "pe_light", "cobalt", "Noto Serif", "kitteh", false, nullptr, &leftGroupedLayout, true, "dark" },
};
constexpr int builtInPresetCount = std::size(appearancePresets);

QJsonArray savedAppearancePresets()
{
    const auto json = APPLICATION->settings()->get("AppearancePresets").toString().toUtf8();
    return QJsonDocument::fromJson(json).array();
}

QJsonObject appearancePresetOverrides()
{
    const auto json = APPLICATION->settings()->get("AppearancePresetOverrides").toString().toUtf8();
    return QJsonDocument::fromJson(json).object();
}

QString catFitMode(int index)
{
    switch (index) {
        case 0:
            return QStringLiteral("fit");
        case 1:
            return QStringLiteral("fill");
        default:
            return QStringLiteral("strech");
    }
}

QIcon iconThemePreview(const IconTheme& theme)
{
    const QDir root(theme.path());
    QSettings index(root.filePath("index.theme"), QSettings::IniFormat);
    index.beginGroup("Icon Theme");
    auto directories = index.value("Directories").toStringList();
    directories.append(index.value("ScaledDirectories").toStringList());

    QIcon icon;
    for (const auto* extension : { ".svg", ".png", ".xpm" }) {
        for (const auto& directory : directories) {
            const auto path = root.filePath(directory + "/settings" + extension);
            if (QFile::exists(path))
                icon.addFile(path);
        }
    }
    return icon.isNull() ? QIcon(":/icons/multimc/22x22/settings.png") : icon;
}
}  // namespace

AppearanceWidget::AppearanceWidget(bool themesOnly, QWidget* parent)
    : QWidget(parent), m_ui(new Ui::AppearanceWidget), m_themesOnly(themesOnly)
{
    m_ui->setupUi(this);

    auto* logoPicker = m_ui->launcherLogoComboBox;
    logoPicker->addItem(Application::logoForId("lime"), "Prismium Lime", "lime");
    logoPicker->addItem(Application::logoForId("mint"), "Prismium Mint", "mint");
    logoPicker->addItem(Application::logoForId("copper"), "Prismium Copper", "copper");
    logoPicker->addItem(Application::logoForId("cobalt"), "Prismium Cobalt", "cobalt");
    logoPicker->addItem(Application::logoForId("original"), "Prism Launcher", "original");
    const int selectedLogo = logoPicker->findData(APPLICATION->settings()->get("LauncherLogo"));
    logoPicker->setCurrentIndex(qMax(0, selectedLogo));
    connect(logoPicker, &QComboBox::activated, this, [logoPicker] {
        APPLICATION->settings()->set("LauncherLogo", logoPicker->currentData());
    });
    connect(logoPicker, &QComboBox::activated, this, &AppearanceWidget::syncAppearancePreset);

    connect(m_ui->enableCatCheckBox, &QCheckBox::toggled, m_ui->catSettingsBox, &QWidget::setEnabled);

    m_ui->catPreview->setGraphicsEffect(new QGraphicsOpacityEffect(this));

    m_defaultFormat = QTextCharFormat(m_ui->consolePreview->currentCharFormat());

    if (themesOnly) {
        m_ui->presetLabel->hide();
        m_ui->presetComboBox->hide();
        m_ui->applyPresetButton->hide();
        m_ui->savePresetButton->hide();
        m_ui->catPackLabel->hide();
        m_ui->catPackComboBox->hide();
        m_ui->catPackFolder->hide();
        m_ui->settingsBox->hide();
        m_ui->consolePreview->hide();
        m_ui->catPreview->hide();
        loadThemeSettings();
    } else {
        loadSettings();
        loadThemeSettings();
        loadAppearancePresets();

        updateConsolePreview();
        updateCatPreview();
    }

    connect(m_ui->launcherFont, &QFontComboBox::currentFontChanged, this, [this] {
        m_useSystemFont = false;
        syncAppearancePreset();
    });
    connect(m_ui->resetFont, &QPushButton::clicked, this, [this] {
        m_ui->launcherFont->setCurrentFont(APPLICATION->systemUiFont());
        m_useSystemFont = true;
        syncAppearancePreset();
    });
    connect(m_ui->fontsFolder, &QPushButton::clicked, this, [] { DesktopServices::openPath(LauncherFonts::folder().absolutePath()); });
    connect(m_ui->fontSizeBox, &QSpinBox::valueChanged, this, &AppearanceWidget::updateConsolePreview);
    connect(m_ui->consoleFont, &QFontComboBox::currentFontChanged, this, &AppearanceWidget::updateConsolePreview);

    connect(m_ui->iconsComboBox, &QComboBox::currentIndexChanged, this, &AppearanceWidget::applyIconTheme);
    connect(m_ui->widgetStyleComboBox, &QComboBox::currentIndexChanged, this, &AppearanceWidget::applyWidgetTheme);
    connect(m_ui->catPackComboBox, &QComboBox::currentIndexChanged, this, &AppearanceWidget::applyCatTheme);
    connect(m_ui->catOpacitySlider, &QAbstractSlider::valueChanged, this, &AppearanceWidget::updateCatPreview);

    connect(m_ui->iconsFolder, &QPushButton::clicked, this,
            [] { DesktopServices::openPath(APPLICATION->themeManager()->getIconThemesFolder().path()); });
    connect(m_ui->widgetStyleFolder, &QPushButton::clicked, this,
            [] { DesktopServices::openPath(APPLICATION->themeManager()->getApplicationThemesFolder().path()); });
    connect(m_ui->catPackFolder, &QPushButton::clicked, this,
            [] { DesktopServices::openPath(APPLICATION->themeManager()->getCatPacksFolder().path()); });
    connect(m_ui->reloadThemesButton, &QPushButton::pressed, this, &AppearanceWidget::loadThemeSettings);
    connect(m_ui->applyPresetButton, &QPushButton::clicked, this, &AppearanceWidget::applyAppearancePreset);
    connect(m_ui->savePresetButton, &QPushButton::clicked, this, &AppearanceWidget::saveAppearancePreset);
    auto* picker = m_ui->presetComboBox;
    picker->setContextMenuPolicy(Qt::CustomContextMenu);
    picker->view()->viewport()->installEventFilter(this);
    connect(picker, &QWidget::customContextMenuRequested, this, [this, picker](const QPoint& position) {
        showPresetMenu(picker->currentIndex(), picker->mapToGlobal(position));
    });
    connect(m_ui->presetComboBox, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_ui->applyPresetButton->setEnabled(index >= 0);
    });
    connect(m_ui->enableCatCheckBox, &QCheckBox::toggled, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->catOpacitySlider, &QAbstractSlider::valueChanged, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->catFitComboBox, &QComboBox::currentIndexChanged, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->showInstanceGroupBackground, &QCheckBox::toggled, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->instanceViewMode, &QComboBox::currentIndexChanged, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->showInstanceDetails, &QCheckBox::toggled, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->showInstanceToolbarPlayTime, &QCheckBox::toggled, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->consoleFont, &QFontComboBox::currentFontChanged, this, &AppearanceWidget::syncAppearancePreset);
    connect(m_ui->fontSizeBox, &QSpinBox::valueChanged, this, &AppearanceWidget::syncAppearancePreset);
}

AppearanceWidget::~AppearanceWidget()
{
    delete m_ui;
}

void AppearanceWidget::applySettings()
{
    SettingsObject* settings = APPLICATION->settings();
    QString consoleFontFamily = m_ui->consoleFont->currentFont().family();
    settings->set("ConsoleFont", consoleFontFamily);
    settings->set("ConsoleFontSize", m_ui->fontSizeBox->value());
    const bool catEnabled = m_ui->enableCatCheckBox->isChecked();
    settings->set("EnableCat", catEnabled);
    if (!catEnabled) {
        settings->set("TheCat", false);
    }
    settings->set("CatOpacity", m_ui->catOpacitySlider->value());
    if (!m_themesOnly) {
        settings->set("InstanceViewMode", m_ui->instanceViewMode->currentIndex() == 1 ? "Floating" : "Grouped");
        settings->set("ShowInstanceGroupBackground", m_ui->showInstanceGroupBackground->isChecked());
        settings->set("ShowInstanceDetails", m_ui->showInstanceDetails->isChecked());
        settings->set("ShowInstanceToolbarPlayTime", m_ui->showInstanceToolbarPlayTime->isChecked());
        settings->set("LauncherFont", m_useSystemFont ? QString() : m_ui->launcherFont->currentFont().family());
    }
    settings->set("CatFit", catFitMode(m_ui->catFitComboBox->currentIndex()));
}

void AppearanceWidget::loadSettings()
{
    LauncherFonts::loadFolder();
    SettingsObject* settings = APPLICATION->settings();
    QString fontFamily = settings->get("ConsoleFont").toString();
    QFont consoleFont(fontFamily);
    m_ui->consoleFont->setCurrentFont(consoleFont);

    bool conversionOk = true;
    int fontSize = settings->get("ConsoleFontSize").toInt(&conversionOk);
    if (!conversionOk) {
        fontSize = 11;
    }
    m_ui->fontSizeBox->setValue(fontSize);

    m_ui->enableCatCheckBox->setChecked(settings->get("EnableCat").toBool());
    m_ui->catOpacitySlider->setValue(settings->get("CatOpacity").toInt());

    m_ui->instanceViewMode->setCurrentIndex(settings->get("InstanceViewMode").toString() == "Floating" ? 1 : 0);
    m_ui->showInstanceGroupBackground->setChecked(settings->get("ShowInstanceGroupBackground").toBool());
    m_ui->showInstanceDetails->setChecked(settings->get("ShowInstanceDetails").toBool());
    m_ui->showInstanceToolbarPlayTime->setChecked(settings->get("ShowInstanceToolbarPlayTime").toBool());
    const auto family = settings->get("LauncherFont").toString();
    m_ui->launcherFont->setCurrentFont(family.isEmpty() ? APPLICATION->systemUiFont() : QFont(family));
    m_useSystemFont = family.isEmpty();
    auto catFit = settings->get("CatFit").toString();
    m_ui->catFitComboBox->setCurrentIndex(catFit == "fit" ? 0 : catFit == "fill" ? 1 : 2);
}

void AppearanceWidget::retranslateUi()
{
    m_ui->retranslateUi(this);
    loadThemeSettings();
    if (!m_themesOnly)
        loadAppearancePresets();
}

void AppearanceWidget::loadAppearancePresets()
{
    m_ui->presetComboBox->clear();
    const auto overrides = appearancePresetOverrides();
    for (int i = 0; i < builtInPresetCount; ++i) {
        const auto& preset = appearancePresets[i];
        const auto customization = overrides.value(preset.id).toObject();
        if (customization.value("hidden").toBool())
            continue;
        const auto preview = preset.previewPath ? QIcon(QString::fromLatin1(preset.previewPath))
                                                : Application::logoForId(QString::fromLatin1(preset.logo));
        m_ui->presetComboBox->addItem(preview, customization.value("name").toString(tr(preset.name)));
        // Negative references identify built-in presets, others index the saved entries.
        m_ui->presetComboBox->setItemData(m_ui->presetComboBox->count() - 1, -1 - i, presetReferenceRole);
    }
    const auto saved = savedAppearancePresets();
    for (int i = 0; i < saved.size(); ++i) {
        const auto preset = saved.at(i).toObject();
        const auto name = preset.value("name").toString();
        const auto appearance = preset.value("appearance").toObject().toVariantMap();
        if (!name.isEmpty() && !appearance.isEmpty()) {
            const auto iconPath = preset.value("icon").toString();
            const auto preview = iconPath.isEmpty() ? QIcon() : QIcon(iconPath);
            m_ui->presetComboBox->addItem(preview.isNull() ? Application::logoForId(appearance.value("LauncherLogo").toString()) : preview,
                                         name, appearance);
            m_ui->presetComboBox->setItemData(m_ui->presetComboBox->count() - 1, i, presetReferenceRole);
        }
    }
    syncAppearancePreset();
}

QVariantMap AppearanceWidget::currentAppearance() const
{
    auto* settings = APPLICATION->settings();
    const bool catEnabled = m_ui->enableCatCheckBox->isChecked();
    return {
        { "ApplicationTheme", m_ui->widgetStyleComboBox->currentData() },
        { "IconTheme", m_ui->iconsComboBox->currentData() },
        { "LauncherLogo", m_ui->launcherLogoComboBox->currentData() },
        { "LauncherFont", m_useSystemFont ? QString() : m_ui->launcherFont->currentFont().family() },
        { "ConsoleFont", m_ui->consoleFont->currentFont().family() },
        { "ConsoleFontSize", m_ui->fontSizeBox->value() },
        { "BackgroundCat", m_ui->catPackComboBox->currentData() },
        { "EnableCat", catEnabled },
        { "TheCat", catEnabled && settings->get("TheCat").toBool() },
        { "CatFit", catFitMode(m_ui->catFitComboBox->currentIndex()) },
        { "CatOpacity", m_ui->catOpacitySlider->value() },
        { "MenuBarInsteadOfToolBar", settings->get("MenuBarInsteadOfToolBar").toBool() },
        { "InstanceToolbarSide", settings->get("InstanceToolbarSide").toString() },
        { "InstanceViewMode", m_ui->instanceViewMode->currentIndex() == 1 ? QStringLiteral("Floating") : QStringLiteral("Grouped") },
        { "ShowInstanceDetails", m_ui->showInstanceDetails->isChecked() },
        { "ShowInstanceGroupBackground", m_ui->showInstanceGroupBackground->isChecked() },
        { "ShowInstanceToolbarPlayTime", m_ui->showInstanceToolbarPlayTime->isChecked() },
        { "StatusBarVisible", settings->get("StatusBarVisible").toBool() },
    };
}

void AppearanceWidget::saveAppearancePreset()
{
    bool accepted = false;
    const auto title = tr("Save Appearance Preset");
    const auto name = QInputDialog::getText(this, title, tr("Preset name:"), QLineEdit::Normal, {}, &accepted).trimmed();
    if (!accepted || name.isEmpty())
        return;
    if (m_ui->presetComboBox->findText(name, Qt::MatchFixedString) >= 0) {
        QMessageBox::information(this, title, tr("A preset with this name already exists."));
        return;
    }

    auto presets = savedAppearancePresets();
    presets.append(QJsonObject{ { "name", name }, { "appearance", QJsonObject::fromVariantMap(currentAppearance()) } });
    APPLICATION->settings()->set("AppearancePresets", QString::fromUtf8(QJsonDocument(presets).toJson(QJsonDocument::Compact)));
    loadAppearancePresets();
    m_ui->presetComboBox->setCurrentIndex(m_ui->presetComboBox->count() - 1);
}

void AppearanceWidget::showPresetMenu(int row, const QPoint& position)
{
    if (row < 0)
        return;
    const auto name = m_ui->presetComboBox->itemText(row);
    const int reference = m_ui->presetComboBox->itemData(row, presetReferenceRole).toInt();
    auto* presetList = m_ui->presetComboBox->view();
    auto* menu = new QMenu(presetList->isVisible() ? presetList->window() : this);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->addAction(tr("Rename Preset…"), this, [this, reference, name] { editAppearancePreset(reference, name, false); });
    menu->addAction(tr("Delete Preset…"), this, [this, reference, name] { editAppearancePreset(reference, name, true); });
    menu->popup(position);
}

bool AppearanceWidget::eventFilter(QObject* watched, QEvent* event)
{
    auto* presetList = m_ui->presetComboBox->view();
    if (watched == presetList->viewport()) {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::RightButton) {
                if (event->type() == QEvent::MouseButtonRelease)
                    showPresetMenu(presetList->indexAt(mouse->position().toPoint()).row(), mouse->globalPosition().toPoint());
                return true;
            }
        } else if (event->type() == QEvent::ContextMenu) {
            const auto* context = static_cast<QContextMenuEvent*>(event);
            if (context->reason() != QContextMenuEvent::Mouse)
                showPresetMenu(presetList->currentIndex().row(), context->globalPos());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AppearanceWidget::editAppearancePreset(int reference, const QString& oldName, bool remove)
{
    QString name;
    if (remove) {
        if (QMessageBox::question(this, tr("Delete Appearance Preset"), tr("Delete the appearance preset “%1”?").arg(oldName)) != QMessageBox::Yes)
            return;
    } else {
        bool accepted = false;
        const auto title = tr("Rename Appearance Preset");
        name = QInputDialog::getText(this, title, tr("Preset name:"), QLineEdit::Normal, oldName, &accepted).trimmed();
        if (!accepted || name.isEmpty() || name == oldName)
            return;
        if (name.compare(oldName, Qt::CaseInsensitive) != 0 && m_ui->presetComboBox->findText(name, Qt::MatchFixedString) >= 0) {
            QMessageBox::information(this, title, tr("A preset with this name already exists."));
            return;
        }
    }

    auto* settings = APPLICATION->settings();
    if (reference < 0) {
        auto overrides = appearancePresetOverrides();
        const auto id = QString::fromLatin1(appearancePresets[-1 - reference].id);
        auto customization = overrides.value(id).toObject();
        if (remove)
            customization.insert("hidden", true);
        else
            customization.insert("name", name);
        overrides.insert(id, customization);
        settings->set("AppearancePresetOverrides", QString::fromUtf8(QJsonDocument(overrides).toJson(QJsonDocument::Compact)));
    } else {
        auto saved = savedAppearancePresets();
        if (reference >= saved.size())
            return;
        if (remove) {
            saved.removeAt(reference);
        } else {
            auto preset = saved.at(reference).toObject();
            preset.insert("name", name);
            saved.replace(reference, preset);
        }
        settings->set("AppearancePresets", QString::fromUtf8(QJsonDocument(saved).toJson(QJsonDocument::Compact)));
    }
    loadAppearancePresets();
}

void AppearanceWidget::applySavedAppearance(const QVariantMap& appearance)
{
    auto* settings = APPLICATION->settings();
    const auto current = currentAppearance();
    auto available = appearance;
    for (const auto& [key, combo] : { std::pair{ "ApplicationTheme", m_ui->widgetStyleComboBox },
                                      std::pair{ "IconTheme", m_ui->iconsComboBox },
                                      std::pair{ "BackgroundCat", m_ui->catPackComboBox },
                                      std::pair{ "LauncherLogo", m_ui->launcherLogoComboBox } }) {
        if (combo->findData(available.value(key)) < 0)
            available.remove(key);
    }
    LauncherFonts::loadFolder();
    for (const auto* key : { "LauncherFont", "ConsoleFont" }) {
        const auto family = available.value(key).toString();
        if (!family.isEmpty() && !QFontDatabase::hasFamily(family))
            available.remove(key);
    }
    for (auto it = available.cbegin(); it != available.cend(); ++it) {
        if (current.contains(it.key()))
            settings->set(it.key(), it.value());
    }

    m_ui->launcherLogoComboBox->setCurrentIndex(m_ui->launcherLogoComboBox->findData(settings->get("LauncherLogo")));
    loadSettings();
    loadThemeSettings();
    APPLICATION->themeManager()->applyCurrentlySelectedTheme();
    updateConsolePreview();
    updateCatPreview();
    syncAppearancePreset();
    emit APPLICATION->globalSettingsApplied();
}

void AppearanceWidget::syncAppearancePreset()
{
    if (m_themesOnly)
        return;

    const int last = m_ui->presetComboBox->count() - 1;
    if (last >= 0 && m_ui->presetComboBox->itemData(last, presetReferenceRole).toInt() >= 0) {
        const auto current = QJsonObject::fromVariantMap(currentAppearance());
        const int selected = m_ui->presetComboBox->currentIndex();
        if (selected >= 0 && m_ui->presetComboBox->itemData(selected, presetReferenceRole).toInt() >= 0 &&
            QJsonObject::fromVariantMap(m_ui->presetComboBox->itemData(selected).toMap()) == current)
            return;
        for (int i = 0; i < m_ui->presetComboBox->count(); ++i) {
            if (m_ui->presetComboBox->itemData(i, presetReferenceRole).toInt() >= 0 &&
                QJsonObject::fromVariantMap(m_ui->presetComboBox->itemData(i).toMap()) == current) {
                m_ui->presetComboBox->setCurrentIndex(i);
                m_ui->applyPresetButton->setEnabled(true);
                return;
            }
        }
    }

    auto* settings = APPLICATION->settings();
    const auto fontFamily = m_useSystemFont ? QString() : m_ui->launcherFont->currentFont().family();
    const auto background = m_ui->catPackComboBox->currentData().toString();
    for (int i = 0; i < m_ui->presetComboBox->count(); ++i) {
        const int reference = m_ui->presetComboBox->itemData(i, presetReferenceRole).toInt();
        if (reference >= 0)
            continue;
        const auto& preset = appearancePresets[-1 - reference];
        const bool sameBackground =
            !*preset.background || (background == QString::fromLatin1(preset.background) && m_ui->enableCatCheckBox->isChecked() &&
                                    settings->get("TheCat").toBool() == preset.showCat && m_ui->catOpacitySlider->value() == 100 &&
                                    m_ui->catFitComboBox->currentIndex() == 0);
        const auto* presetLayout = preset.layout;
        const bool sameLayout =
            !presetLayout || (settings->get("InstanceToolbarSide").toString() == QString::fromLatin1(presetLayout->toolbarSide) &&
                              m_ui->instanceViewMode->currentIndex() == (QString::fromLatin1(presetLayout->instanceView) == "Floating" ? 1 : 0) &&
                              m_ui->showInstanceDetails->isChecked() == presetLayout->showInstanceDetails &&
                              m_ui->showInstanceToolbarPlayTime->isChecked() == presetLayout->showPlayTime &&
                              settings->get("StatusBarVisible").toBool() == presetLayout->showStatusBar);
        if (sameBackground && sameLayout && m_ui->widgetStyleComboBox->currentData().toString() == preset.themeId() &&
            m_ui->iconsComboBox->currentData().toString() == QString::fromLatin1(preset.icons) &&
            m_ui->launcherLogoComboBox->currentData().toString() == QString::fromLatin1(preset.logo) &&
            fontFamily == preset.availableFont() && settings->get("MenuBarInsteadOfToolBar").toBool() == preset.menuBar &&
            m_ui->showInstanceGroupBackground->isChecked() == preset.menuBar) {
            m_ui->presetComboBox->setCurrentIndex(i);
            m_ui->applyPresetButton->setEnabled(true);
            return;
        }
    }
    m_ui->presetComboBox->setCurrentIndex(-1);
    m_ui->applyPresetButton->setEnabled(false);
}

void AppearanceWidget::applyAppearancePreset()
{
    const int selected = m_ui->presetComboBox->currentIndex();
    if (selected < 0)
        return;
    const int reference = m_ui->presetComboBox->itemData(selected, presetReferenceRole).toInt();
    if (reference >= 0) {
        applySavedAppearance(m_ui->presetComboBox->itemData(selected).toMap());
        return;
    }
    const auto& preset = appearancePresets[-1 - reference];
    auto* settings = APPLICATION->settings();
    auto* themeManager = APPLICATION->themeManager();
    const auto themeId = preset.themeId();
    const auto iconId = QString::fromLatin1(preset.icons);
    const auto logoId = QString::fromLatin1(preset.logo);
    const auto fontFamily = preset.availableFont();

    settings->set("ApplicationTheme", themeId);
    settings->set("IconTheme", iconId);
    settings->set("LauncherLogo", logoId);
    settings->set("MenuBarInsteadOfToolBar", preset.menuBar);
    settings->set("ShowInstanceGroupBackground", preset.menuBar);
    settings->set("LauncherFont", fontFamily);

    if (const auto* presetLayout = preset.layout) {
        const auto instanceView = QString::fromLatin1(presetLayout->instanceView);
        settings->set("InstanceToolbarSide", QString::fromLatin1(presetLayout->toolbarSide));
        settings->set("InstanceViewMode", instanceView);
        settings->set("ShowInstanceDetails", presetLayout->showInstanceDetails);
        settings->set("ShowInstanceToolbarPlayTime", presetLayout->showPlayTime);
        settings->set("StatusBarVisible", presetLayout->showStatusBar);
        m_ui->instanceViewMode->setCurrentIndex(instanceView == "Floating" ? 1 : 0);
        m_ui->showInstanceDetails->setChecked(presetLayout->showInstanceDetails);
        m_ui->showInstanceToolbarPlayTime->setChecked(presetLayout->showPlayTime);
    }

    const auto background = QString::fromLatin1(preset.background);
    const int backgroundIndex = m_ui->catPackComboBox->findData(background);
    if (!background.isEmpty() && backgroundIndex >= 0) {
        const QSignalBlocker catBlocker(m_ui->catPackComboBox);
        settings->set("BackgroundCat", background);
        settings->set("EnableCat", true);
        settings->set("TheCat", preset.showCat);
        settings->set("CatOpacity", 100);
        settings->set("CatFit", "fit");
        m_ui->catPackComboBox->setCurrentIndex(backgroundIndex);
        m_ui->enableCatCheckBox->setChecked(true);
        m_ui->catOpacitySlider->setValue(100);
        m_ui->catFitComboBox->setCurrentIndex(0);
    }

    const QSignalBlocker styleBlocker(m_ui->widgetStyleComboBox);
    const QSignalBlocker iconBlocker(m_ui->iconsComboBox);
    m_ui->widgetStyleComboBox->setCurrentIndex(m_ui->widgetStyleComboBox->findData(themeId));
    m_ui->iconsComboBox->setCurrentIndex(m_ui->iconsComboBox->findData(iconId));
    m_ui->launcherLogoComboBox->setCurrentIndex(m_ui->launcherLogoComboBox->findData(logoId));
    m_ui->launcherFont->setCurrentFont(fontFamily.isEmpty() ? APPLICATION->systemUiFont() : QFont(fontFamily));
    m_useSystemFont = fontFamily.isEmpty();
    m_ui->showInstanceGroupBackground->setChecked(preset.menuBar);

    themeManager->applyCurrentlySelectedTheme();
    updateConsolePreview();
    updateCatPreview();
    syncAppearancePreset();
    emit APPLICATION->globalSettingsApplied();
}

void AppearanceWidget::applyIconTheme(int index)
{
    auto settings = APPLICATION->settings();
    auto originalIconTheme = settings->get("IconTheme").toString();
    auto newIconTheme = m_ui->iconsComboBox->itemData(index).toString();
    if (originalIconTheme != newIconTheme) {
        settings->set("IconTheme", newIconTheme);
        APPLICATION->themeManager()->applyCurrentlySelectedTheme();
    }
    syncAppearancePreset();
}

void AppearanceWidget::applyWidgetTheme(int index)
{
    auto settings = APPLICATION->settings();
    auto originalAppTheme = settings->get("ApplicationTheme").toString();
    auto newAppTheme = m_ui->widgetStyleComboBox->itemData(index).toString();
    if (originalAppTheme != newAppTheme) {
        settings->set("ApplicationTheme", newAppTheme);
        APPLICATION->themeManager()->applyCurrentlySelectedTheme();
    }

    updateConsolePreview();
    syncAppearancePreset();
}

void AppearanceWidget::applyCatTheme(int index)
{
    auto settings = APPLICATION->settings();
    auto originalCat = settings->get("BackgroundCat").toString();
    auto newCat = m_ui->catPackComboBox->itemData(index).toString();
    if (originalCat != newCat) {
        settings->set("BackgroundCat", newCat);
    }

    APPLICATION->currentCatChanged(index);
    updateCatPreview();
    syncAppearancePreset();
}

void AppearanceWidget::loadThemeSettings()
{
    APPLICATION->themeManager()->refresh();

    m_ui->iconsComboBox->blockSignals(true);
    m_ui->widgetStyleComboBox->blockSignals(true);
    m_ui->catPackComboBox->blockSignals(true);

    m_ui->iconsComboBox->clear();
    m_ui->widgetStyleComboBox->clear();
    m_ui->catPackComboBox->clear();

    SettingsObject* settings = APPLICATION->settings();

    const QString currentIconTheme = settings->get("IconTheme").toString();
    const auto iconThemes = APPLICATION->themeManager()->getValidIconThemes();

    for (int i = 0; i < iconThemes.count(); ++i) {
        const IconTheme* theme = iconThemes[i];

        m_ui->iconsComboBox->addItem(iconThemePreview(*theme), theme->name(), theme->id());

        if (currentIconTheme == theme->id())
            m_ui->iconsComboBox->setCurrentIndex(i);
    }

    const QString currentTheme = settings->get("ApplicationTheme").toString();
    auto themes = APPLICATION->themeManager()->getValidApplicationThemes();
    for (int i = 0; i < themes.count(); ++i) {
        ITheme* theme = themes[i];

        m_ui->widgetStyleComboBox->addItem(theme->name(), theme->id());

        if (!theme->tooltip().isEmpty())
            m_ui->widgetStyleComboBox->setItemData(i, theme->tooltip(), Qt::ToolTipRole);

        if (currentTheme == theme->id())
            m_ui->widgetStyleComboBox->setCurrentIndex(i);
    }

    if (!m_themesOnly) {
        const QString currentCat = settings->get("BackgroundCat").toString();
        const auto cats = APPLICATION->themeManager()->getValidCatPacks();
        for (int i = 0; i < cats.count(); ++i) {
            const CatPack* cat = cats[i];

            QIcon catIcon = QIcon(QString("%1").arg(cat->path()));
            m_ui->catPackComboBox->addItem(catIcon, cat->name(), cat->id());

            if (currentCat == cat->id())
                m_ui->catPackComboBox->setCurrentIndex(i);
        }
    }

    m_ui->iconsComboBox->blockSignals(false);
    m_ui->widgetStyleComboBox->blockSignals(false);
    m_ui->catPackComboBox->blockSignals(false);
    syncAppearancePreset();
}

void AppearanceWidget::updateConsolePreview()
{
    const LogColors& colors = APPLICATION->themeManager()->getLogColors();

    int fontSize = m_ui->fontSizeBox->value();
    QString fontFamily = m_ui->consoleFont->currentFont().family();
    m_ui->consolePreview->clear();
    m_defaultFormat.setFont(QFont(fontFamily, fontSize));

    auto print = [this, colors](const QString& message, MessageLevel level) {
        QTextCharFormat format(m_defaultFormat);

        QColor bg = colors.background.value(level);
        QColor fg = colors.foreground.value(level);

        if (bg.isValid())
            format.setBackground(bg);

        if (fg.isValid())
            format.setForeground(fg);

        // append a paragraph/line
        auto workCursor = m_ui->consolePreview->textCursor();
        workCursor.movePosition(QTextCursor::End);
        workCursor.insertText(message, format);
        workCursor.insertBlock();
    };

    print(QString("%1 version: %2\n").arg(BuildConfig.LAUNCHER_DISPLAYNAME, BuildConfig.printableVersionString()), MessageLevel::Launcher);

    QDate today = QDate::currentDate();

    if (today.month() == 10 && today.day() == 31)
        print(tr("[ERROR] OOoooOOOoooo! A spooky error!"), MessageLevel::Error);
    else
        print(tr("[ERROR] A spooky error!"), MessageLevel::Error);

    print(tr("[INFO] A harmless message..."), MessageLevel::Info);
    print(tr("[WARN] A not so spooky warning."), MessageLevel::Warning);
    print(tr("[DEBUG] A secret debugging message..."), MessageLevel::Debug);
    print(tr("[FATAL] A terrifying fatal error!"), MessageLevel::Fatal);
}

void AppearanceWidget::updateCatPreview()
{
    QIcon catPackIcon(APPLICATION->themeManager()->getCatPack());
    m_ui->catPreview->setIcon(catPackIcon);

    auto effect = dynamic_cast<QGraphicsOpacityEffect*>(m_ui->catPreview->graphicsEffect());
    if (effect)
        effect->setOpacity(m_ui->catOpacitySlider->value() / 100.0);
}
