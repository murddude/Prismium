#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUuid>

#include "minecraft/auth/AccountData.h"
#include "minecraft/auth/ElyBy.h"
#include "minecraft/auth/steps/EntitlementsStep.h"
#include "minecraft/auth/steps/GetSkinStep.h"
#include "minecraft/auth/steps/LauncherLoginStep.h"
#include "minecraft/auth/steps/MSADeviceCodeStep.h"
#include "minecraft/auth/steps/MSAStep.h"
#include "minecraft/auth/steps/MinecraftProfileStep.h"
#include "minecraft/auth/steps/XboxAuthorizationStep.h"
#include "minecraft/auth/steps/XboxUserStep.h"
#include "tasks/Task.h"

#include "AuthFlow.h"

#include <Application.h>

namespace {
class YggdrasilStep : public AuthStep {
   public:
    YggdrasilStep(AccountData* data, bool refresh, QString login, QString password)
        : AuthStep(data), m_refresh(refresh), m_login(std::move(login)), m_password(std::move(password))
    {}

    QString describe() override
    {
        return isCustom() ? AuthFlow::tr("Signing in to the custom server") : AuthFlow::tr("Signing in to Ely.by");
    }

    void perform() override
    {
        const auto clientToken = m_refresh ? m_data->yggdrasilToken.extra.value("clientToken").toString()
                                           : QUuid::createUuid().toString(QUuid::Id128);
        QJsonObject body{{"clientToken", clientToken}};
        if (m_refresh) {
            if (clientToken.isEmpty() || m_data->accessToken().isEmpty()) {
                emit finished(AccountTaskState::STATE_FAILED_HARD, reauthenticationMessage());
                return;
            }
            body.insert("accessToken", m_data->accessToken());
        } else {
            body.insert("username", m_login);
            body.insert("password", m_password);
            m_password.clear();
            if (isCustom())
                body.insert("agent", QJsonObject{{"name", "Minecraft"}, {"version", 1}});
        }

        post(body, clientToken, m_refresh ? QStringLiteral("refresh") : QStringLiteral("authenticate"));
    }

    void abort() override
    {
        if (m_reply) {
            m_reply->disconnect(this);
            m_reply->abort();
        }
    }

   private:
    bool isCustom() const { return m_data->type == AccountType::Custom; }

    QString reauthenticationMessage() const
    {
        return isCustom() ? AuthFlow::tr("Sign in to the custom server again to refresh this account.")
                          : AuthFlow::tr("Sign in to Ely.by again to refresh this account.");
    }

