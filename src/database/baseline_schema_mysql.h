#ifndef BASELINE_SCHEMA_MYSQL_H
#define BASELINE_SCHEMA_MYSQL_H

#include <QByteArray>
#include <QStringList>

/**
 * MySQL baseline 35 (05.12.2026).
 *
 * Used only for a brand-new MySQL database. The canonical schema source is
 * the SQLite baseline 35; this file is generated from ref35.db by
 * scripts/gen_baseline_mysql.py in the MySQL port copy.
 */
namespace baseline_schema_mysql {

constexpr int kVersion = 35;

/** Tables, unique keys, foreign keys, checks and indexes. */
QByteArray schemaSql();

/** Reference data + schema_migrations(35). */
QByteArray seedSql();

/** Compatibility views (52). */
QByteArray viewsSql();

/** Two location-hierarchy triggers; execute one by one. */
QStringList triggers();

} // namespace baseline_schema_mysql

#endif // BASELINE_SCHEMA_MYSQL_H
