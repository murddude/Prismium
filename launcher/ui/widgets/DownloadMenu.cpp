// SPDX-License-Identifier: GPL-3.0-only
#include "DownloadMenu.h"

#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QStyle>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceImportTask.h"
#include "InstanceList.h"
#include "tasks/Task.h"

namespace {
constexpr auto downloadProperty = "downloadInProgress";
constexpr int downloadStatusRole = Qt::UserRole;
enum class DownloadStatus { Waiting, InProgress, Cancelled, Completed, Failed };

QString downloadStatusText(DownloadStatus status)
{
    switch (status) {
        case DownloadStatus::Waiting:
            return DownloadMenu::tr("Waiting…");
        case DownloadStatus::InProgress:
            return DownloadMenu::tr("In progress");
        case DownloadStatus::Cancelled:
            return DownloadMenu::tr("Cancelled");
        case DownloadStatus::Completed:
            return DownloadMenu::tr("Completed");
        case DownloadStatus::Failed:
            return DownloadMenu::tr("Failed");
    }
    return {};
}

void setDownloadStatus(QTreeWidgetItem* item, DownloadStatus status)
{
    item->setData(1, downloadStatusRole, static_cast<int>(status));
    item->setText(1, downloadStatusText(status));
}

QString percentage(qint64 current, qint64 total)
{
    return total > 0 ? QString::number(static_cast<int>(100.0 * std::clamp(current, qint64(0), total) / total)) + '%' : QString();
}

void setDetails(QTreeWidgetItem* item, const QString& text)
{
    auto line = text.section('\n', 0, 0, QString::SectionSkipEmpty).simplified();
    item->setText(0, line);
    item->setToolTip(0, text);
}
}  // namespace

DownloadMenu::DownloadMenu(QWidget* parent) : QToolButton(parent)
{
    setObjectName("downloadMenu");
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setIcon(QIcon::fromTheme("downloads", QIcon::fromTheme("folder-download", style()->standardIcon(QStyle::SP_ArrowDown))));
    m_popup = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint);
    m_popup->setObjectName("downloadPopup");
    m_popup->setFrameShape(QFrame::StyledPanel);
    m_popup->setAutoFillBackground(true);
    auto* layout = new QVBoxLayout(m_popup);

    m_empty = new QLabel(m_popup);
    layout->addWidget(m_empty);

    m_list = new QTreeWidget(m_popup);
    m_list->setMinimumHeight(60);
    m_list->setHeaderHidden(true);
    m_list->setColumnCount(2);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_list->setUniformRowHeights(true);
    layout->addWidget(m_list, 2);

    m_details = new QPlainTextEdit(m_popup);
    m_details->setObjectName("downloadDetails");
    m_details->setReadOnly(true);
    m_details->setMinimumHeight(60);
    m_details->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout->addWidget(m_details, 1);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    m_retry = new QPushButton(m_popup);
    m_cancel = new QPushButton(m_popup);
    buttons->addWidget(m_retry);
    buttons->addWidget(m_cancel);
    layout->addLayout(buttons);

    connect(m_retry, &QPushButton::clicked, this, [this] {
        auto* item = selectedDownload();
        const auto retry = m_retries.value(item);
        if (!retry)
            return;
        if (!retry()) {
            updateDetails();
            m_details->appendPlainText(tr("This download cannot be resumed right now."));
            return;
        }
        m_retries.remove(item);
        m_history.removeOne(item);
        delete item;
        updateButtons();
    });

    connect(this, &QToolButton::clicked, this, &DownloadMenu::openPopup);
    connect(m_list, &QTreeWidget::currentItemChanged, this, &DownloadMenu::updateDetails);
    connect(m_list, &QTreeWidget::itemChanged, this, &DownloadMenu::updateDetails);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &DownloadMenu::updateButtons);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        if (auto* task = selectedTask(); task && task->isRunning() && task->canAbort())
            task->abort();
    });
    retranslate();
}

