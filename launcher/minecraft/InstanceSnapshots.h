// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

class BaseInstance;
class QWidget;

namespace InstanceSnapshots {
bool beforeUpdate(QWidget* parent, BaseInstance* instance, const QString& description);
void create(QWidget* parent, BaseInstance* instance);
void restore(QWidget* parent, BaseInstance* instance);
}