    void post(const QJsonObject& body, const QString& clientToken, const QString& operation, bool bindingProfile = false)
    {
        auto server = isCustom() ? customAuthServerUrl(m_data->customAuthServer) : QUrl("https://authserver.ely.by");
        if (server.isEmpty()) {
            emit finished(AccountTaskState::STATE_FAILED_HARD, AuthFlow::tr("Invalid custom authentication server URL."));
            return;
        }
        const auto route = isCustom() ? QStringLiteral("/authserver/") : QStringLiteral("/auth/");
        server.setPath(server.path(QUrl::FullyEncoded) + route + operation, QUrl::StrictMode);
        QNetworkRequest request(server);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(30000);
        m_reply.reset(APPLICATION->network()->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact)));
        connect(m_reply.get(), &QNetworkReply::finished, this, [this, clientToken, bindingProfile] { complete(clientToken, bindingProfile); });
    }

    void complete(const QString& clientToken, bool bindingProfile)
    {
        const auto status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto response = QJsonDocument::fromJson(m_reply->readAll()).object();
        if (status == 400 || status == 401 || status == 403) {
            const auto requiresCode = !isCustom() && response.value("errorMessage").toString() == "Account protected with two factor auth.";
            const auto message = m_refresh ? reauthenticationMessage()
                                           : requiresCode ? AuthFlow::tr("Ely.by requires a two-factor code. Enter it in the code field.")
                                           : isCustom() ? AuthFlow::tr("The custom authentication server rejected the credentials.")
                                                          : AuthFlow::tr("Ely.by rejected the credentials.");
            emit finished(AccountTaskState::STATE_FAILED_HARD, message);
            return;
        }
        if (status == 0) {
            emit finished(AccountTaskState::STATE_OFFLINE,
                          isCustom() ? AuthFlow::tr("Could not reach the custom authentication server.") : AuthFlow::tr("Could not reach Ely.by."));
            return;
        }

        auto profile = response.value("selectedProfile").toObject();
        if (isCustom() && m_refresh && profile.isEmpty())
            profile = QJsonObject{{"id", m_data->profileId()}, {"name", m_data->profileName()}};
        auto idText = profile.value("id").toString();
        idText.remove(u'-');
        static const QRegularExpression profileIdPattern(QStringLiteral("^[a-fA-F0-9]{32}$"));
        const auto id = profileIdPattern.match(idText).hasMatch() ? QUuid::fromRfc4122(QByteArray::fromHex(idText.toLatin1())) : QUuid{};
        const auto name = profile.value("name").toString();
        const auto token = response.value("accessToken").toString();
        const auto profileId = id.toString(QUuid::Id128);
        const bool validToken = status == 200 && !token.isEmpty() && response.value("clientToken").toString() == clientToken;
        if (validToken && isCustom() && !m_refresh && profile.isEmpty()) {
            const auto profiles = response.value("availableProfiles").toArray();
            if (!bindingProfile && profiles.size() == 1 && profiles.first().isObject()) {
                const auto candidate = profiles.first().toObject();
                const QJsonObject selection{{"id", candidate.value("id")}, {"name", candidate.value("name")}};
                post(QJsonObject{{"clientToken", clientToken}, {"accessToken", token}, {"selectedProfile", selection}}, clientToken,
                     QStringLiteral("refresh"), true);
                return;
            }
            emit finished(AccountTaskState::STATE_FAILED_SOFT, AuthFlow::tr("The custom server did not select a Minecraft profile."));
            return;
        }
        if (!validToken || id.isNull() || name.isEmpty() || (isCustom() && m_refresh && profileId != m_data->profileId())) {
            emit finished(AccountTaskState::STATE_FAILED_SOFT,
                          isCustom() ? AuthFlow::tr("The custom authentication server returned an invalid response.")
                                     : AuthFlow::tr("Ely.by returned an invalid response."));
            return;
        }

        m_data->yggdrasilToken.token = token;
        m_data->yggdrasilToken.issueInstant = QDateTime::currentDateTimeUtc();
        m_data->yggdrasilToken.extra.insert("clientToken", clientToken);
        m_data->yggdrasilToken.validity = Validity::Certain;
        m_data->minecraftProfile.id = profileId;
        m_data->minecraftProfile.name = name;
        m_data->minecraftProfile.validity = Validity::Certain;
        m_data->minecraftEntitlement = { false, true, Validity::Certain };
        emit finished(AccountTaskState::STATE_WORKING, {});
    }

    bool m_refresh;
    QString m_login;
    QString m_password;
    shared_qobject_ptr<QNetworkReply> m_reply;
};
}  // namespace

AuthFlow::AuthFlow(AccountData* data, Action action, QString login, QString password) : Task(), m_data(data)
{
    if (data->type == AccountType::MSA) {
        if (action == Action::DeviceCode) {
            auto oauthStep = makeShared<MSADeviceCodeStep>(m_data);
            connect(oauthStep.get(), &MSADeviceCodeStep::authorizeWithBrowser, this, &AuthFlow::authorizeWithBrowserWithExtra);
            m_steps.append(oauthStep);
        } else {
            auto oauthStep = makeShared<MSAStep>(m_data, action == Action::Refresh);
            connect(oauthStep.get(), &MSAStep::authorizeWithBrowser, this, &AuthFlow::authorizeWithBrowser);
            m_steps.append(oauthStep);
        }
        m_steps.append(makeShared<XboxUserStep>(m_data));
        m_steps.append(
            makeShared<XboxAuthorizationStep>(m_data, &m_data->mojangservicesToken, "rp://api.minecraftservices.com/", "Mojang"));
        m_steps.append(makeShared<LauncherLoginStep>(m_data));
        m_steps.append(makeShared<EntitlementsStep>(m_data));
        m_steps.append(makeShared<MinecraftProfileStep>(m_data));
        m_steps.append(makeShared<GetSkinStep>(m_data));
    } else if (data->type == AccountType::ElyBy || data->type == AccountType::Custom) {
        m_steps.append(makeShared<YggdrasilStep>(data, action == Action::Refresh, std::move(login), std::move(password)));
        setAbortable(true);
    }
    changeState(AccountTaskState::STATE_CREATED);
}

