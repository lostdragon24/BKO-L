#include "databasemanager.h"
#include "migrations.h"
#include "baseschema.h"
#include "baseline_schema.h"
#include "baseline_schema_mysql.h"
#include "sqldialect.h"
#include <QDebug>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QSqlError>
#include <QSqlDriver>
#include <QSqlField>
#include <QCryptographicHash>
#include <QFile>
#include <QTextStream>
#include <QDir>
#include <QRegularExpression>
#include <QStringList>
#include <QHash>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include "database/dbquery.h"

namespace {

// PBKDF2-HMAC-SHA256 для паролей пользователей. Старые хеши SHA-256/MD5
// продолжают приниматься при входе и заменяются на PBKDF2 после успешной
// проверки (см. verifyPassword()).
constexpr int kPasswordIterations = 210000;
constexpr int kPasswordSaltBytes = 16;
constexpr int kPasswordKeyBytes = 32;
const char kPasswordPrefix[] = "pbkdf2-sha256";

QByteArray hmacSha256(const QByteArray &key, const QByteArray &data)
{
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256, key);
    mac.addData(data);
    return mac.result();
}

QByteArray pbkdf2Sha256(const QByteArray &password, const QByteArray &salt,
                        int iterations, int keyBytes)
{
    QByteArray result;
    result.reserve(keyBytes);
    for (quint32 block = 1; result.size() < keyBytes; ++block) {
        QByteArray blockSalt = salt;
        blockSalt.append(char((block >> 24) & 0xff));
        blockSalt.append(char((block >> 16) & 0xff));
        blockSalt.append(char((block >> 8) & 0xff));
        blockSalt.append(char(block & 0xff));

        QByteArray u = hmacSha256(password, blockSalt);
        QByteArray t = u;
        for (int i = 1; i < iterations; ++i) {
            u = hmacSha256(password, u);
            for (int j = 0; j < t.size(); ++j)
                t[j] = static_cast<char>(t.at(j) ^ u.at(j));
        }
        result.append(t);
    }
    return result.left(keyBytes);
}

bool constantTimeEquals(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size())
        return false;
    volatile unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i)
        diff = static_cast<unsigned char>(diff
               | static_cast<unsigned char>(a.at(i) ^ b.at(i)));
    return diff == 0;
}

// Подстановка значений в ?-плейсхолдеры для прямого (неподготовленного)
// запроса MySQL. QMYSQL для prepared statement делает 4 сетевых round-trip
// (Prepare+Execute+Reset+Close), что при удалённой БД заметно медленнее
// одного прямого запроса. Значения экранируются драйвером.
QString formatSqlLiteral(const QSqlDriver* driver, const QVariant& value)
{
    QSqlField field(QString(), value.metaType());
    field.setValue(value);
    return driver->formatValue(field, false);
}

bool inlineSqlBindings(const QString& sql, const QVariantList& bindings,
                       const QSqlDriver* driver, QString* out)
{
    if (!driver || bindings.isEmpty())
        return false;

    QString result;
    result.reserve(sql.size() + bindings.size() * 16);
    int next = 0;
    const int n = sql.size();

    for (int i = 0; i < n; ++i) {
        const QChar c = sql.at(i);

        if (c == '\'' || c == '"' || c == '`') {
            const QChar quote = c;
            result.append(c);
            ++i;
            while (i < n) {
                const QChar ch = sql.at(i);
                result.append(ch);
                if (ch == '\\' && quote != '`' && i + 1 < n) {
                    ++i;
                    result.append(sql.at(i));
                } else if (ch == quote) {
                    if (i + 1 < n && sql.at(i + 1) == quote) {
                        ++i;
                        result.append(sql.at(i));
                    } else {
                        break;
                    }
                }
                ++i;
            }
            continue;
        }

        if (c == '#') {
            while (i < n && sql.at(i) != '\n') {
                result.append(sql.at(i));
                ++i;
            }
            if (i < n)
                result.append(sql.at(i));
            continue;
        }
        if (c == '-' && i + 1 < n && sql.at(i + 1) == '-') {
            while (i < n && sql.at(i) != '\n') {
                result.append(sql.at(i));
                ++i;
            }
            if (i < n)
                result.append(sql.at(i));
            continue;
        }
        if (c == '/' && i + 1 < n && sql.at(i + 1) == '*') {
            result.append(c);
            result.append(sql.at(i + 1));
            i += 2;
            while (i < n) {
                if (sql.at(i) == '*' && i + 1 < n && sql.at(i + 1) == '/') {
                    result.append(sql.at(i));
                    result.append(sql.at(i + 1));
                    ++i;
                    break;
                }
                result.append(sql.at(i));
                ++i;
            }
            continue;
        }

        if (c == '?') {
            if (next >= bindings.size())
                return false;
            result.append(formatSqlLiteral(driver, bindings.at(next++)));
            continue;
        }
        result.append(c);
    }

    if (next != bindings.size())
        return false;
    *out = result;
    return true;
}

} // namespace

DatabaseManager::DatabaseManager(QObject *parent)
    : QObject(parent)
    , m_connected(false)
    , m_isAdmin(false)
{
}

DatabaseManager::~DatabaseManager()
{
    if (m_db.isOpen()) {
        m_db.close();
    }
}

DatabaseManager& DatabaseManager::instance()
{
    static DatabaseManager instance;
    return instance;
}

// ---------------------------------------------------------------------
// Подключение
// ---------------------------------------------------------------------
void DatabaseManager::resetConnection(const QString& driver)
{
    const QString name = QStringLiteral("qt_sql_default_connection");
    if (QSqlDatabase::contains(name)) {
        {
            QSqlDatabase old = QSqlDatabase::database(name, false);
            if (old.isOpen())
                old.close();
        }
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
    }
    m_db = QSqlDatabase::addDatabase(driver);
}

