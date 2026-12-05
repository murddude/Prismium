// SPDX-License-Identifier: GPL-3.0-only
#include "ElyByLoginDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

#include "ProgressDialog.h"
#include "minecraft/auth/AuthFlow.h"

MinecraftAccountPtr ElyByLoginDialog::newAccount(QWidget* parent, const QString& username)
{
    auto label = [](const char* text) { return QCoreApplication::translate("ElyByLoginDialog", text); };
    QDialog dialog(parent);
    const auto title = label("Sign in to Ely.by");
    dialog.setWindowTitle(title);
    auto* layout = new QFormLayout(&dialog);
    auto* login = new QLineEdit(username, &dialog);
    auto* password = new QLineEdit(&dialog);
    password->setEchoMode(QLineEdit::Password);
    auto* code = new QLineEdit(&dialog);
    code->setEchoMode(QLineEdit::Password);
    code->setMaxLength(6);
    code->setInputMethodHints(Qt::ImhDigitsOnly);
    layout->addRow(label("Email or username"), login);
    layout->addRow(label("Password"), password);
    layout->addRow(label("Two-factor code (if enabled)"), code);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    auto* ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(title);
    const auto updateButton = [&] { ok->setEnabled(!login->text().trimmed().isEmpty() && !password->text().isEmpty()); };
    QObject::connect(login, &QLineEdit::textChanged, &dialog, updateButton);
    QObject::connect(password, &QLineEdit::textChanged, &dialog, updateButton);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updateButton();

    while (dialog.exec() == QDialog::Accepted) {
        const auto otp = code->text().trimmed();
        auto credentials = password->text();
        if (!otp.isEmpty())
            credentials += u':' + otp;
        password->clear();
        code->clear();

        auto account = MinecraftAccount::createBlankElyBy();
        auto task = account->loginElyBy(login->text().trimmed(), std::move(credentials));
        ProgressDialog progress(parent);
        progress.showSkipButton();
        progress.execWithTask(task.get());
        if (task->wasSuccessful())
            return account;
        if (task->getState() == Task::State::AbortedByUser)
            return nullptr;
        QMessageBox::warning(parent, title, task->failReason());
    }
    return nullptr;
}
