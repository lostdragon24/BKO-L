#ifndef USERSDIALOG_H
#define USERSDIALOG_H

// ---------------------------------------------------------------------
// Модуль безопасности: пользователи, права, журнал действий, настройки.
// Заменяет legacy frmSetup.vb (пользователи и флаги доступа) и
// frmLOG.vb (журналы), используя канонические таблицы:
//   users, user_permissions, action_log, app_config.
// ---------------------------------------------------------------------

#include <QDialog>
#include <QMap>
#include <QVariantList>

class QTableWidget;
class QComboBox;
class QCheckBox;
class QDateEdit;
class QLineEdit;
class QPushButton;
class QLabel;

class UsersDialog : public QDialog
{
    Q_OBJECT

public:
    explicit UsersDialog(QWidget *parent = nullptr);

private slots:
    // Вкладка 'Пользователи'
    void reloadUsers();
    void onUserSelectionChanged();
    void onAddUser();
    void onEditUser();
    void onDeleteUser();

    // Вкладка 'Права'
    void reloadPermissionsForCurrentUser();
    void savePermissions();

    // Вкладка 'Журнал действий'
    void reloadLog();
    void exportLogCsv();
    void clearLog();

    // Вкладка 'Настройки'
    void reloadConfig();
    void saveConfig();

private:
    QWidget *buildUsersTab();
    QWidget *buildPermissionsTab();
    QWidget *buildLogTab();
    QWidget *buildConfigTab();

    QString selectedUserId() const;
    QString selectedUserLogin() const;
    int activeAdminCount() const;
    bool isLastActiveAdmin(const QString &userId) const;
    void syncPermissionUserCombo(const QString &userId);

    void buildLogQuery(QString &sql, QVariantList &binds) const;
    QList<QVariantList> fetchLogRows() const;

    // Вкладка 'Пользователи'
    QTableWidget *m_usersTable = nullptr;
    QPushButton *m_editBtn = nullptr;
    QPushButton *m_deleteBtn = nullptr;

    // Вкладка 'Права'
    QComboBox *m_permUserCombo = nullptr;
    QMap<QString, QCheckBox *> m_permChecks;
    QLabel *m_permAdminNote = nullptr;
    QPushButton *m_permSaveBtn = nullptr;
    bool m_loadingPermissions = false;

    // Вкладка 'Журнал действий'
    QTableWidget *m_logTable = nullptr;
    QComboBox *m_logUserFilter = nullptr;
    QDateEdit *m_logFrom = nullptr;
    QDateEdit *m_logTo = nullptr;
    QLineEdit *m_logSearch = nullptr;

    // Вкладка 'Настройки'
    QTableWidget *m_configTable = nullptr;
};

#endif // USERSDIALOG_H
