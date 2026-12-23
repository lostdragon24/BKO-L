#include "usereditdialog.h"
#include "passwordpolicy.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "database/db_utils.h"
#include "database/databasemanager.h"

UserEditDialog::UserEditDialog(QWidget *parent)
    : QDialog(parent)
{
    m_editing = false;
    buildUi();
    setWindowTitle(QStringLiteral("Новый пользователь"));
}

UserEditDialog::UserEditDialog(const QVariantMap &user, QWidget *parent)
    : QDialog(parent)
{
    m_editing = true;
    m_id = user.value(QStringLiteral("id")).toString();
    buildUi();

    setWindowTitle(QStringLiteral("Редактирование пользователя"));
    m_login->setText(user.value(QStringLiteral("login")).toString());
    m_fullName->setText(user.value(QStringLiteral("full_name")).toString());
    m_isAdmin->setChecked(user.value(QStringLiteral("is_admin")).toBool());
    m_isActive->setChecked(user.value(QStringLiteral("is_active")).toBool());

    // Пароль при правке не показываем: пустое поле = оставить текущий.
    m_password->setPlaceholderText(QStringLiteral("Оставьте пустым, чтобы не менять"));
    m_password2->setPlaceholderText(QStringLiteral("Оставьте пустым, чтобы не менять"));
    validate();
}

void UserEditDialog::buildUi()
{
    QVBoxLayout *root = new QVBoxLayout(this);

    QFormLayout *form = new QFormLayout();

    m_login = new QLineEdit(this);
    m_login->setObjectName(QStringLiteral("userLoginEdit"));
    m_login->setPlaceholderText(QStringLiteral("Логин для входа"));
    form->addRow(QStringLiteral("Логин:"), m_login);

    m_fullName = new QLineEdit(this);
    m_fullName->setObjectName(QStringLiteral("userFullNameEdit"));
    m_fullName->setPlaceholderText(QStringLiteral("Фамилия Имя Отчество"));
    form->addRow(QStringLiteral("ФИО:"), m_fullName);

    m_password = new QLineEdit(this);
    m_password->setObjectName(QStringLiteral("userPasswordEdit"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(
        QStringLiteral("Не менее %1 символов").arg(security::passwordMinLength()));
    form->addRow(QStringLiteral("Пароль:"), m_password);

    m_password2 = new QLineEdit(this);
    m_password2->setObjectName(QStringLiteral("userPassword2Edit"));
    m_password2->setEchoMode(QLineEdit::Password);
    m_password2->setPlaceholderText(QStringLiteral("Повторите пароль"));
    form->addRow(QStringLiteral("Повтор пароля:"), m_password2);

    m_isAdmin = new QCheckBox(QStringLiteral("Администратор (все права)"), this);
    m_isAdmin->setObjectName(QStringLiteral("userIsAdminCheck"));
    form->addRow(QString(), m_isAdmin);

    m_isActive = new QCheckBox(QStringLiteral("Учётная запись активна"), this);
    m_isActive->setObjectName(QStringLiteral("userIsActiveCheck"));
    m_isActive->setChecked(true);
    form->addRow(QString(), m_isActive);

    root->addLayout(form);

    m_lockNote = new QLabel(this);
    m_lockNote->setWordWrap(true);
    m_lockNote->setStyleSheet(QStringLiteral("color: #a05000;"));
    m_lockNote->setVisible(false);
    root->addWidget(m_lockNote);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Сохранить"));
    m_buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    root->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &UserEditDialog::onAccept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_login, &QLineEdit::textChanged, this, &UserEditDialog::validate);
    connect(m_password, &QLineEdit::textChanged, this, &UserEditDialog::validate);
    connect(m_password2, &QLineEdit::textChanged, this, &UserEditDialog::validate);

    validate();
}

int UserEditDialog::minPasswordLength() const
{
    return security::passwordMinLength();
}

void UserEditDialog::validate()
{
    bool ok = !m_login->text().trimmed().isEmpty();

    const QString pwd = m_password->text();
    if (!m_editing || !pwd.isEmpty()) {
        // При создании пароль обязателен, при правке - только если введён.
        ok = ok && !pwd.isEmpty() && pwd.size() >= minPasswordLength();
        ok = ok && pwd == m_password2->text();
    }

    if (m_buttons)
        m_buttons->button(QDialogButtonBox::Ok)->setEnabled(ok);
}

void UserEditDialog::onAccept()
{
    const QString login = m_login->text().trimmed();

    if (login.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Укажите логин пользователя."));
        m_login->setFocus();
        return;
    }

    // Логин должен быть уникальным (кроме текущего пользователя).
    const int duplicates = dbu::scalar(
        QStringLiteral("SELECT COUNT(*) FROM users WHERE login = ? AND id <> ?"),
        { login, m_id }).toInt();
    if (duplicates > 0) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Пользователь с логином <b>%1</b> уже существует.").arg(login));
        m_login->setFocus();
        return;
    }

    const QString pwd = m_password->text();
    if (!m_editing || !pwd.isEmpty()) {
        if (pwd.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                                 QStringLiteral("Пароль обязателен при создании пользователя."));
            m_password->setFocus();
            return;
        }
        if (pwd.size() < minPasswordLength()) {
            QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                                 QStringLiteral("Пароль должен содержать не менее %1 символов.")
                                     .arg(minPasswordLength()));
            m_password->setFocus();
            return;
        }
        if (pwd != m_password2->text()) {
            QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                                 QStringLiteral("Пароли не совпадают."));
            m_password2->setFocus();
            return;
        }
    }

    accept();
}

QString UserEditDialog::login() const
{
    return m_login->text().trimmed();
}

QString UserEditDialog::fullName() const
{
    return m_fullName->text().trimmed();
}

QString UserEditDialog::password() const
{
    return m_password->text();
}

bool UserEditDialog::isAdmin() const
{
    return m_isAdmin->isChecked();
}

bool UserEditDialog::isActive() const
{
    return m_isActive->isChecked();
}

void UserEditDialog::setLockedAsLastAdmin(bool locked)
{
    if (!locked)
        return;

    m_isAdmin->setChecked(true);
    m_isActive->setChecked(true);
    m_isAdmin->setEnabled(false);
    m_isActive->setEnabled(false);

    m_lockNote->setText(QStringLiteral(
        "Это последний активный администратор: нельзя снять права "
        "администратора или отключить учётную запись."));
    m_lockNote->setVisible(true);
}
