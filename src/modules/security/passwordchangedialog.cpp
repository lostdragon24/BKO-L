#include "passwordchangedialog.h"
#include "passwordpolicy.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "database/db_utils.h"
#include "database/databasemanager.h"

ChangePasswordDialog::ChangePasswordDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Смена пароля"));

    auto *root = new QVBoxLayout(this);
    auto *form = new QFormLayout();

    m_currentPassword = new QLineEdit(this);
    m_currentPassword->setObjectName(QStringLiteral("currentPasswordEdit"));
    m_currentPassword->setEchoMode(QLineEdit::Password);
    m_currentPassword->setPlaceholderText(QStringLiteral("Введите текущий пароль"));
    form->addRow(QStringLiteral("Текущий пароль:"), m_currentPassword);

    m_newPassword = new QLineEdit(this);
    m_newPassword->setObjectName(QStringLiteral("newPasswordEdit"));
    m_newPassword->setEchoMode(QLineEdit::Password);
    m_newPassword->setPlaceholderText(
        QStringLiteral("Не менее %1 символов").arg(security::passwordMinLength()));
    form->addRow(QStringLiteral("Новый пароль:"), m_newPassword);

    m_confirmPassword = new QLineEdit(this);
    m_confirmPassword->setObjectName(QStringLiteral("confirmPasswordEdit"));
    m_confirmPassword->setEchoMode(QLineEdit::Password);
    m_confirmPassword->setPlaceholderText(QStringLiteral("Повторите новый пароль"));
    form->addRow(QStringLiteral("Повтор нового пароля:"), m_confirmPassword);

    root->addLayout(form);

    m_hintLabel = new QLabel(
        QStringLiteral("Минимальная длина пароля: %1 символов.")
            .arg(security::passwordMinLength()), this);
    m_hintLabel->setWordWrap(true);
    root->addWidget(m_hintLabel);

    m_buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(
        QStringLiteral("Сменить пароль"));
    m_buttons->button(QDialogButtonBox::Ok)->setObjectName(
        QStringLiteral("changePasswordOkButton"));
    m_buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    root->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted,
            this, &ChangePasswordDialog::onAccept);
    connect(m_buttons, &QDialogButtonBox::rejected,
            this, &QDialog::reject);
    connect(m_currentPassword, &QLineEdit::textChanged,
            this, &ChangePasswordDialog::validate);
    connect(m_newPassword, &QLineEdit::textChanged,
            this, &ChangePasswordDialog::validate);
    connect(m_confirmPassword, &QLineEdit::textChanged,
            this, &ChangePasswordDialog::validate);

    validate();
}

void ChangePasswordDialog::validate()
{
    const int minLength = security::passwordMinLength();
    const QString current = m_currentPassword->text();
    const QString password = m_newPassword->text();
    const QString confirm = m_confirmPassword->text();
    const bool ok = !current.isEmpty()
                    && !password.isEmpty()
                    && password.size() >= minLength
                    && password == confirm;

    if (m_buttons)
        m_buttons->button(QDialogButtonBox::Ok)->setEnabled(ok);
}

void ChangePasswordDialog::onAccept()
{
    DatabaseManager &db = DatabaseManager::instance();
    const QString userId = db.currentUserId();
    if (userId.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Смена пароля"),
                             QStringLiteral("Не удалось определить текущего пользователя."));
        return;
    }

    const QString current = m_currentPassword->text();
    if (current.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Введите текущий пароль."));
        m_currentPassword->setFocus();
        return;
    }

    const QString storedHash = dbu::scalar(
        QStringLiteral("SELECT password_hash FROM users WHERE id = ?"),
        {userId}).toString();
    if (storedHash.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Смена пароля"),
                             QStringLiteral("Не удалось прочитать данные пользователя."));
        return;
    }
    if (!DatabaseManager::verifyPassword(current, storedHash)) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Неверный текущий пароль."));
        m_currentPassword->setFocus();
        m_currentPassword->selectAll();
        return;
    }

    const int minLength = security::passwordMinLength();
    const QString password = m_newPassword->text();
    if (password.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Введите новый пароль."));
        m_newPassword->setFocus();
        return;
    }
    if (password.size() < minLength) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Пароль должен содержать не менее %1 символов.")
                                 .arg(minLength));
        m_newPassword->setFocus();
        return;
    }
    if (password != m_confirmPassword->text()) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Новые пароли не совпадают."));
        m_confirmPassword->setFocus();
        return;
    }

    const QString hash = DatabaseManager::hashPassword(password);
    if (!dbu::execute(
            QStringLiteral("UPDATE users SET password_hash = ?, "
                           "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
            {hash, userId})) {
        QMessageBox::critical(this, QStringLiteral("Смена пароля"),
                              QStringLiteral("Не удалось сохранить новый пароль."));
        return;
    }

    db.logAction(QStringLiteral("change_password"), QStringLiteral("users"),
                 userId, db.currentUserLogin());
    QMessageBox::information(this, QStringLiteral("Смена пароля"),
                             QStringLiteral("Пароль успешно изменён."));
    accept();
}
