// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "minecraft/auth/MinecraftAccount.h"

class QWidget;

namespace ElyByLoginDialog {
MinecraftAccountPtr newAccount(QWidget* parent, const QString& username = {}, bool custom = false, const QString& serverUrl = {});
}
