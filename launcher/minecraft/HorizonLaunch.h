// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileInfo>

#include "modplatform/helpers/HashUtils.h"

namespace Horizon {

inline QString preparerFor(const QString& client)
{
    if (client.isEmpty())
        return {};
#ifdef Q_OS_WIN
    constexpr auto filename = "horizon-prepare.exe";
#else
    constexpr auto filename = "horizon-prepare";
#endif
    return QFileInfo(QFileInfo(client).absolutePath() + "/" + filename).canonicalFilePath();
}

inline QString executableIdentity(const QString& path)
{
    const QFileInfo file(path);
    if (!file.isFile() || !file.isExecutable())
        return {};
    const auto hash = Hashing::hash(path, Hashing::Algorithm::Sha256);
    return hash.isEmpty() ? QString() : path + ' ' + hash;
}

}  // namespace Horizon
