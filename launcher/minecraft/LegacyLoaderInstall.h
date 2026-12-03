// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QString>

namespace LegacyLoaderInstall {
// SHA-256 sums for client archives listed by MCArchive.
inline const QHash<QString, QString> risugamiDigests{
    { "1.6.2", "0b14f5e261c9862989aa74313b59188cce10bea6724bae31130ce1e8e6a1c060" },
    { "1.6.1", "95fc5afdd9cc14d85cb41225fb689d7994f5994287ed9595e192026c06e7b536" },
    { "1.5.2", "0c355696c2f3ba405bb1f0f845dc51a6613c121eac25a6c7bc9d8046f2c941df" },
    { "1.5.1", "af7d7bca70b8bc08c75e96ec90a25432682dfc825aa4fe35485dcb390b1f7014" },
    { "1.5", "597d4d437a250986da84a9c7aee3ea653739608caf1d4a208f2006d8cbdfbc3d" },
    { "1.4.7", "685ead73c19531cf24062c7536737663421ed4170cfa582baddbbf6cba1544d2" },
    { "1.4.6", "f69b1f99b76c23cc1e076197375996e3b79feb369952ac692630f7b063709d5f" },
    { "1.4.5", "885b62bde6231b04d0189a06b082edfa48ea1474f22a5502ab40288563036b42" },
    { "1.4.4", "7d39b6d5e41bcd77edabd0aca3b43a10861a65ee9c2f9b358cedf8382d69c14e" },
    { "1.4.2", "861324b55c40e4af622e2a987c3c20ed4eb869ea89a004c93222058e394baec4" },
    { "1.3.2", "01a28a0a3d05634ce8745d34738b0617ddb285ad1584fb668874892c61e489eb" },
    { "1.3.1", "511881d7432cf740b753180a645ca6abb7cd63d09813e0089485c125d52c09a0" },
    { "1.2.5", "219370a86a15bfef8ff91f51fdd151e99391b771759183b19f72197452a28b79" },
    { "b1.7.3", "78bc1107a2ae78334d1086c7f372601c141b53345f23ce73931ef318df5cf83e" },
    { "b1.8.1", "4135de0b0fddf6f9b39761a5261b82dae278b311237ec1cd936911b0b133919e" },
};
}  // namespace LegacyLoaderInstall
