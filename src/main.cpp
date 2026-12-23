#include <QApplication>
#include <QMessageBox>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QStyleFactory>
#include <QTextStream>
#include <cstdio>

#include "database/databasemanager.h"
#include "dialogs/logindialog.h"
#include "mainwindow/mainwindow.h"
#include "database/dbquery.h"

// Проверка учётных данных пользователя в таблице users.
static bool authenticate(const QString& login, const QString& password, QString* errorOut)
{
    DatabaseManager& db = DatabaseManager::instance();

    DbQuery query = db.exec(
        "SELECT id, login, password_hash, full_name, is_admin, is_active "
        "FROM users WHERE login = ?", {login});

    if (query.lastError().isValid()) {
        if (errorOut) *errorOut = query.lastError().text();
        return false;
    }
    if (!query.next()) {
        if (errorOut) *errorOut = "Пользователь не найден.";
        return false;
    }

    const bool active = query.value(5).toBool();
    if (!active) {
        if (errorOut) *errorOut = "Учётная запись отключена.";
        return false;
    }

    const QString storedHash = query.value(2).toString();
    bool needsRehash = false;
    const bool ok = DatabaseManager::verifyPassword(password, storedHash,
                                                    &needsRehash);

    // Старые SHA-256/MD5 заменяем на PBKDF2 после успешного входа.
    if (ok && needsRehash) {
        db.exec("UPDATE users SET password_hash = ? WHERE id = ?",
                {DatabaseManager::hashPassword(password), query.value(0).toString()});
    }
    if (!ok) {
        if (errorOut) *errorOut = "Неверный пароль.";
        return false;
    }

    db.setCurrentUser(query.value(0).toString(),
                      query.value(1).toString(),
                      query.value(4).toBool());
    return true;
}

