#ifndef PASSWORDCHANGEDIALOG_H
#define PASSWORDCHANGEDIALOG_H

// ---------------------------------------------------------------------
// Самостоятельная смена пароля текущим пользователем.
// Проверяет текущий пароль, минимальную длину по password_policy и
// повтор нового пароля; сохраняет новый пароль только в виде PBKDF2.
// ---------------------------------------------------------------------

#include <QDialog>

class QDialogButtonBox;
class QLabel;
class QLineEdit;

class ChangePasswordDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ChangePasswordDialog(QWidget *parent = nullptr);

private slots:
    void validate();
    void onAccept();

private:
    QLineEdit *m_currentPassword = nullptr;
    QLineEdit *m_newPassword = nullptr;
    QLineEdit *m_confirmPassword = nullptr;
    QLabel *m_hintLabel = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};

#endif // PASSWORDCHANGEDIALOG_H
