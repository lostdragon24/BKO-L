#ifndef BASESCHEMA_H
#define BASESCHEMA_H

#include <QByteArray>

/**
 * Этап 18: создание базы данных непосредственно в коде программы -
 * SQL-скрипты (schema_sqlite.sql / seed_sqlite.sql / bko_compat_views.sql)
 * больше не кладутся в ресурсы и не поставляются рядом с программой.
 * Текст перенесён из эталон-справочников в database/ БЕЗ изменений
 * (поэтому поведение схемы, сиды и представления совместимости BKO
 * полностью совпадают с прежним). Файлы *.sql в database/ - только
 * справочники для чтения человеком, программой не читаются.
 */
namespace base_schema {

/** Каноническая схема (CREATE ... IF NOT EXISTS, идемпотентна). */
QByteArray schemaSql();

/** Начальные данные (INSERT OR IGNORE, применяются только на свежей БД).
 *  Включает класс-справочники моделей техники (classDictSql). */
QByteArray seedSql();

/** Класс-справочники моделей техники (легаси-импорт BKO: printer/mfu/
 *  kopir/monitor/ibp/dev_net/mb/cpu/…). Применяется и на существующих
 *  базах - миграцией v21; каждая строка защищена NOT EXISTS по
 *  (dict_type, name), дубликаты исключены. */
QByteArray classDictSql();

/** Представления совместимости legacy-схемы BKO (KOMPY/SPR_*). */
QByteArray compatViewsSql();

} // namespace base_schema

#endif // BASESCHEMA_H