DownloadMenu::~DownloadMenu()
{
    for (auto* task : m_active.keys())
        disconnect(task, nullptr, this, nullptr);
}

bool DownloadMenu::isBusy(const BaseInstance* instance)
{
    return instance && instance->property(downloadProperty).value<QObject*>() != nullptr;
}

bool DownloadMenu::ownsInstance(const BaseInstance* instance, const Task* task)
{
    return instance && instance->property(downloadProperty).value<QObject*>() == task;
}

void DownloadMenu::retranslate()
{
    setText(m_active.isEmpty() ? tr("Downloads") : tr("Downloads (%1)").arg(m_active.size()));
    setToolTip(tr("Show downloads"));
    m_empty->setText(tr("No downloads yet"));
    const bool hasEntries = m_list->topLevelItemCount() != 0;
    const bool layoutChanged = hasEntries == m_list->isHidden();
    m_empty->setVisible(!hasEntries);
    m_list->setVisible(hasEntries);
    m_details->setVisible(hasEntries);
    m_cancel->setText(tr("Cancel download"));
    m_retry->setText(tr("Resume download"));
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        auto* item = m_list->topLevelItem(i);
        const auto status = item->data(1, downloadStatusRole);
        if (status.isValid())
            item->setText(1, downloadStatusText(static_cast<DownloadStatus>(status.toInt())));
    }
    m_cancel->setVisible(hasEntries);
    updateButtons();
    if (layoutChanged && m_popup->isVisible()) {
        if (hasEntries && !m_list->currentItem())
            m_list->setCurrentItem(m_list->topLevelItem(0));
        positionPopup();
    }
}

void DownloadMenu::openPopup()
{
    if (m_popup->isVisible())
        return;

    const bool hasEntries = m_list->topLevelItemCount() != 0;
    if (!m_retries.contains(selectedDownload()) && !selectedTask()) {
        for (auto it = m_history.crbegin(); it != m_history.crend(); ++it) {
            if (m_retries.contains(*it)) {
                m_list->setCurrentItem(*it);
                break;
            }
        }
    }
    if (hasEntries && !m_list->currentItem())
        m_list->setCurrentItem(m_list->topLevelItem(0));
    if (auto* current = m_list->currentItem(); current && current->isExpanded() && current->childCount()) {
        for (int i = current->childCount() - 1; i >= 0; --i) {
            if (!current->child(i)->isHidden()) {
                m_list->setCurrentItem(current->child(i));
                break;
            }
        }
    }

    positionPopup();
    m_popup->show();
}

void DownloadMenu::positionPopup()
{
    const QPoint buttonTop = mapToGlobal(QPoint(0, 0));
    const QPoint buttonBottom = mapToGlobal(QPoint(0, height()));
    auto* display = QGuiApplication::screenAt(mapToGlobal(rect().center()));
    const QRect available = (display ? display : screen())->availableGeometry();
    const bool hasEntries = m_list->topLevelItemCount() != 0;
    const int preferredHeight = hasEntries ? 360 : 64;
    const int below = available.bottom() + 1 - buttonBottom.y();
    const int above = buttonTop.y() - available.top();
    const bool openBelow = below >= preferredHeight || below >= above;

    const QSize popupSize(qMin(hasEntries ? 620 : 260, available.width()), qMax(1, qMin(preferredHeight, openBelow ? below : above)));
    m_popup->resize(popupSize);
    m_list->setColumnWidth(1, qBound(100, popupSize.width() / 3, 220));
    const int x = qBound(available.left(), buttonTop.x(), available.right() + 1 - popupSize.width());
    const int y = openBelow ? buttonBottom.y() : buttonTop.y() - popupSize.height();
    m_popup->move(x, qMax(available.top(), y));
}

