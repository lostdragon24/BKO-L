#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <QObject>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QString>
#include <QVariant>
#include <QUuid>
#include <QDebug>
#include "database/dbquery.h"

/**
 * Менеджер базы данных (Singleton).
 *
 * Отвечает за подключение, инициализацию схемы (каноническая модель SQLite),
 * совместимые представления BKO и начальные данные.
 */
class DatabaseManager : public QObject
{
    Q_OBJECT

public:
    static DatabaseManager& instance();

    // --- Подключение ---
    enum class TlsMode {
        Disabled,
        Preferred,
        Required,
        VerifyCa,
        VerifyIdentity
    };

    bool connectSQLite(const QString& databasePath);
    bool connectMySQL(const QString& host, int port,
                      const QString& dbName,
                      const QString& username,
                      const QString& password,
                      TlsMode tls = TlsMode::Preferred);
    /** Первый запуск MySQL: создать базу, если её ещё нет.
     *  Нужно право CREATE; при его отсутствии возвращает понятную
     *  ошибку в errorOut. Существующую базу не изменяет. */
    bool ensureMySQLDatabase(const QString& host, int port,
                             const QString& dbName,
                             const QString& username,
                             const QString& password,
                             TlsMode tls = TlsMode::Preferred,
                             QString* errorOut = nullptr,
                             bool* createdOut = nullptr);
    bool connectPostgreSQL(const QString& host, int port,
                           const QString& dbName,
                           const QString& username,
                           const QString& password);

    bool isConnected() const;
    bool isMySQL() const;
    bool schemaExists() const;
    QString lastError() const;
    QSqlDatabase database() const { return m_db; }
    QString currentDatabasePath() const { return m_dbPath; }
    QString backendName() const;

    // Inline: эти преобразования нужны окну входа и без полной
    // линковки DatabaseManager (например, в SQLite-смоуках).
    static QString mysqlConnectOptions(TlsMode tls, int connectTimeoutSec = 10,
                                       int ioTimeoutSec = 60)
    {
        QString options = QStringLiteral(
            "MYSQL_OPT_CONNECT_TIMEOUT=%1;"
            "MYSQL_OPT_READ_TIMEOUT=%2;"
            "MYSQL_OPT_WRITE_TIMEOUT=%2")
            .arg(connectTimeoutSec).arg(ioTimeoutSec);
        if (tls != TlsMode::Disabled)
            options += QStringLiteral(";MYSQL_OPT_SSL_MODE=") + tlsModeName(tls);
        return options;
    }

    static QString tlsModeName(TlsMode mode)
    {
        switch (mode) {
        case TlsMode::Disabled:       return QStringLiteral("SSL_MODE_DISABLED");
        case TlsMode::Required:       return QStringLiteral("SSL_MODE_REQUIRED");
        case TlsMode::VerifyCa:       return QStringLiteral("SSL_MODE_VERIFY_CA");
        case TlsMode::VerifyIdentity: return QStringLiteral("SSL_MODE_VERIFY_IDENTITY");
        case TlsMode::Preferred:
        default:                      return QStringLiteral("SSL_MODE_PREFERRED");
        }
    }

    static TlsMode tlsModeFromName(const QString& name)
    {
        const QString value = name.trimmed().toUpper();
        if (value == QLatin1String("SSL_MODE_DISABLED")
            || value == QLatin1String("DISABLED"))
            return TlsMode::Disabled;
        if (value == QLatin1String("SSL_MODE_REQUIRED")
            || value == QLatin1String("REQUIRED"))
            return TlsMode::Required;
        if (value == QLatin1String("SSL_MODE_VERIFY_CA")
            || value == QLatin1String("VERIFY_CA"))
            return TlsMode::VerifyCa;
        if (value == QLatin1String("SSL_MODE_VERIFY_IDENTITY")
            || value == QLatin1String("VERIFY_IDENTITY"))
            return TlsMode::VerifyIdentity;
        return TlsMode::Preferred;
    }

    // --- Инициализация ---
    bool initializeDatabase();     // создаёт схему, представления и seed
    bool ensureAdminUser();
    QString schemaVersion() const;

    // --- Утилиты ---
    static QString generateUuid() {
        return QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    /** Новый пароль: PBKDF2-HMAC-SHA256 со случайной солью. */
    static QString hashPassword(const QString& password);

    /** Проверить пароль. Понимает PBKDF2, старые SHA-256 и MD5.
     *  needsRehash=true, если хеш надо заменить на актуальный PBKDF2. */
    static bool verifyPassword(const QString& password,
                               const QString& storedHash,
                               bool* needsRehash = nullptr);

    /** Выполнить несколько SQL-инструкций, разделённых точкой с запятой. */
    bool executeScript(const QString& sql, QString* errorOut = nullptr);

    /** Удобный помощник: выполнить один запрос. */
    DbQuery exec(const QString& sql, const QVariantList& bindings = {}) const;

    bool tableExists(const QString& tableName) const;
    bool viewExists(const QString& viewName) const;
    bool columnExists(const QString& tableName, const QString& columnName) const;

    // --- Конфигурация / журнал ---
    QString configValue(const QString& key, const QString& def = QString()) const;
    bool setConfigValue(const QString& key, const QString& value);

    void logAction(const QString& action,
                   const QString& entityType = QString(),
                   const QString& entityId = QString(),
                   const QString& details = QString());

    // --- Текущий пользователь ---
    void setCurrentUser(const QString& id, const QString& login, bool isAdmin);
    QString currentUserId() const { return m_userId; }
    QString currentUserLogin() const { return m_userLogin; }
    bool isAdmin() const { return m_isAdmin; }

    /** Права доступа: admin имеет все права. */
    bool hasPermission(const QString& key) const;

    /** Сбросить кэш прав (после изменения user_permissions). */
    void invalidatePermissionCache();

private:
    void reloadPermissionCache() const;
    explicit DatabaseManager(QObject *parent = nullptr);
    ~DatabaseManager();
    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    // Этап 18: чтение SQL-скриптов из ресурсов убрано (база создаётся
    // в коде - baseschema.h).
    bool seedIfEmpty();
    bool initializeMySQLDatabase();
    bool ensureMySqlTriggers(bool requireAll, QString* errorOut);
    void resetConnection(const QString& driver);

private:
    QSqlDatabase m_db;
    mutable QString m_lastError;
    QString m_dbPath;
    bool m_connected;

    QString m_userId;
    QString m_userLogin;
    bool m_isAdmin;

    // Права читаются один раз при входе: hasPermission() вызывается
    // десятки раз при построении карточки, и каждый запрос к удалённой
    // БД стоил бы полный network round-trip.
    mutable QSet<QString> m_permissionCache;
    mutable bool m_permissionCacheLoaded = false;
};

#endif // DATABASEMANAGER_H
