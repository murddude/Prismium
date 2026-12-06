// SPDX-License-Identifier: GPL-3.0-only
#include "ElyByLoginDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

#include "Application.h"
#include "ProgressDialog.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/AuthFlow.h"
#include "minecraft/auth/ElyBy.h"

MinecraftAccountPtr ElyByLoginDialog::newAccount(QWidget* parent, const QString& username, bool custom, const QString& serverUrl)
{
    auto label = [](const char* text) { return QCoreApplication::translate("ElyByLoginDialog", text); };
    QDialog dialog(parent);
    const auto title = custom ? label("Add custom account") : label("Sign in to Ely.by");
    dialog.setWindowTitle(title);
    auto* layout = new QFormLayout(&dialog);
    auto* server = new QLineEdit(serverUrl, &dialog);
    server->setPlaceholderText(QStringLiteral("https://example.org/api/yggdrasil"));
    server->setReadOnly(!serverUrl.isEmpty());
    auto* login = new QLineEdit(username, &dialog);
    auto* password = new QLineEdit(&dialog);
    password->setEchoMode(QLineEdit::Password);
    auto* code = new QLineEdit(&dialog);
    code->setEchoMode(QLineEdit::Password);
    code->setMaxLength(6);
    code->setInputMethodHints(Qt::ImhDigitsOnly);
    if (custom)
        layout->addRow(label("Authentication server URL (HTTPS)"), server);
    else
        server->hide();
    layout->addRow(label("Email or username"), login);
    layout->addRow(label("Password"), password);
    if (!custom)
        layout->addRow(label("Two-factor code (if enabled)"), code);
    else
        code->hide();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    auto* ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(title);
    const auto updateButton = [&] {
        ok->setEnabled((!custom || !customAuthServerUrl(server->text()).isEmpty()) && !login->text().trimmed().isEmpty() && !password->text().isEmpty());
    };
    QObject::connect(server, &QLineEdit::textChanged, &dialog, updateButton);
    QObject::connect(login, &QLineEdit::textChanged, &dialog, updateButton);
    QObject::connect(password, &QLineEdit::textChanged, &dialog, updateButton);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updateButton();

    while (dialog.exec() == QDialog::Accepted) {
        const auto url = custom ? customAuthServerUrl(server->text()).toString(QUrl::FullyEncoded) : QString();
        if (custom && url.isEmpty())
            continue;

        const auto otp = code->text().trimmed();
        auto credentials = password->text();
        if (!otp.isEmpty())
            credentials += u':' + otp;
        password->clear();
        code->clear();

        auto account = MinecraftAccount::createBlankExternal(url);
        auto task = account->loginExternal(login->text().trimmed(), std::move(credentials));
        ProgressDialog progress(parent);
        progress.showSkipButton();
        progress.execWithTask(task.get());
        if (task->wasSuccessful()) {
            const auto* accounts = APPLICATION->accounts();
            const auto existing = accounts->findAccountByProfileId(account->profileId());
            if (existing >= 0 && (accounts->at(existing)->accountType() != account->accountType() ||
                                  accounts->at(existing)->customAuthServer() != account->customAuthServer())) {
                QMessageBox::warning(parent, title, label("A profile with this ID already exists from a different sign-in provider."));
                continue;
            }
            return account;
        }
        if (task->getState() == Task::State::AbortedByUser)
            return nullptr;
        QMessageBox::warning(parent, title, task->failReason());
    }
    return nullptr;
}
