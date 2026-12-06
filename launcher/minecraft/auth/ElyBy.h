// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QUrl>

namespace ElyBy {
inline constexpr auto AgentPath = "libraries/authlib-injector/authlib-injector-1.2.8.jar";
inline constexpr auto AgentUrl = "https://github.com/yushijinhun/authlib-injector/releases/download/v1.2.8/authlib-injector-1.2.8.jar";
inline constexpr auto AgentSha256 = "9c7f4343e6c82034958ffb48c14a2cb0c85928be7283103ce17da00c6d5a7b10";
}

inline QUrl customAuthServerUrl(const QString& text)
{
    auto url = QUrl(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() ||
        url.hasFragment())
        return {};
    return url.adjusted(QUrl::NormalizePathSegments | QUrl::StripTrailingSlash);
}
