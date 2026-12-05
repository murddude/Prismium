#pragma once

#include <QJsonObject>
#include <QMainWindow>
#include "minecraft/mod/ResourceFolderModel.h"
#include <QSortFilterProxyModel>
#include <functional>

#include "Application.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/Setting.h"
#include "tasks/Task.h"
#include "ui/pages/BasePage.h"

class QComboBox;
class QPushButton;
class ResourceFolderModel;

namespace Ui {
class ExternalResourcesPage;
}

/* This page is used as a base for pages in which the user can manage external resources
 * related to the game, such as mods, shaders or resource packs. */
class ExternalResourcesPage : public QMainWindow, public BasePage {
    Q_OBJECT

   public:
    explicit ExternalResourcesPage(MinecraftInstance* instance, ResourceFolderModel* model, QWidget* parent = nullptr);
    ~ExternalResourcesPage() override;

    QString displayName() const override = 0;
    QIcon icon() const override = 0;
    QString id() const override = 0;
    QString helpPage() const override = 0;

    bool shouldDisplay() const override = 0;
    QString extraHeaderInfoString();

    void openedImpl() override;
    void closedImpl() override;

    void retranslate() override;

   protected:
    bool event(QEvent* ev) override;
    bool eventFilter(QObject* obj, QEvent* ev) override;
    bool listFilter(QKeyEvent* keyEvent);
    QMenu* createPopupMenu() override;
    bool downloadInProgress() const;
    void queueDownloads(const QList<Task::Ptr>& tasks, const QString& title);
    template <typename DownloadTask>
    void queueDownloads(const QList<shared_qobject_ptr<DownloadTask>>& tasks, const QString& title)
    {
        queueDownloads(QList<Task::Ptr>(tasks.cbegin(), tasks.cend()), title);
    }

   public slots:
    virtual void updateActions();
    virtual void updateFrame(const QModelIndex& current, const QModelIndex& previous);

   protected slots:
    void itemActivated(const QModelIndex& index);
    void filterTextChanged(const QString& newContents);

    virtual void addItem();
    void removeItem();
    virtual void removeItems(const QItemSelection& selection);

    virtual void enableItem();
    virtual void disableItem();

    virtual void viewHomepage();

    virtual void viewFolder();
    virtual void viewConfigs();

    void showContextMenu(const QPoint& pos);
    void showHeaderContextMenu(const QPoint& pos);

    void lockUpdates();
    void unlockUpdates();

   protected:
    MinecraftInstance* m_instance = nullptr;

    Ui::ExternalResourcesPage* m_ui = nullptr;
    ResourceFolderModel* m_model;
    ResourceFolderModel::ProxyModel* m_filterModel = nullptr;

    QString m_fileSelectionFilter;
    QString m_viewFilter;

    std::shared_ptr<Setting> m_wide_bar_setting = nullptr;

   private:
    void setupGroups();
    void refreshGroupFilter();
    void assignGroup();
    void deleteGroup();
    void updateGroups(const QString& title, const std::function<void(QJsonObject&)>& edit);
    QString groupsPath() const;

    QComboBox* m_groupFilter = nullptr;
    QPushButton* m_assignGroup = nullptr;
    QPushButton* m_deleteGroup = nullptr;
    QJsonObject m_groups;
};
