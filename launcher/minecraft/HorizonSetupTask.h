// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QTemporaryDir>
#include <functional>

#include "tasks/Task.h"

class MinecraftInstance;
class QProcess;
class QUrl;

class HorizonSetupTask : public Task {
    Q_OBJECT
   public:
    explicit HorizonSetupTask(MinecraftInstance* instance);
    static bool isSupported();
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void runStage(Task::Ptr task, std::function<void()> next, const QString& error);
    void downloadBuild();
    void loadMinecraftFiles();
    void loadJava();
    void prepareResources();

    MinecraftInstance* m_instance;
    QTemporaryDir m_directory;
    Task::Ptr m_step;
    QProcess* m_preparer = nullptr;
    bool m_aborted = false;
    QString m_client;
};
