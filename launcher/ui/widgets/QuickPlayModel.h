// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QJsonArray>

class BaseInstance;
class QJsonObject;
class QWidget;

class QuickPlayModel : public QAbstractListModel {
    Q_OBJECT

   public:
    enum { DetailsRole = Qt::UserRole + 20, SearchRole };

    explicit QuickPlayModel(QObject* parent);
    static void addShortcut(QWidget* parent,
                            BaseInstance* instance,
                            const QString& name,
                            const QString& target,
                            bool world,
                            const QString& version = {});
    static QStringList groups();
    static void renameGroup(const QString& from, const QString& to);
    static bool moveToGroup(const QString& id, const QString& group);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

    int rowForId(const QString& id) const;
    BaseInstance* linkedInstance(const QString& id) const;
    void editShortcut(QWidget* parent, const QString& id);
    void setShortcutName(const QString& id, const QString& name) { setShortcutValue(id, "name", name); }
    void renameShortcut(QWidget* parent, const QString& id);
    void changeShortcutIcon(QWidget* parent, const QString& id);
    void copyShortcut(QWidget* parent, const QString& id);
    void removeShortcut(const QString& id);
    void launchShortcut(QWidget* parent, const QString& id);
    void refreshPresentation();

   private:
    void readSettings();
    void setShortcutValue(const QString& id, const QString& key, const QString& value);

    QJsonArray m_shortcuts;
};