bool DatabaseManager::connectSQLite(const QString& databasePath)
{
    resetConnection(QStringLiteral("QSQLITE"));
    SqlDialect::instance().setBackend(DbBackend::SQLite);

    m_db.setDatabaseName(databasePath);
    m_dbPath = databasePath;

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        qCritical() << "SQLite connection error:" << m_lastError;
        m_connected = false;
        return false;
    }

    // Включаем внешние ключи и WAL для надёжности
    DbQuery pragma(m_db);
    pragma.exec("PRAGMA foreign_keys = ON");
    pragma.exec("PRAGMA journal_mode = WAL");

    qInfo() << "SQLite connected successfully:" << databasePath;
    m_connected = true;
    return true;
}

bool DatabaseManager::connectMySQL(const QString& host, int port,
                                   const QString& dbName,
                                   const QString& username,
                                   const QString& password,
                                   TlsMode tls)
{
    resetConnection(QStringLiteral("QMYSQL"));
    SqlDialect::instance().setBackend(DbBackend::MySQL);

    m_db.setHostName(host);
    m_db.setPort(port);
    m_db.setDatabaseName(dbName);
    m_db.setUserName(username);
    m_db.setPassword(password);

    m_db.setConnectOptions(mysqlConnectOptions(tls));

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        qCritical() << "MySQL connection error:" << m_lastError;
        m_connected = false;
        return false;
    }

    // PIPES_AS_CONCAT включает || как конкатенацию строк (как в SQLite).
    // ONLY_FULL_GROUP_BY отключён: запросы приложения писались под SQLite,
    // где неагрегированные колонки в GROUP BY допустимы.
    DbQuery setup(m_db);
    if (!setup.exec(QStringLiteral(
            "SET SESSION sql_mode='STRICT_TRANS_TABLES,NO_ZERO_IN_DATE,"
            "NO_ZERO_DATE,ERROR_FOR_DIVISION_BY_ZERO,NO_ENGINE_SUBSTITUTION,"
            "PIPES_AS_CONCAT'"))) {
        m_lastError = setup.lastError().text();
        qCritical() << "MySQL session setup failed:" << m_lastError;
        m_db.close();
        m_connected = false;
        return false;
    }
    setup.exec(QStringLiteral("SET NAMES utf8mb4 COLLATE utf8mb4_0900_ai_ci"));

    m_dbPath = QStringLiteral("mysql://%1:%2/%3").arg(host).arg(port).arg(dbName);
    qInfo() << "MySQL connected successfully:" << host << ":" << port << "/" << dbName
            << "tls:" << tlsModeName(tls);
    m_connected = true;
    return true;
}

bool DatabaseManager::ensureMySQLDatabase(const QString& host, int port,
                                          const QString& dbName,
                                          const QString& username,
                                          const QString& password,
                                          TlsMode tls,
                                          QString* errorOut,
                                          bool* createdOut)
{
    if (errorOut)
        errorOut->clear();
    if (createdOut)
        *createdOut = false;

    auto setError = [&](const QString& message) {
        if (errorOut)
            *errorOut = message;
        m_lastError = message;
        return false;
    };

    const QString target = dbName;
    if (target.trimmed().isEmpty())
        return setError(QStringLiteral("Не указано имя базы данных MySQL."));

    const QString connectionName = QStringLiteral("bko_mysql_setup_")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);

    bool prepared = false;
    QString prepareError;

    {
        QSqlDatabase setupDb = QSqlDatabase::addDatabase(
            QStringLiteral("QMYSQL"), connectionName);
        setupDb.setHostName(host);
        setupDb.setPort(port);
        setupDb.setUserName(username);
        setupDb.setPassword(password);
        setupDb.setConnectOptions(mysqlConnectOptions(tls));

        if (!setupDb.open()) {
            const QSqlError err = setupDb.lastError();
            if (err.nativeErrorCode() == QLatin1String("1045")) {
                prepareError = QStringLiteral(
                    "Не удалось подключиться к MySQL под пользователем %1: "
                    "неверный логин/пароль или нет доступа.\n\n"
                    "Ответ MySQL: %2").arg(username, err.text());
            } else {
                prepareError = QStringLiteral(
                    "Не удалось подключиться к MySQL без выбора базы данных.\n\n"
                    "Ответ MySQL: %1").arg(err.text());
            }
        } else {
            QSqlQuery checkQuery(setupDb);
            checkQuery.prepare(QStringLiteral(
                "SELECT COUNT(*) FROM information_schema.schemata "
                "WHERE schema_name = ?"));
            checkQuery.addBindValue(target);
            if (!checkQuery.exec() || !checkQuery.next()) {
                prepareError = QStringLiteral(
                    "Не удалось проверить наличие базы данных %1.\n\n"
                    "Ответ MySQL: %2")
                    .arg(target, checkQuery.lastError().text());
            } else if (checkQuery.value(0).toInt() > 0) {
                prepared = true;
            } else {
                QString quoted = target;
                quoted.replace(QLatin1Char('`'), QStringLiteral("``"));
                QSqlQuery createQuery(setupDb);
                const QString sql = QStringLiteral(
                    "CREATE DATABASE `%1` CHARACTER SET utf8mb4 "
                    "COLLATE utf8mb4_0900_ai_ci").arg(quoted);
                if (!createQuery.exec(sql)) {
                    const QSqlError err = createQuery.lastError();
                    const QString code = err.nativeErrorCode();
                    if (code == QLatin1String("1044")
                        || code == QLatin1String("1045")
                        || code == QLatin1String("1142")) {
                        prepareError = QStringLiteral(
                            "Не удалось создать базу данных %1: у пользователя "
                            "%2 нет права CREATE.\n\n"
                            "Создайте базу администратором MySQL или выдайте "
                            "пользователю право CREATE.\n\n"
                            "Ответ MySQL: %3")
                            .arg(target, username, err.text());
                    } else if (code == QLatin1String("1007")) {
                        prepareError = QStringLiteral(
                            "База данных %1 уже существует, но у пользователя "
                            "%2 нет к ней доступа.\n\n"
                            "Выдайте пользователю права на эту базу.\n\n"
                            "Ответ MySQL: %3")
                            .arg(target, username, err.text());
                    } else {
                        prepareError = QStringLiteral(
                            "Не удалось создать базу данных %1.\n\n"
                            "Ответ MySQL: %2").arg(target, err.text());
                    }
                } else {
                    prepared = true;
                    if (createdOut)
                        *createdOut = true;
                    qInfo().noquote() << "MySQL database created:" << target;
                }
            }
            setupDb.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (!prepared)
        return setError(prepareError);

    m_lastError.clear();
    return true;
}

bool DatabaseManager::connectPostgreSQL(const QString& host, int port,
                                       const QString& dbName,
                                       const QString& username,
                                       const QString& password)
{
    if (QSqlDatabase::contains("qt_sql_default_connection")) {
        m_db = QSqlDatabase::database("qt_sql_default_connection");
    } else {
        m_db = QSqlDatabase::addDatabase("QPSQL");
    }

    m_db.setHostName(host);
    m_db.setPort(port);
    m_db.setDatabaseName(dbName);
    m_db.setUserName(username);
    m_db.setPassword(password);

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        qCritical() << "PostgreSQL connection error:" << m_lastError;
        m_connected = false;
        return false;
    }

    qInfo() << "PostgreSQL connected successfully:" << host << ":" << port << "/" << dbName;
    m_connected = true;
    return true;
}

