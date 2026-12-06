#include "LoginWizardPage.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/AuthFlow.h"
#include "ui/dialogs/ChooseOfflineNameDialog.h"
#include "ui/dialogs/ElyByLoginDialog.h"
#include "ui/dialogs/MSALoginDialog.h"
#include "ui_LoginWizardPage.h"

#include "Application.h"

LoginWizardPage::LoginWizardPage(QWidget* parent) : BaseWizardPage(parent), ui(new Ui::LoginWizardPage)
{
    ui->setupUi(this);
    ui->pushButton->setVisible(APPLICATION->capabilities().testFlag(Application::SupportsMSA));
}

LoginWizardPage::~LoginWizardPage()
{
    delete ui;
}

void LoginWizardPage::initializePage() {}

bool LoginWizardPage::validatePage()
{
    return true;
}

void LoginWizardPage::retranslate()
{
    ui->retranslateUi(this);
}

void LoginWizardPage::on_pushButton_clicked()
{
    wizard()->hide();
    auto account = MSALoginDialog::newAccount(nullptr);
    wizard()->show();
    completeSignIn(account);
}

void LoginWizardPage::on_elyByButton_clicked()
{
    completeSignIn(ElyByLoginDialog::newAccount(wizard()));
}

void LoginWizardPage::on_offlineButton_clicked()
{
    ChooseOfflineNameDialog dialog(tr("Please enter your desired username to add your offline account."), wizard());
    if (dialog.exec() != QDialog::Accepted)
        return;
    auto account = MinecraftAccount::createOffline(dialog.getUsername());
    account->login()->start();
    completeSignIn(account);
}

void LoginWizardPage::on_customButton_clicked()
{
    completeSignIn(ElyByLoginDialog::newAccount(wizard(), {}, true));
}

void LoginWizardPage::completeSignIn(const MinecraftAccountPtr& account)
{
    if (!account)
        return;
    APPLICATION->accounts()->addAccount(account);
    APPLICATION->accounts()->setDefaultAccount(account);
    if (wizard()->currentId() == wizard()->pageIds().last())
        wizard()->accept();
    else
        wizard()->next();
}