void DownloadMenu::updateDetails()
{
    auto* item = m_list->currentItem();
    if (!item) {
        m_details->clear();
        return;
    }

    QStringList lines;
    if (item->parent())
        lines << item->parent()->text(0);
    lines << (item->toolTip(0).isEmpty() ? item->text(0) : item->toolTip(0));
    if (auto details = item->toolTip(1).isEmpty() ? item->text(1) : item->toolTip(1); !details.isEmpty())
        lines << details;
    const auto text = lines.join(QChar(10));
    if (text == m_details->toPlainText())
        return;

    auto* scroll = m_details->verticalScrollBar();
    const int position = scroll->value();
    m_details->setPlainText(text);
    scroll->setValue(position);
}

QTreeWidgetItem* DownloadMenu::selectedDownload() const
{
    auto* item = m_list->currentItem();
    while (item && item->parent())
        item = item->parent();
    return item;
}

Task* DownloadMenu::selectedTask() const
{
    auto* item = selectedDownload();
    for (auto it = m_active.cbegin(); it != m_active.cend(); ++it) {
        if (it->item == item)
            return it.key();
    }
    return nullptr;
}

void DownloadMenu::updateButtons()
{
    auto* task = selectedTask();
    m_cancel->setEnabled(task && task->isRunning() && task->canAbort());
    m_retry->setVisible(m_list->topLevelItemCount() != 0);
    m_retry->setEnabled(m_retries.contains(selectedDownload()));
}

void DownloadMenu::start(Task* task, const QString& title, BaseInstance* instance, Task* instanceOwner, Retry retry)
{
    Q_ASSERT(task && !task->isRunning() && !task->isFinished());
    task->setParent(this);
    add(task, title, instance, instanceOwner ? instanceOwner : task, true, std::move(retry));
    QMetaObject::invokeMethod(task, &Task::start, Qt::QueuedConnection);
}

void DownloadMenu::track(Task* task, const QString& title, Retry retry)
{
    if (task && !task->isFinished() && !m_active.contains(task))
        add(task, title, nullptr, nullptr, false, std::move(retry));
}

bool DownloadMenu::startImport(InstanceTask* task, BaseInstance* instance, QWidget* closeOnSuccess)
{
    if (isBusy(instance) || (instance && instance->isRunning())) {
        delete task;
        return false;
    }

    Retry retry;
    if (auto* import = qobject_cast<InstanceImportTask*>(task)) {
        import->setDialogParent(window());
        retry = [this, factory = import->retryFactory(), instance = QPointer<BaseInstance>(instance),
                 closeOnSuccess = QPointer<QWidget>(closeOnSuccess), requiresInstance = instance != nullptr] {
            if (requiresInstance && !instance)
                return false;
            return startImport(factory(), instance, closeOnSuccess);
        };
    }

    auto* wrapped = APPLICATION->instances()->wrapInstanceTask(task);
    if (closeOnSuccess) {
        connect(wrapped, &Task::succeeded, closeOnSuccess, [closeOnSuccess] { closeOnSuccess->close(); });
    }
    start(wrapped, instance ? instance->name() : task->name(), instance, task, std::move(retry));
    return true;
}

