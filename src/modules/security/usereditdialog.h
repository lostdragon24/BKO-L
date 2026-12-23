#ifndef USEREDITDIALOG_H
#define USEREDITDIALOG_H

// ---------------------------------------------------------------------
// Диалог создания / редактирования пользователя.
// Поля: логин, ФИО, пароль (при правке пустое поле = не менять),
//       флаги is_admin и is_active.
// ---------------------------------------------------------------------

#include <QDialog>
#include <QVariantMap>

class QLineEdit;
class QCheckBox;
class QLabel;
class QDialogButtonBox;

class UserEditDialog : public QDialog
{
    Q_OBJECT

public:
    // Создание нового пользователя.
    explicit UserEditDialog(QWidget *parent = nullptr);

    // Редактирование существующего пользователя (по данным строки таблицы).
    explicit UserEditDialog(const QVariantMap &user, QWidget *parent = nullptr);

    QString userId() const { return m_id; }
    QString login() const;
    QString fullName() const;
    QString password() const;   // пустая строка означает 'не менять'
    bool isAdmin() const;
    bool isActive() const;

    /**
     * Запретить снятие прав администратора и отключение учётной записи.
     * Применяется для последнего активного администратора.
     */
    void setLockedAsLastAdmin(bool locked);

private slots:
    void onAccept();

private:
    void buildUi();
    void validate();
    int minPasswordLength() const;

    QLineEdit *m_login = nullptr;
    QLineEdit *m_fullName = nullptr;
    QLineEdit *m_password = nullptr;
    QLineEdit *m_password2 = nullptr;
    QCheckBox *m_isAdmin = nullptr;
    QCheckBox *m_isActive = nullptr;
    QLabel *m_lockNote = nullptr;
    QDialogButtonBox *m_buttons = nullptr;

    QString m_id;           // пусто при создании
    bool m_editing = false;
};

#endif // USEREDITDIALOG_H
