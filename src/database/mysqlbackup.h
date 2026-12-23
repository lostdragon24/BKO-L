#ifndef MYSQLBACKUP_H
#define MYSQLBACKUP_H

#include <QDateTime>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

/**
 * Data-only резервная копия MySQL средствами Qt (без mysqldump).
 *
 * В файл попадают только базовые таблицы текущей схемы (`BASE TABLE`):
 * для каждой таблицы - `DELETE FROM` и `INSERT INTO` со всеми строками.
 * Представления, триггеры и DDL не выгружаются, поэтому для создания
 * копии достаточно прав SELECT на таблицы (рабочий `bko_app`), а
 * восстановление выполняется в уже созданную схему baseline 35.
 *
 * Данные читаются в согласованном снимке
 * `REPEATABLE READ / START TRANSACTION WITH CONSISTENT SNAPSHOT`.
 * Файл пишется атомарно (QSaveFile) с правами 0600.
 */
namespace MySqlDataBackup {

struct Result
{
    bool ok = false;
    QString error;
    QString filePath;
    int tableCount = 0;
    qint64 rowCount = 0;
    qint64 sizeBytes = 0;
    QStringList tables;
};

/** Каталог резервных копий рядом с программой: <applicationDirPath>/backups. */
QString defaultDirectory();

/** Имя файла вида <db>_<yyyyMMdd_HHmmss>_data.sql (без пути). */
QString suggestedFileName(const QString& databaseName,
                          const QDateTime& when = QDateTime::currentDateTime());

/** Создать data-only SQL-дамп всех базовых таблиц текущей MySQL-базы. */
Result create(const QSqlDatabase& database, const QString& targetPath);

} // namespace MySqlDataBackup

#endif // MYSQLBACKUP_H