bool DatabaseManager::isConnected() const
{
    return m_connected && m_db.isOpen();
}

bool DatabaseManager::isMySQL() const
{
    return isConnected() && m_db.driverName() == QLatin1String("QMYSQL");
}

bool DatabaseManager::schemaExists() const
{
    if (!isConnected())
        return false;
    if (!isMySQL())
        return tableExists(QStringLiteral("schema_migrations"));

    DbQuery query = exec(QStringLiteral(
        "SELECT COUNT(*) FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = 'schema_migrations'"));
    return query.isActive() && query.next() && query.value(0).toInt() > 0;
}

QString DatabaseManager::backendName() const
{
    if (isMySQL())
        return QStringLiteral("MySQL");
    if (isConnected() && m_db.driverName() == QLatin1String("QSQLITE"))
        return QStringLiteral("SQLite");
    return m_db.driverName();
}

QString DatabaseManager::lastError() const
{
    return m_lastError;
}

// ---------------------------------------------------------------------
// Утилиты
// ---------------------------------------------------------------------
QString DatabaseManager::hashPassword(const QString& password)
{
    QByteArray salt(kPasswordSaltBytes, '\0');
    for (int i = 0; i < salt.size(); ++i)
        salt[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));

    const QByteArray key = pbkdf2Sha256(password.toUtf8(), salt,
                                        kPasswordIterations, kPasswordKeyBytes);
    return QStringLiteral("%1$%2$%3$%4")
        .arg(QString::fromLatin1(kPasswordPrefix))
        .arg(kPasswordIterations)
        .arg(QString::fromLatin1(salt.toBase64()))
        .arg(QString::fromLatin1(key.toBase64()));
}

bool DatabaseManager::verifyPassword(const QString& password,
                                     const QString& storedHash,
                                     bool* needsRehash)
{
    if (needsRehash)
        *needsRehash = false;

    const QString stored = storedHash.trimmed();
    if (stored.isEmpty())
        return false;

    // Новый формат: pbkdf2-sha256$<iterations>$<salt-base64>$<key-base64>.
    const QString prefix = QString::fromLatin1(kPasswordPrefix) + QLatin1Char('$');
    if (stored.startsWith(prefix)) {
        const QStringList parts = stored.split(QLatin1Char('$'));
        if (parts.size() != 4)
            return false;
        bool ok = false;
        const int iterations = parts.at(1).toInt(&ok);
        if (!ok || iterations < 1 || iterations > 10000000)
            return false;
        const QByteArray salt = QByteArray::fromBase64(parts.at(2).toLatin1());
        const QByteArray expected = QByteArray::fromBase64(parts.at(3).toLatin1());
        if (salt.isEmpty() || expected.size() != kPasswordKeyBytes)
            return false;
        const QByteArray actual = pbkdf2Sha256(
            password.toUtf8(), salt, iterations, expected.size());
        if (!constantTimeEquals(actual, expected))
            return false;
        if (needsRehash && iterations < kPasswordIterations)
            *needsRehash = true;
        return true;
    }

    // Старые хеши: SHA-256 (64 hex) и MD5 (32 hex, совсем древние БД).
    QByteArray legacy;
    if (stored.size() == 64) {
        legacy = QCryptographicHash::hash(password.toUtf8(),
                                          QCryptographicHash::Sha256).toHex();
    } else if (stored.size() == 32) {
        legacy = QCryptographicHash::hash(password.toUtf8(),
                                          QCryptographicHash::Md5).toHex();
    } else {
        return false;
    }

    if (!constantTimeEquals(legacy, stored.toLatin1().toLower()))
        return false;
    if (needsRehash)
        *needsRehash = true;
    return true;
}

