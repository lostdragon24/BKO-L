#ifndef LOGINDIALOG_H
#define LOGINDIALOG_H

#include <QDialog>
#include <QSqlDatabase>
#include <QStringList>
#include "database/databasemanager.h"

QT_BEGIN_NAMESPACE
namespace Ui { class LoginDialog; }
QT_END_NAMESPACE

class LoginDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LoginDialog(QWidget *parent = nullptr);
    ~LoginDialog();
    
    // Получение параметров подключения
    QString getDbType() const;
    QString getHost() const;
    int getPort() const;
    QString getDatabaseName() const;
    QString getUsername() const;
    QString getUserPassword() const;
    DatabaseManager::TlsMode getTlsMode() const;

    /** Первый запуск MySQL: создать базу (при праве CREATE) и схему
     *  (нужны права DDL). */
    bool shouldInitSchema() const;
    bool shouldRememberPassword() const;
    
    // Данные аутентификации
    QString getLogin() const;
    QString getAuthPassword() const;
    
    // Установка пути по умолчанию
    void setDefaultDatabasePath(const QString &path);

public:
    /** Этап 18 (user п.6): последний выбор сохраняем в QSettings при
     *  подтверждении диалога (переопределён публичный QDialog::accept,
     *  как у любого QDialog - OK-кнопка может вызывать извне). */
    void accept() override;

private slots:
    void onDbTypeChanged(int index);
    void onTestConnection();
    void validateInputs();
    void onBrowseClicked();

private:
    void loadUsersFromDb(const QString &dbPath);  // список + последний юзер
    void loadMySqlUsers();                        // активные users из MySQL
    void applyUserLogins(const QStringList &logins);
    void fillDbFilesCombo(const QString &defaultPath); // скан *.db каталогов
    void loadMySqlSettings();
    void saveMySqlSettings();
    void loadMySqlPassword();
    Ui::LoginDialog *ui;
};

#endif // LOGINDIALOG_H