int main(int argc, char *argv[])
{
    // Служебные режимы инициализации не требуют графического экрана
    // (сервер, SSH, CI).
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--init-db")
            || arg == QLatin1String("--init-mysql")) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            break;
        }
    }

    QApplication app(argc, argv);

    // Отдельное имя конфигурации, чтобы MySQL-вариант и оригинальная
    // SQLite-версия не перезаписывали настройки друг друга.
    QCoreApplication::setApplicationName("basecomp2");
    QCoreApplication::setOrganizationName("Squee&Dragon");
    QCoreApplication::setOrganizationDomain("https://bko.shatki.info");
    QCoreApplication::setApplicationVersion("2.0.0.b.2");

    app.setWindowIcon(QIcon(":/sql/icon.png"));

    app.setStyle(QStyleFactory::create("Fusion"));

    QDir::setCurrent(QCoreApplication::applicationDirPath());

    // Служебный режим для CI/администраторов: создать/проверить БД без GUI.
    const QStringList args = app.arguments();
    const int initIdx = args.indexOf("--init-db");
    if (initIdx >= 0 && initIdx + 1 < args.size()) {
        const QString path = args.at(initIdx + 1);
        // Каталог размещения может ещё не существовать (CI, свежий /opt).
        const QString parentDir = QFileInfo(path).absolutePath();
        if (!parentDir.isEmpty() && !QDir(parentDir).exists())
            QDir().mkpath(parentDir);
        DatabaseManager& db = DatabaseManager::instance();
        if (!db.connectSQLite(path)) {
            qCritical() << "DB connect failed:" << db.lastError();
            return 1;
        }
        if (!db.initializeDatabase()) {
            qCritical() << "DB init failed:" << db.lastError();
            return 1;
        }
        if (!db.ensureAdminUser()) {
            qCritical() << "Admin user failed:" << db.lastError();
            return 1;
        }
        qInfo() << "Database initialized:" << path
                << "schema version:" << db.schemaVersion();
        return 0;
    }

    // Служебный режим администратора MySQL: создать схему baseline 35 и
    // пользователя admin. Пароль БД берётся из stdin (--password-stdin)
    // или переменной BKO_MYSQL_PASSWORD, чтобы не попадать в историю команд.
    // Пример:
    //   basekomp2 --init-mysql --host db --db bko --user bko_admin
    //             --tls required --password-stdin
    if (args.contains("--init-mysql")) {
        auto argValue = [&args](const QString& name, const QString& def = QString()) {
            const int i = args.indexOf(name);
            if (i >= 0 && i + 1 < args.size())
                return args.at(i + 1);
            return def;
        };
        const QString host = argValue("--host", QStringLiteral("localhost"));
        const int port = argValue("--port", QStringLiteral("3306")).toInt();
        const QString dbName = argValue("--db");
        const QString user = argValue("--user");
        const QString tlsName = argValue("--tls", QStringLiteral("preferred"));

        QString password = qEnvironmentVariable("BKO_MYSQL_PASSWORD");
        if (args.contains("--password-stdin")) {
            QTextStream input(stdin);
            password = input.readLine();
        }
        if (dbName.isEmpty() || user.isEmpty() || password.isEmpty()) {
            qCritical() << "Usage: basekomp2 --init-mysql --host H --port P"
                           " --db NAME --user ADMIN [--tls preferred|required|"
                           "verify_ca|verify_identity|disabled] --password-stdin";
            return 1;
        }

        DatabaseManager& db = DatabaseManager::instance();
        const DatabaseManager::TlsMode tlsMode =
            DatabaseManager::tlsModeFromName(tlsName);
        QString dbError;
        if (!db.ensureMySQLDatabase(host, port, dbName, user, password,
                                    tlsMode, &dbError)) {
            qCritical().noquote() << "MySQL database prepare failed:" << dbError;
            return 1;
        }
        if (!db.connectMySQL(host, port, dbName, user, password, tlsMode)) {
            qCritical() << "MySQL connect failed:" << db.lastError();
            return 1;
        }
        if (!db.initializeDatabase()) {
            qCritical() << "MySQL init failed:" << db.lastError();
            return 1;
        }
        if (!db.ensureAdminUser()) {
            qCritical() << "Admin user failed:" << db.lastError();
            return 1;
        }
        qInfo() << "MySQL database initialized:" << host << port << dbName
                << "schema version:" << db.schemaVersion();
        return 0;
    }

   // QString configPath = QDir::currentPath() + "/database";
    QString configPath = QDir::homePath() + "/basekomp2/database";
    QDir configDir(configPath);
    if (!configDir.exists())
        configDir.mkpath(".");

    QString defaultDbPath = configPath + "/basekomp.db";

    DatabaseManager& dbManager = DatabaseManager::instance();

    LoginDialog loginDialog;

    loginDialog.setDefaultDatabasePath(defaultDbPath);

    if (loginDialog.exec() != QDialog::Accepted)
        return 0;

    const QString dbType = loginDialog.getDbType();
    const QString host = loginDialog.getHost();
    const int port = loginDialog.getPort();
    const QString dbName = loginDialog.getDatabaseName();
    const QString username = loginDialog.getUsername();
    const QString password = loginDialog.getUserPassword();

    bool connected = false;
    if (dbType == "SQLite")
        connected = dbManager.connectSQLite(dbName);
    else if (dbType == "MySQL") {
        // Первый запуск администратора: галочка разрешает создать саму
        // базу, если её ещё нет. Для существующей базы метод ничего
        // не меняет; при отсутствии права CREATE возвращает понятную
        // ошибку.
        if (loginDialog.shouldInitSchema()) {
            QString dbError;
            if (!dbManager.ensureMySQLDatabase(host, port, dbName, username,
                                               password, loginDialog.getTlsMode(),
                                               &dbError)) {
                QMessageBox::critical(nullptr, "База данных MySQL",
                    "Не удалось подготовить базу данных:\n\n" + dbError);
                return 1;
            }
        }
        connected = dbManager.connectMySQL(host, port, dbName, username, password,
                                           loginDialog.getTlsMode());
    } else if (dbType == "PostgreSQL")
        connected = dbManager.connectPostgreSQL(host, port, dbName, username, password);

    if (!connected) {
        QMessageBox::critical(nullptr, "Ошибка",
            "Не удалось подключиться к базе данных:\n" + dbManager.lastError());
        return 1;
    }

    // Клиент не создаёт и не мигрирует общую схему MySQL: это делает
    // администратор БД отдельным запуском (галочка "Создать базу и схему").
    if (dbType == "MySQL" && !dbManager.schemaExists()
        && !loginDialog.shouldInitSchema()) {
        QMessageBox::critical(nullptr, "База не инициализирована",
            "В базе MySQL ещё нет схемы приложения.\n\n"
            "Первый запуск выполняет администратор БД: подключитесь "
            "учётной записью с правами DDL и включите "
            "Создать базу и схему (первый запуск). После этого рабочие "
            "пользователи подключаются без прав изменения схемы.");
        return 1;
    }

    if (!dbManager.initializeDatabase()) {
        QMessageBox::critical(nullptr, "Ошибка",
            "Не удалось инициализировать базу данных:\n" + dbManager.lastError());
        return 1;
    }

    if (!dbManager.ensureAdminUser()) {
        QMessageBox::warning(nullptr, "Предупреждение",
            "Не удалось создать пользователя admin.");
    }

    // Аутентификация пользователя по логину/паролю из диалога входа.
    QString authError;
    if (!authenticate(loginDialog.getLogin(), loginDialog.getAuthPassword(), &authError)) {
        QMessageBox::critical(nullptr, "Ошибка входа",
            QString("Не удалось войти в систему.\n\n%1\n\n"
                    "По умолчанию: логин admin, пароль admin.").arg(authError));
        return 2;
    }

    // Этап 21 (доработка п.3): последний вошедший пользователь -
    // предвыберется в окне входа при следующем старте (как в БКО).
    dbManager.setConfigValue("last_login", loginDialog.getLogin());

    dbManager.logAction("login", "users", dbManager.currentUserId(),
                        QString("Вход пользователя %1").arg(dbManager.currentUserLogin()));

    MainWindow mainWindow;
    mainWindow.show();

    const int rc = app.exec();
    dbManager.logAction("logout", "users", dbManager.currentUserId(), "Выход пользователя");
    return rc;
}
