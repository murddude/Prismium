// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QToolButton>
#include <QUuid>
#include <functional>

class BaseInstance;
class QLabel;
class InstanceTask;
class QFrame;
class QPlainTextEdit;
class QPushButton;
class Task;
class QTreeWidget;
class QTreeWidgetItem;

class DownloadMenu : public QToolButton {
    Q_OBJECT

   public:
    explicit DownloadMenu(QWidget* parent = nullptr);
    ~DownloadMenu() override;

    using Retry = std::function<bool()>;

    // Takes ownership of the task and starts it on the next event loop iteration.
    void start(Task* task, const QString& title, BaseInstance* instance = nullptr, Task* instanceOwner = nullptr, Retry retry = {});
    void track(Task* task, const QString& title, Retry retry = {});
    bool startImport(InstanceTask* task, BaseInstance* instance = nullptr, QWidget* closeOnSuccess = nullptr);
    bool hasActiveDownloads() const { return !m_active.isEmpty(); }
    static bool isBusy(const BaseInstance* instance);
    static bool ownsInstance(const BaseInstance* instance, const Task* task);
    void retranslate();
    void openPopup();

   signals:
    void activityChanged();

   private:
    struct Download {
        QTreeWidgetItem* item;
        QHash<QUuid, QTreeWidgetItem*> steps;
        QList<QTreeWidgetItem*> completedSteps;
    };

    void add(Task* task, const QString& title, BaseInstance* instance, Task* instanceOwner, bool owned, Retry retry);
    void updateButtons();
    void rememberDownload(QTreeWidgetItem* item, Retry retry);
    QTreeWidgetItem* selectedDownload() const;
    void updateDetails();
    void positionPopup();
    Task* selectedTask() const;

    QFrame* m_popup;
    QTreeWidget* m_list;
    QPlainTextEdit* m_details;
    QLabel* m_empty;
    QPushButton* m_cancel;
    QPushButton* m_retry;
    QHash<QTreeWidgetItem*, Retry> m_retries;
    QHash<Task*, Download> m_active;
    QList<QTreeWidgetItem*> m_history;
};