void DownloadMenu::add(Task* task, const QString& title, BaseInstance* instance, Task* instanceOwner, bool owned, Retry retry)
{
    Q_ASSERT(!isBusy(instance));
    if (instance)
        instance->setProperty(downloadProperty, QVariant::fromValue<QObject*>(instanceOwner));
    auto* item = new QTreeWidgetItem();
    item->setText(0, title);
    item->setToolTip(0, title);
    setDownloadStatus(item, task->isRunning() ? DownloadStatus::InProgress : DownloadStatus::Waiting);
    m_list->insertTopLevelItem(0, item);
    m_active.insert(task, { item, {}, {} });
    retranslate();
    emit activityChanged();

    connect(task, &Task::started, this, [this, item] {
        setDownloadStatus(item, DownloadStatus::InProgress);
        updateButtons();
    });
    connect(task, &Task::abortStatusChanged, this, &DownloadMenu::updateButtons);
    connect(task, &Task::progress, this, [item](qint64 current, qint64 total) {
        if (total > 0) {
            item->setData(1, downloadStatusRole, {});
            item->setText(1, percentage(current, total));
        } else {
            setDownloadStatus(item, DownloadStatus::InProgress);
        }
    });

    auto* status = new QTreeWidgetItem(item);
    const auto updateStatus = [task, status] {
        const QString text = task->getStatus();
        setDetails(status, text);
        status->setToolTip(1, task->getDetails());
        status->setText(1, task->getDetails().section('\n', 0, 0, QString::SectionSkipEmpty));
        status->setHidden(text.isEmpty() && task->getDetails().isEmpty());
    };
    connect(task, &Task::status, this, updateStatus);
    connect(task, &Task::details, this, updateStatus);
    updateStatus();

    connect(task, &Task::stepProgress, this, [this, task, item](const TaskStepProgress& progress) {
        auto entry = m_active.find(task);
        if (entry == m_active.end())
            return;
        auto& steps = entry->steps;
        if (progress.isDone()) {
            if (auto* row = steps.take(progress.uid)) {
                entry->completedSteps.append(row);
                if (entry->completedSteps.size() > 50)
                    delete entry->completedSteps.takeFirst();
            }
            return;
        }
        if (progress.status.isEmpty() && progress.details.isEmpty())
            return;
        auto*& row = steps[progress.uid];
        if (!row)
            row = new QTreeWidgetItem(item);
        setDetails(row, progress.status);
        row->setText(1, progress.details.isEmpty() ? percentage(progress.current, progress.total) : progress.details.section('\n', 0, 0));
        row->setToolTip(1, progress.details);
    });

    connect(task, &QObject::destroyed, this, [this, task, item, retry, status, instance = QPointer<BaseInstance>(instance)] {
        if (!m_active.remove(task))
            return;
        if (instance)
            instance->setProperty(downloadProperty, {});
        // Launch controllers can destroy unfinished steps when interrupting a launch.
        if (retry) {
            if (selectedDownload() == item)
                m_list->setCurrentItem(item);
            delete status;
            setDownloadStatus(item, DownloadStatus::Cancelled);
            rememberDownload(item, retry);
        } else {
            delete item;
        }
        retranslate();
        emit activityChanged();
    });
    connect(task, &Task::finished, this,
            [this, task, item, status, owned, instance = QPointer<BaseInstance>(instance), retry = std::move(retry)]() mutable {
                disconnect(task, nullptr, this, nullptr);
                m_active.remove(task);
                if (instance)
                    instance->setProperty(downloadProperty, {});
                if (selectedDownload() == item)
                    m_list->setCurrentItem(item);
                delete status;
                const auto state = task->getState();
                setDownloadStatus(item, task->wasSuccessful()                 ? DownloadStatus::Completed
                                        : state == Task::State::AbortedByUser ? DownloadStatus::Cancelled
                                                                              : DownloadStatus::Failed);
                QStringList messages = task->warnings();
                if (!task->failReason().isEmpty())
                    messages.prepend(task->failReason());
                for (const auto& message : messages)
                    setDetails(new QTreeWidgetItem(item), message);
                item->setExpanded(!messages.isEmpty());
                rememberDownload(item, task->wasSuccessful() ? Retry{} : std::move(retry));
                if (owned)
                    task->deleteLater();
                retranslate();
                emit activityChanged();
            });
    item->setExpanded(true);
}

void DownloadMenu::rememberDownload(QTreeWidgetItem* item, Retry retry)
{
    if (retry)
        m_retries.insert(item, std::move(retry));
    m_history.append(item);
    if (m_history.size() > 20) {
        auto* oldest = m_history.takeFirst();
        m_retries.remove(oldest);
        delete oldest;
    }
}