void AuthFlow::succeed()
{
    m_data->validity_ = Validity::Certain;
    changeState(AccountTaskState::STATE_SUCCEEDED, tr("Finished all authentication steps"));
}

void AuthFlow::executeTask()
{
    changeState(AccountTaskState::STATE_WORKING, tr("Initializing"));
    nextStep();
}

void AuthFlow::nextStep()
{
    if (!Task::isRunning()) {
        return;
    }
    if (m_steps.size() == 0) {
        // we got to the end without an incident... assume this is all.
        m_currentStep.reset();
        succeed();
        return;
    }
    m_currentStep = m_steps.front();
    qDebug() << "AuthFlow:" << m_currentStep->describe();
    setStatus(m_currentStep->describe());
    m_steps.pop_front();
    connect(m_currentStep.get(), &AuthStep::finished, this, &AuthFlow::stepFinished);

    m_currentStep->perform();
}

void AuthFlow::stepFinished(AccountTaskState resultingState, QString message)
{
    if (changeState(resultingState, message))
        nextStep();
}

bool AuthFlow::changeState(AccountTaskState newState, QString reason)
{
    m_taskState = newState;
    setDetails(reason);
    switch (newState) {
        case AccountTaskState::STATE_CREATED: {
            setStatus(tr("Waiting..."));
            m_data->errorString.clear();
            return true;
        }
        case AccountTaskState::STATE_WORKING: {
            if (!m_currentStep) {
                setStatus(tr("Preparing to log in..."));
            }
            m_data->accountState = AccountState::Working;
            return true;
        }
        case AccountTaskState::STATE_SUCCEEDED: {
            setStatus(tr("Authentication task succeeded."));
            m_data->accountState = AccountState::Online;
            emitSucceeded();
            return false;
        }
        case AccountTaskState::STATE_OFFLINE: {
            setStatus(tr("Failed to contact the authentication server."));
            m_data->errorString = reason;
            m_data->accountState = AccountState::Offline;
            emitFailed(reason);
            return false;
        }
        case AccountTaskState::STATE_DISABLED: {
            setStatus(tr("Client ID has changed. New session needs to be created."));
            m_data->errorString = reason;
            m_data->accountState = AccountState::Disabled;
            emitFailed(reason);
            return false;
        }
        case AccountTaskState::STATE_FAILED_SOFT: {
            setStatus(tr("Encountered an error during authentication."));
            m_data->errorString = reason;
            m_data->accountState = AccountState::Errored;
            emitFailed(reason);
            return false;
        }
        case AccountTaskState::STATE_FAILED_HARD: {
            setStatus(tr("Failed to authenticate. The session has expired."));
            m_data->errorString = reason;
            m_data->accountState = AccountState::Expired;
            emitFailed(reason);
            return false;
        }
        case AccountTaskState::STATE_FAILED_GONE: {
            setStatus(tr("Failed to authenticate. The account no longer exists."));
            m_data->errorString = reason;
            m_data->accountState = AccountState::Gone;
            emitFailed(reason);
            return false;
        }
        default: {
            setStatus(tr("..."));
            QString error = tr("Unknown account task state: %1").arg(int(newState));
            m_data->accountState = AccountState::Errored;
            emitFailed(error);
            return false;
        }
    }
}
bool AuthFlow::abort()
{
    if (m_currentStep)
        m_currentStep->abort();
    emitAborted();
    return true;
}
