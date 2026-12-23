#ifndef SQLDIALECT_H
#define SQLDIALECT_H

#include <QString>

/** Текущий движок БД. SQLite остаётся основным/локальным, MySQL -
 *  сетевым вариантом для совместной работы нескольких пользователей. */
enum class DbBackend {
    SQLite,
    MySQL
};

/**
 * Минимальный слой совместимости SQLite -> MySQL.
 *
 * Запросы приложения написаны в диалекте SQLite. Для MySQL централизованно
 * переводятся только те конструкции, которые нельзя включить настройками
 * сервера (INSERT OR IGNORE, COLLATE NOCASE, ON CONFLICT, excluded.*).
 * Строковое склеивание || включается через PIPES_AS_CONCAT в sql_mode,
 * поэтому отдельно не переписывается.
 */
class SqlDialect
{
public:
    static SqlDialect& instance();

    void setBackend(DbBackend backend);
    DbBackend backend() const;
    bool isMySQL() const;

    /** Перевести SQLite-запрос в диалект текущего движка. */
    QString translate(const QString& sql) const;

    /** Заключить идентификатор в кавычки текущего движка. */
    QString quoteIdentifier(const QString& name) const;

private:
    SqlDialect() = default;

    DbBackend m_backend = DbBackend::SQLite;
};

#endif // SQLDIALECT_H
