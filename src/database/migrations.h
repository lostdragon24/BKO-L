#ifndef DBMIGRATIONS_H
#define DBMIGRATIONS_H

class DatabaseManager;

/**
 * Версионированные миграции SQLite-схемы.
 *
 * Базовые таблицы создаются идемпотентной схемой в коде (baseschema.h,
 * этап 18) при каждом запуске,
 * поэтому здесь добавляются только изменения, которые нельзя выразить через
 * CREATE TABLE IF NOT EXISTS: новые колонки существующих таблиц, новые таблицы,
 * seed-данные и пересоздание представлений.
 *
 * Авторитетный источник версии - MAX(version) из schema_migrations. Каждая
 * миграция выполняется в отдельной транзакции; при ошибке происходит rollback
 * и инициализация останавливается без повышения версии.
 */
namespace dbmigrations {

/** Применить все неприменённые миграции. Возвращает false при ошибке. */
bool apply(DatabaseManager& db);

} // namespace dbmigrations

#endif // DBMIGRATIONS_H
