#ifndef SECURITY_H
#define SECURITY_H

#include <QDialog>
#include <QStringList>

class QTableWidget;
class QComboBox;
class QLineEdit;
class QCheckBox;
class QDateEdit;
class QGridLayout;
class QTabWidget;
class QListWidget;

/**
 * Управление пользователями, правами доступа и журналом действий
 * (аналог legacy frmSetup + frmLOG + MOD_DSP).
 */
class UsersDialog : public QDialog
{
    Q_OBJECT
public:
    explicit UsersDialog(QWidget *parent = nullptr);

private slots:
    void loadUsers();
    void addUser();
    void editUser();
    void deleteUser();
    void onUserSelectionChanged();
    void savePermissions();
    void loadAuditLog();
    void clearAuditLog();
    void exportAuditLog();
    void saveSettings();

private:
    void setupUi();
    QWidget *createUsersTab();
    QWidget *createPermissionsTab();
    QWidget *createAuditTab();
    QWidget *createSettingsTab();

    QString selectedUserId() const;
    QStringList knownPermissions() const;

private:
    QTabWidget* m_tabs = nullptr;

    // Пользователи
    QTableWidget* m_usersTable = nullptr;

    // Права
    QComboBox* m_permUserCombo = nullptr;
    QListWidget* m_permList = nullptr;

    // Журнал
    QTableWidget* m_logTable = nullptr;
    QComboBox* m_logUserCombo = nullptr;
    QLineEdit* m_logSearch = nullptr;
    QDateEdit* m_logFrom = nullptr;
    QDateEdit* m_logTo = nullptr;
    QCheckBox* m_logPeriod = nullptr;

    // Настройки
    QTableWidget* m_settingsTable = nullptr;
};

#endif // SECURITY_H
