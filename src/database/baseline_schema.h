#ifndef BASELINE_SCHEMA_H
#define BASELINE_SCHEMA_H

#include <QByteArray>
#include <QStringList>

/**
 * Эталонная схема на дату 05.12.2026 (версия 35).
 *
 * Используется только для действительно новой БД: таблицы, индексы,
 * эталонные данные и представления сразу создаются в финальном виде,
 * без проигрывания миграций 2..35.
 *
 * Старые БД (в которых уже есть app_config/schema_migrations/users)
 * по-прежнему проходят через schemaSql() и dbmigrations::apply().
 */
namespace baseline_schema {

constexpr int kVersion = 35;

/** Финальные таблицы и индексы (CREATE ... IF NOT EXISTS). */
QByteArray schemaSql();

/** Эталонные данные + запись schema_migrations(35). Только для новой БД. */
QByteArray seedSql();

/** Финальные представления совместимости BKO. */
QByteArray viewsSql();

/** Финальные триггеры. Выполняются отдельно: внутри BEGIN ... END есть ';'. */
QStringList triggers();

} // namespace baseline_schema

#endif // BASELINE_SCHEMA_H