DbQuery DatabaseManager::exec(const QString& sql, const QVariantList& bindings) const
{
    DbQuery query(m_db);
    bool fastAttempted = false;
    bool executed = false;

    // Для MySQL выполняем прямой запрос: это один round-trip вместо
    // четырёх у prepared statement. Запросы без параметров идут напрямую
    // как есть; с параметрами - после подстановки экранированных значений.
    // Если SQL содержит нестандартные плейсхолдеры/литералы, откатываемся
    // к prepare.
    if (isMySQL()) {
        if (bindings.isEmpty()) {
            fastAttempted = true;
            executed = query.exec(sql);
        } else {
            QString bound;
            if (inlineSqlBindings(sql, bindings, m_db.driver(), &bound)) {
                fastAttempted = true;
                executed = query.exec(bound);
            }
        }
    }

    if (!fastAttempted) {
        query.prepare(sql);
        for (const QVariant& v : bindings) {
            query.addBindValue(v);
        }
        executed = query.exec();
    }

    if (!executed) {
        m_lastError = query.lastError().text();
        qWarning() << "SQL error:" << m_lastError << "\nSQL:" << sql;
    }
    return query;
}

bool DatabaseManager::executeScript(const QString& sql, QString* errorOut)
{
    if (!isConnected()) {
        m_lastError = "Нет подключения к базе данных";
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    // Разбиваем скрипт на инструкции по ";", корректно пропуская комментарии
    // и не разрывая строковые литералы/идентификаторы в кавычках.
    QStringList statements;
    QString current;
    bool inSingle = false;   // '...'
    bool inDouble = false;   // "..."
    bool inBacktick = false; // `...`
    bool inLineComment = false;
    bool inBlockComment = false;

    for (int i = 0; i < sql.size(); ++i) {
        const QChar c = sql.at(i);
        const QChar next = (i + 1 < sql.size()) ? sql.at(i + 1) : QChar();

        if (inLineComment) {
            if (c == '\n')
                inLineComment = false;
            continue;
        }
        if (inBlockComment) {
            if (c == '*' && next == '/') {
                inBlockComment = false;
                ++i;
            }
            continue;
        }
        if (!inSingle && !inDouble && !inBacktick) {
            if (c == '-' && next == '-') {
                inLineComment = true;
                ++i;
                continue;
            }
            if (c == '/' && next == '*') {
                inBlockComment = true;
                ++i;
                continue;
            }
            if (c == ';') {
                statements << current;
                current.clear();
                continue;
            }
        }

        if (c == '\'' && !inDouble && !inBacktick) {
            inSingle = !inSingle;
        } else if (c == '"' && !inSingle && !inBacktick) {
            inDouble = !inDouble;
        } else if (c == '`' && !inSingle && !inDouble) {
            inBacktick = !inBacktick;
        }
        current.append(c);
    }
    if (!current.trimmed().isEmpty())
        statements << current;

    bool ok = true;
    for (const QString& stmt : statements) {
        const QString trimmed = stmt.trimmed();
        if (trimmed.isEmpty())
            continue;

        DbQuery query(m_db);
        if (!query.exec(trimmed)) {
            // Игнорируем ошибки "already exists" для идемпотентности
            const QString err = query.lastError().text().toLower();
            if (err.contains("already exists")) {
                continue;
            }
            ok = false;
            m_lastError = query.lastError().text();
            qCritical() << "Script error:" << m_lastError << "\nStatement:" << trimmed.left(200);
            if (errorOut) *errorOut = m_lastError;
        }
    }
    return ok;
}

bool DatabaseManager::tableExists(const QString& tableName) const
{
    if (!isConnected()) return false;
    return m_db.tables().contains(tableName, Qt::CaseInsensitive);
}

bool DatabaseManager::viewExists(const QString& viewName) const
{
    return tableExists(viewName);
}

bool DatabaseManager::columnExists(const QString& tableName,
                                   const QString& columnName) const
{
    if (!isConnected())
        return false;

    if (isMySQL()) {
        DbQuery q = exec(QStringLiteral(
            "SELECT COUNT(*) FROM information_schema.columns "
            "WHERE table_schema = DATABASE() AND table_name = ? "
            "AND column_name = ?"), {tableName, columnName});
        return q.isActive() && q.next() && q.value(0).toInt() > 0;
    }

    DbQuery q(m_db);
    if (!q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(tableName)))
        return false;
    while (q.next()) {
        if (q.value(1).toString().compare(columnName, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------
// Инициализация
// ---------------------------------------------------------------------
bool DatabaseManager::ensureMySqlTriggers(bool requireAll, QString* errorOut)
{
    if (!isMySQL())
        return true;

    // Список триггеров в information_schema и сами триггеры доступны только
    // при наличии права TRIGGER на текущую базу (без него MySQL отвечает
    // TRIGGER command denied). У рабочего пользователя его нет, поэтому
    // отказ по правам при обычной проверке схемы не считается ошибкой.
    QHash<QString, QString> existing;
    bool canManage = true;
    {
        DbQuery q(m_db);
        if (!q.exec(QStringLiteral(
                "SELECT trigger_name, action_statement "
                "FROM information_schema.triggers "
                "WHERE trigger_schema = DATABASE()"))) {
            const QSqlError err = q.lastError();
            const QString message = err.text();
            const bool denied = err.nativeErrorCode() == QLatin1String("1142")
                || message.contains(QLatin1String("command denied"),
                                    Qt::CaseInsensitive)
                || message.contains(QLatin1String("access denied"),
                                    Qt::CaseInsensitive);
            if (!denied) {
                if (errorOut)
                    *errorOut = message;
                return false;
            }
            canManage = false;
        } else {
            while (q.next())
                existing.insert(q.value(0).toString().toLower(),
                                q.value(1).toString());
        }
    }

    if (!canManage) {
        if (requireAll) {
            if (errorOut) {
                *errorOut = QStringLiteral(
                    "У пользователя нет права TRIGGER на текущую базу: "
                    "невозможно проверить и создать триггеры схемы MySQL. "
                    "Инициализацию должен выполнить администратор базы.");
            }
            return false;
        }
        return true;
    }

    static const QRegularExpression triggerName(
        QStringLiteral("CREATE\\s+TRIGGER\\s+`?([A-Za-z0-9_]+)`?"),
        QRegularExpression::CaseInsensitiveOption);

    QStringList outdated;
    for (const QString& trigger : baseline_schema_mysql::triggers()) {
        const QRegularExpressionMatch match = triggerName.match(trigger);
        if (!match.hasMatch())
            continue;
        const QString name = match.captured(1);
        const QString key = name.toLower();
        // Триггеры иерархии локаций с версии 37 должны разрешать
        // территорию над зданием. Старый триггер без 'territory'
        // пересоздаём.
        if (!existing.contains(key)
            || !existing.value(key).contains(QLatin1String("territory"),
                                             Qt::CaseInsensitive)) {
            outdated << name;
        }
    }

    if (outdated.isEmpty())
        return true;

    for (const QString& trigger : baseline_schema_mysql::triggers()) {
        const QRegularExpressionMatch match = triggerName.match(trigger);
        if (!match.hasMatch())
            continue;
        const QString name = match.captured(1);
        if (!outdated.contains(name, Qt::CaseInsensitive))
            continue;

        if (existing.contains(name.toLower())) {
            DbQuery drop(m_db);
            if (!drop.exec(QStringLiteral("DROP TRIGGER IF EXISTS `%1`").arg(name))) {
                const QSqlError err = drop.lastError();
                QString message = err.text();
                const bool denied = err.nativeErrorCode() == QLatin1String("1142")
                    || message.contains(QLatin1String("command denied"),
                                        Qt::CaseInsensitive)
                    || message.contains(QLatin1String("access denied"),
                                        Qt::CaseInsensitive);
                if (denied && !requireAll)
                    return true;
                if (denied) {
                    message = QStringLiteral(
                        "У пользователя нет права TRIGGER на текущую базу: "
                        "невозможно обновить триггеры схемы MySQL. "
                        "Инициализацию должен выполнить администратор базы. "
                        "Ошибка MySQL: ") + message;
                }
                if (errorOut)
                    *errorOut = message;
                return false;
            }
        }

        DbQuery q(m_db);
        if (!q.exec(trigger)) {
            const QSqlError err = q.lastError();
            QString message = err.text();
            const bool denied = err.nativeErrorCode() == QLatin1String("1142")
                || message.contains(QLatin1String("command denied"),
                                    Qt::CaseInsensitive)
                || message.contains(QLatin1String("access denied"),
                                    Qt::CaseInsensitive);
            if (denied && !requireAll) {
                // Метаданные триггеров скрыты от рабочего пользователя:
                // CREATE TRIGGER без права TRIGGER тоже запрещён. Схему
                // уже проверил администратор при инициализации.
                return true;
            }
            if (denied) {
                message = QStringLiteral(
                    "У пользователя нет права TRIGGER на текущую базу: "
                    "невозможно создать триггеры схемы MySQL. "
                    "Инициализацию должен выполнить администратор базы. "
                    "Ошибка MySQL: ") + message;
            }
            if (message.contains(QLatin1String("SUPER privilege"),
                                 Qt::CaseInsensitive)
                && message.contains(QLatin1String("binary logging"),
                                    Qt::CaseInsensitive)) {
                message += QStringLiteral(
                    "\n\nСервер MySQL ведёт binary log. Администратору БД "
                    "нужно один раз выполнить:\n"
                    "  SET GLOBAL log_bin_trust_function_creators = 1;\n"
                    "или добавить log_bin_trust_function_creators=1 в my.cnf "
                    "и перезапустить сервер. После этого повторите "
                    "--init-mysql.");
            }
            if (errorOut)
                *errorOut = message;
            return false;
        }
    }
    return true;
}

bool DatabaseManager::initializeMySQLDatabase()
{
    bool hasMigrations = false;
    {
        DbQuery q = exec(QStringLiteral(
            "SELECT COUNT(*) FROM information_schema.tables "
            "WHERE table_schema = DATABASE() AND table_name = 'schema_migrations'"));
        if (q.lastError().isValid() || !q.next()) {
            m_lastError = q.lastError().text();
            qCritical() << "Не удалось проверить схему MySQL:" << m_lastError;
            return false;
        }
        hasMigrations = q.value(0).toInt() > 0;
    }

    if (!hasMigrations) {
        int tableCount = 0;
        {
            DbQuery q(m_db);
            if (!q.exec(QStringLiteral(
                    "SELECT COUNT(*) FROM information_schema.tables "
                    "WHERE table_schema = DATABASE()")) || !q.next()) {
                m_lastError = q.lastError().text();
                return false;
            }
            tableCount = q.value(0).toInt();
        }
        if (tableCount != 0) {
            m_lastError = QStringLiteral(
                "База MySQL не пуста, но не содержит журнал миграций "
                "schema_migrations. Инициализация остановлена, чтобы не "
                "повредить существующие данные.");
            qCritical() << m_lastError;
            return false;
        }

        qInfo() << "Создание эталонной базы MySQL (версия"
                << baseline_schema_mysql::kVersion << ")...";

        QString err;
        if (!executeScript(QString::fromUtf8(baseline_schema_mysql::schemaSql()), &err)) {
            m_lastError = err;
            qCritical() << "Не удалось создать схему MySQL:" << err;
            return false;
        }
        if (!executeScript(QString::fromUtf8(baseline_schema_mysql::seedSql()), &err)) {
            m_lastError = err;
            qCritical() << "Не удалось загрузить эталонные данные MySQL:" << err;
            return false;
        }
        if (!executeScript(QString::fromUtf8(baseline_schema_mysql::viewsSql()), &err)) {
            m_lastError = err;
            qCritical() << "Не удалось создать представления MySQL:" << err;
            return false;
        }

        if (!ensureMySqlTriggers(true, &err)) {
            m_lastError = err;
            qCritical() << "Не удалось создать триггеры MySQL:" << m_lastError;
            return false;
        }

        qInfo() << "Эталонная база MySQL создана, версия:"
                << baseline_schema_mysql::kVersion;
        return true;
    }

    int version = 0;
    {
        DbQuery q(m_db);
        if (!q.exec(QStringLiteral("SELECT COALESCE(MAX(version), 0) FROM schema_migrations"))
            || !q.next()) {
            m_lastError = q.lastError().text();
            qCritical() << "Не удалось прочитать версию схемы MySQL:" << m_lastError;
            return false;
        }
        version = q.value(0).toInt();
    }

    if (version == baseline_schema_mysql::kVersion) {
        // Миграция 36 (габариты и тип монтажа техники) для существующих
        // MySQL-баз: досоздаём недостающие колонки. Идемпотентно; если у
        // пользователя нет права ALTER, администратор выполняет --init-mysql.
        struct EquipmentColumn { const char* name; const char* ddl; };
        static const EquipmentColumn equipmentColumns[] = {
            { "width_mm",   "INT DEFAULT 0" },
            { "height_mm",  "INT DEFAULT 0" },
            { "depth_mm",   "INT DEFAULT 0" },
            { "mount_type", "VARCHAR(32) DEFAULT ''" }
        };
        for (const EquipmentColumn& col : equipmentColumns) {
            if (columnExists(QStringLiteral("equipment"),
                             QString::fromLatin1(col.name)))
                continue;
            DbQuery alter = exec(QStringLiteral(
                "ALTER TABLE `equipment` ADD COLUMN `%1` %2")
                .arg(QString::fromLatin1(col.name),
                     QString::fromLatin1(col.ddl)));
            if (alter.lastError().isValid()) {
                m_lastError = QStringLiteral(
                    "Не удалось добавить колонку equipment.%1 в MySQL: %2. "
                    "Обновление схемы должен выполнить администратор БД "
                    "командой --init-mysql.")
                    .arg(QString::fromLatin1(col.name),
                         alter.lastError().text());
                qCritical() << m_lastError;
                return false;
            }
            qInfo() << "MySQL: добавлена колонка equipment."
                    << col.name;
        }

        // Миграция 37 (территория над зданиями) для существующих MySQL-баз:
        // расширяем CHECK locations.type. Если у пользователя нет права
        // ALTER, администратор выполняет --init-mysql.
        QString createLocations;
        {
            DbQuery show = exec(QStringLiteral("SHOW CREATE TABLE `locations`"));
            if (show.lastError().isValid() || !show.next()) {
                m_lastError = QStringLiteral(
                    "Не удалось проверить ограничение locations.type в MySQL: %1. "
                    "Обновление схемы должен выполнить администратор БД "
                    "командой --init-mysql.")
                    .arg(show.lastError().isValid()
                             ? show.lastError().text()
                             : QStringLiteral("таблица locations не найдена"));
                qCritical() << m_lastError;
                return false;
            }
            createLocations = show.value(1).toString();
        }
        if (!createLocations.contains(QLatin1String("'territory'"),
                                      Qt::CaseInsensitive)) {
            DbQuery alter = exec(QStringLiteral(
                "ALTER TABLE `locations` DROP CHECK `chk_locations_type`"));
            if (alter.lastError().isValid()) {
                // MariaDB / старые MySQL используют DROP CONSTRAINT.
                alter = exec(QStringLiteral(
                    "ALTER TABLE `locations` DROP CONSTRAINT `chk_locations_type`"));
            }
            if (alter.lastError().isValid()) {
                m_lastError = QStringLiteral(
                    "Не удалось обновить ограничение locations.type в MySQL: %1. "
                    "Обновление схемы должен выполнить администратор БД "
                    "командой --init-mysql.").arg(alter.lastError().text());
                qCritical() << m_lastError;
                return false;
            }
            alter = exec(QStringLiteral(
                "ALTER TABLE `locations` ADD CONSTRAINT `chk_locations_type` "
                "CHECK (type IN ('territory','building','floor','room','department','warehouse'))"));
            if (alter.lastError().isValid()) {
                m_lastError = QStringLiteral(
                    "Не удалось добавить ограничение locations.type в MySQL: %1. "
                    "Обновление схемы должен выполнить администратор БД "
                    "командой --init-mysql.").arg(alter.lastError().text());
                qCritical() << m_lastError;
                return false;
            }
            qInfo() << "MySQL: ограничение locations.type расширено (territory)";
        }

        // Повторный запуск администратора после сбоя на триггерах: досоздаём
        // недостающие. Рабочий пользователь без права TRIGGER эту проверку
        // пропускает (триггеры ему не видны).
        QString triggerError;
        if (!ensureMySqlTriggers(false, &triggerError)) {
            m_lastError = triggerError;
            qCritical() << "Проверка триггеров MySQL не пройдена:"
                        << m_lastError;
            return false;
        }
        qInfo() << "Схема MySQL актуальна, версия:" << version;
        return true;
    }

    if (version < baseline_schema_mysql::kVersion) {
        m_lastError = QStringLiteral(
            "Схема MySQL устарела (версия %1, требуется %2). "
            "Обновление выполняет администратор базы командой "
            "--init-mysql; клиентское обновление схемы запрещено.")
            .arg(version).arg(baseline_schema_mysql::kVersion);
    } else {
        m_lastError = QStringLiteral(
            "База MySQL создана более новой версией приложения "
            "(версия схемы %1, поддерживается %2). Обновите клиент.")
            .arg(version).arg(baseline_schema_mysql::kVersion);
    }
    qCritical() << m_lastError;
    return false;
}


bool DatabaseManager::initializeDatabase()
{
    if (!isConnected()) {
        m_lastError = "Нет подключения к базе данных";
        return false;
    }

    if (isMySQL())
        return initializeMySQLDatabase();

    // Совсем новый файл определяем по отсутствию маркерных таблиц. Для него
    // сразу применяем эталон 35 (финальная схема + эталонные данные), без
    // проигрывания миграций 2..35. Это и есть "слепок на сегодня".
    bool brandNew = false;
    {
        DbQuery q(m_db);
        if (!q.exec("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND "
                    "name NOT LIKE 'sqlite_%'")) {
            m_lastError = q.lastError().text();
            qCritical() << "Не удалось проверить состояние базы данных:"
                        << m_lastError;
            return false;
        }
        if (q.next())
            brandNew = q.value(0).toInt() == 0;
    }

    QString err;
    if (brandNew) {
        qInfo() << "Создание эталонной базы данных (версия"
                << baseline_schema::kVersion << ")...";

        if (!executeScript(QString::fromUtf8(baseline_schema::schemaSql()), &err)) {
            m_lastError = err;
            qCritical() << "Не удалось создать эталонную схему:" << err;
            return false;
        }
        if (!executeScript(QString::fromUtf8(baseline_schema::seedSql()), &err)) {
            m_lastError = err;
            qCritical() << "Не удалось загрузить эталонные данные:" << err;
            return false;
        }
        if (!executeScript(QString::fromUtf8(baseline_schema::viewsSql()), &err)) {
            m_lastError = err;
            qCritical() << "Не удалось создать эталонные представления:" << err;
            return false;
        }
        // Триггеры выполняем по одному: внутри BEGIN ... END есть ';',
        // поэтому общий executeScript() их разрезал бы на части.
        for (const QString &trigger : baseline_schema::triggers()) {
            DbQuery q(m_db);
            if (!q.exec(trigger)) {
                m_lastError = q.lastError().text();
                qCritical() << "Не удалось создать триггер эталонной схемы:"
                            << m_lastError;
                return false;
            }
        }
        if (!setConfigValue("db_version",
                            QString::number(baseline_schema::kVersion))) {
            qCritical() << "Не удалось записать версию эталонной базы:"
                        << m_lastError;
            return false;
        }
        DbQuery version = exec(
            QStringLiteral("INSERT OR IGNORE INTO schema_migrations("
                           "version, applied_at) "
                           "VALUES(?, CURRENT_TIMESTAMP)"),
            {baseline_schema::kVersion});
        if (version.lastError().isValid()) {
            m_lastError = version.lastError().text();
            qCritical() << "Не удалось записать версию миграций:"
                        << m_lastError;
            return false;
        }

        qInfo() << "Эталонная база данных создана, версия:"
                << baseline_schema::kVersion;
        return true;
    }

    // Существующая база: сохраняем прежний путь обновления через
    // schemaSql() + миграции. Это поддерживает базы, созданные до
    // появления эталона, и не теряет данные.
    //
    // Признак "таблицы есть, но пустые" оставляем для загрузки seed:
    // иначе после очистки справочников они бы не восстановились.
    bool fresh = false;
    {
        DbQuery c(m_db);
        const int cfg = c.exec("SELECT COUNT(*) FROM app_config") && c.next()
                            ? c.value(0).toInt() : -1;
        const int usr = c.exec("SELECT COUNT(*) FROM users") && c.next()
                            ? c.value(0).toInt() : -1;
        fresh = (cfg <= 0 && usr <= 0);
    }

    qInfo() << "Создание/дополнение схемы базы данных...";

    // Первый проход по канонической схеме. На существующих БД часть
    // индексов может ссылаться на колонки, которые добавят миграции,
    // поэтому ошибку здесь не считаем фатальной.
    if (!executeScript(QString::fromUtf8(base_schema::schemaSql()), &err)) {
        qWarning() << "Схема применена частично, будет дополнена миграциями:" << err;
    }

    qInfo() << "Применение миграций...";
    if (!dbmigrations::apply(*this)) {
        qCritical() << "Не удалось применить миграции базы данных";
        return false;
    }

    // Загрузка начальных данных - только на свежесозданной/пустой базе
    // (справочники и демонстрационные записи не должны возвращаться
    // после их удаления пользователем).
    if (fresh) {
        qInfo() << "Загрузка начальных данных (первая инициализация)...";
        if (!executeScript(QString::fromUtf8(base_schema::seedSql()), &err)) {
            qWarning() << "Не удалось загрузить начальные данные:" << err;
        }
    }

    qInfo() << "Создание представлений совместимости BKO...";
    if (!executeScript(QString::fromUtf8(base_schema::compatViewsSql()), &err)) {
        qWarning() << "Не удалось создать представления совместимости:" << err;
        // не критично - продолжаем
    }

    // Финальный проход по эталонной схеме: гарантирует наличие финальных
    // таблиц/индексов. Колонки существующих таблиц уже добавили миграции.
    if (!executeScript(QString::fromUtf8(baseline_schema::schemaSql()), &err)) {
        qCritical() << "Не удалось создать финальную схему:" << err;
        return false;
    }
    if (!executeScript(QString::fromUtf8(baseline_schema::viewsSql()), &err)) {
        qWarning() << "Не удалось создать финальные представления:" << err;
    }
    for (const QString &trigger : baseline_schema::triggers()) {
        DbQuery q(m_db);
        if (!q.exec(trigger)) {
            qWarning() << "Не удалось создать триггер финальной схемы:"
                       << q.lastError().text();
        }
    }

    // Синхронизируем app_config.db_version с журналом миграций.
    DbQuery version(m_db);
    if (version.exec("SELECT COALESCE(MAX(version), 0) FROM schema_migrations")
        && version.next() && version.value(0).toInt() > 0) {
        setConfigValue("db_version", version.value(0).toString());
    }

    qInfo() << "Инициализация базы данных завершена.";
    return true;
}

bool DatabaseManager::seedIfEmpty()
{
    // Данные уже загружены из кода (base_schema::seedSql(), INSERT OR IGNORE).
    return true;
}

bool DatabaseManager::ensureAdminUser()
{
    if (!isConnected()) return false;

    DbQuery query;
    if (!query.exec("SELECT COUNT(*) FROM users WHERE login = 'admin'")) {
        m_lastError = query.lastError().text();
        qCritical() << "Не удалось проверить пользователя admin:" << m_lastError;
        return false;
    }

    if (query.next() && query.value(0).toInt() == 0) {
        const QString adminId = generateUuid();
        const QString hash = hashPassword("admin");

        query.prepare("INSERT INTO users (id, login, password_hash, full_name, is_admin) "
                      "VALUES (?, ?, ?, ?, ?)");
        query.addBindValue(adminId);
        query.addBindValue("admin");
        query.addBindValue(hash);
        query.addBindValue("Администратор");
        query.addBindValue(1);

        if (!query.exec()) {
            m_lastError = query.lastError().text();
            qCritical() << "Не удалось создать пользователя admin:" << m_lastError;
            return false;
        }
        qInfo() << "Пользователь admin создан (пароль по умолчанию: admin)";
    }
    return true;
}

QString DatabaseManager::schemaVersion() const
{
    if (isMySQL()) {
        DbQuery q(m_db);
        if (q.exec(QStringLiteral("SELECT COALESCE(MAX(version), 0) FROM schema_migrations"))
            && q.next()) {
            return q.value(0).toString();
        }
        return QString();
    }
    return configValue("db_version", QString());
}

// ---------------------------------------------------------------------
// Конфигурация / журнал
// ---------------------------------------------------------------------
QString DatabaseManager::configValue(const QString& key, const QString& def) const
{
    // `key` - зарезервированное слово MySQL; обратные кавычки понимает и SQLite.
    DbQuery query = exec("SELECT value FROM app_config WHERE `key` = ?", {key});
    if (query.isActive() && query.next())
        return query.value(0).toString();
    return def;
}

bool DatabaseManager::setConfigValue(const QString& key, const QString& value)
{
    DbQuery query = exec(
        "INSERT INTO app_config(`key`, value) VALUES(?, ?) "
        "ON CONFLICT(`key`) DO UPDATE SET value = excluded.value",
        {key, value});
    if (query.lastError().isValid()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

void DatabaseManager::logAction(const QString& action,
                                const QString& entityType,
                                const QString& entityId,
                                const QString& details)
{
    if (!isConnected()) return;
    DbQuery query = exec(
        "INSERT INTO action_log(user_id, user_login, action, entity_type, entity_id, details) "
        "VALUES (?, ?, ?, ?, ?, ?)",
        {m_userId, m_userLogin, action, entityType, entityId, details});
    if (query.lastError().isValid())
        qWarning() << "Не удалось записать действие в журнал:" << query.lastError().text();
}

// ---------------------------------------------------------------------
// Текущий пользователь
// ---------------------------------------------------------------------
void DatabaseManager::setCurrentUser(const QString& id, const QString& login, bool isAdmin)
{
    m_userId = id;
    m_userLogin = login;
    m_isAdmin = isAdmin;
    invalidatePermissionCache();
    if (!m_userId.isEmpty() && !m_isAdmin)
        reloadPermissionCache();
}

void DatabaseManager::invalidatePermissionCache()
{
    m_permissionCache.clear();
    m_permissionCacheLoaded = false;
}

void DatabaseManager::reloadPermissionCache() const
{
    m_permissionCache.clear();
    if (m_userId.isEmpty()) {
        m_permissionCacheLoaded = true;
        return;
    }

    DbQuery query = exec(
        "SELECT permission_key FROM user_permissions WHERE user_id = ?",
        {m_userId});
    if (query.lastError().isValid()) {
        // Не помечаем кэш загруженным: следующий вызов попробует снова.
        qWarning() << "Не удалось загрузить права пользователя:"
                   << query.lastError().text();
        return;
    }
    while (query.next())
        m_permissionCache.insert(query.value(0).toString());
    m_permissionCacheLoaded = true;
}

bool DatabaseManager::hasPermission(const QString& key) const
{
    if (m_isAdmin) return true;
    if (m_userId.isEmpty()) return false;
    if (!m_permissionCacheLoaded)
        reloadPermissionCache();
    return m_permissionCache.contains(key);
}
