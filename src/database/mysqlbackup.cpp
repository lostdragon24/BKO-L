#include "mysqlbackup.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QHash>
#include <QMetaType>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QVector>

#include <utility>

namespace MySqlDataBackup {
namespace {

struct ColumnInfo
{
    QString name;
    QString dataType;
};

struct TableInfo
{
    QString name;
    QVector<ColumnInfo> columns;
};

struct BufferedRow
{
    QByteArray values;
    QString id;
    QString parentId;
};

enum class ValueKind
{
    Text,
    Binary,
    Cast
};

ValueKind kindForDataType(const QString& dataType)
{
    const QString type = dataType.trimmed().toLower();
    if (type == QLatin1String("binary")
        || type == QLatin1String("varbinary")
        || type == QLatin1String("tinyblob")
        || type == QLatin1String("blob")
        || type == QLatin1String("mediumblob")
        || type == QLatin1String("longblob"))
        return ValueKind::Binary;

    if (type == QLatin1String("char")
        || type == QLatin1String("varchar")
        || type == QLatin1String("tinytext")
        || type == QLatin1String("text")
        || type == QLatin1String("mediumtext")
        || type == QLatin1String("longtext")
        || type == QLatin1String("enum")
        || type == QLatin1String("set")
        || type == QLatin1String("json"))
        return ValueKind::Text;

    // Числа и даты запрашиваются как CAST(... AS CHAR), чтобы не терять
    // точность double и нулевые даты при преобразовании драйвером Qt.
    return ValueKind::Cast;
}

QString quotedIdentifier(const QString& name)
{
    QString escaped = name;
    escaped.replace(QLatin1Char('`'), QStringLiteral("``"));
    return QLatin1Char('`') + escaped + QLatin1Char('`');
}

QString commentSafe(QString value)
{
    value.replace(QLatin1Char('\r'), QLatin1Char(' '));
    value.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return value;
}

QString sanitizedDatabaseName(QString name)
{
    if (name.isEmpty())
        return QStringLiteral("database");
    for (QChar& ch : name) {
        const ushort code = ch.unicode();
        const bool allowed = (code >= 'a' && code <= 'z')
                             || (code >= 'A' && code <= 'Z')
                             || (code >= '0' && code <= '9')
                             || ch == QLatin1Char('_')
                             || ch == QLatin1Char('-')
                             || ch == QLatin1Char('.');
        if (!allowed)
            ch = QLatin1Char('_');
    }
    return name;
}

// Экранирование строкового литерала MySQL. Исходный текст уже в UTF-8:
// многобайтные последовательности UTF-8 не содержат ASCII-байтов кавычки,
// обратного слэша и управляющих символов, поэтому их можно копировать как есть.
void appendQuotedUtf8(QByteArray& out, const QByteArray& utf8)
{
    out.append('\'');
    for (const char raw : utf8) {
        const unsigned char ch = static_cast<unsigned char>(raw);
        switch (ch) {
        case 0x00: out.append("\\0"); break;
        case 0x08: out.append("\\b"); break;
        case 0x09: out.append("\\t"); break;
        case 0x0a: out.append("\\n"); break;
        case 0x0d: out.append("\\r"); break;
        case 0x1a: out.append("\\Z"); break;
        case '\'': out.append("\\'"); break;
        case '\\': out.append("\\\\"); break;
        default:   out.append(raw); break;
        }
    }
    out.append('\'');
}

void appendValue(QByteArray& out, const QVariant& value, ValueKind kind)
{
    if (value.isNull()) {
        out.append("NULL");
        return;
    }

    if (kind == ValueKind::Binary) {
        QByteArray bytes;
        if (value.typeId() == QMetaType::QString)
            bytes = value.toString().toLatin1();
        else
            bytes = value.toByteArray();
        out.append("X'");
        out.append(bytes.toHex());
        out.append('\'');
        return;
    }

    QByteArray utf8;
    if (value.typeId() == QMetaType::QByteArray)
        utf8 = value.toByteArray();
    else
        utf8 = value.toString().toUtf8();
    appendQuotedUtf8(out, utf8);
}

Result failed(Result result, const QString& error)
{
    result.ok = false;
    result.error = error;
    return result;
}

} // namespace

QString defaultDirectory()
{
    return QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("backups"));
}

QString suggestedFileName(const QString& databaseName, const QDateTime& when)
{
    return QStringLiteral("%1_%2_data.sql")
        .arg(sanitizedDatabaseName(databaseName.trimmed()),
             when.toString(QStringLiteral("yyyyMMdd_HHmmss")));
}

Result create(const QSqlDatabase& database, const QString& targetPath)
{
    Result result;
    result.filePath = targetPath;

    if (!database.isValid() || !database.isOpen())
        return failed(result, QStringLiteral("База данных не подключена."));
    if (database.driverName() != QLatin1String("QMYSQL"))
        return failed(result,
                      QStringLiteral("Data-only резервная копия доступна только "
                                     "для MySQL (драйвер QMYSQL)."));
    if (targetPath.trimmed().isEmpty())
        return failed(result, QStringLiteral("Не указан путь для резервной копии."));

    const QFileInfo targetInfo(targetPath);
    const QString parentDir = targetInfo.absolutePath();
    if (!QDir().mkpath(parentDir))
        return failed(result, QStringLiteral("Не удалось создать каталог для "
                                             "резервной копии: %1").arg(parentDir));

    QSaveFile file(targetPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return failed(result, QStringLiteral("Не удалось открыть файл для записи: %1")
                                  .arg(file.errorString()));
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    bool inTransaction = false;

    auto rollbackQuietly = [&]() {
        if (!inTransaction)
            return;
        QSqlQuery rollback(database);
        rollback.exec(QStringLiteral("ROLLBACK"));
        inTransaction = false;
    };

    auto fail = [&](const QString& message) {
        rollbackQuietly();
        if (file.isOpen())
            file.cancelWriting();
        return failed(result, message);
    };

    auto writeData = [&](const QByteArray& data) -> bool {
        qint64 offset = 0;
        while (offset < data.size()) {
            const qint64 written =
                file.write(data.constData() + offset, data.size() - offset);
            if (written <= 0)
                return false;
            offset += written;
        }
        return true;
    };

    auto writeText = [&](const QString& text) -> bool {
        return writeData(text.toUtf8());
    };

    // Согласованный снимок всех InnoDB-таблиц: другие пользователи не
    // блокируются, а данные всех таблиц соответствуют одному моменту.
    {
        QSqlQuery tx(database);
        if (!tx.exec(QStringLiteral("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ"))) {
            return fail(QStringLiteral("Не удалось настроить транзакцию MySQL: %1")
                            .arg(tx.lastError().text().trimmed()));
        }
        if (!tx.exec(QStringLiteral("START TRANSACTION WITH CONSISTENT SNAPSHOT"))) {
            return fail(QStringLiteral("Не удалось открыть согласованный снимок "
                                       "MySQL: %1")
                            .arg(tx.lastError().text().trimmed()));
        }
        inTransaction = true;
    }

    QString databaseName;
    {
        QSqlQuery q(database);
        if (!q.exec(QStringLiteral("SELECT DATABASE()")) || !q.next()
            || q.value(0).isNull()) {
            const QString err = q.lastError().text().trimmed();
            q.finish();
            return fail(QStringLiteral("Не удалось определить текущую базу MySQL: %1")
                            .arg(err));
        }
        databaseName = q.value(0).toString();
    }

    QString serverVersion;
    {
        QSqlQuery q(database);
        if (q.exec(QStringLiteral("SELECT VERSION()")) && q.next())
            serverVersion = q.value(0).toString();
    }

    QString schemaVersion;
    {
        QSqlQuery q(database);
        if (q.exec(QStringLiteral("SELECT MAX(`version`) FROM `schema_migrations`"))
            && q.next() && !q.value(0).isNull()) {
            schemaVersion = q.value(0).toString();
        }
    }

    // Список только базовых таблиц: представления и триггеры в data-only
    // дамп не входят и прав SHOW VIEW / TRIGGER не требуют.
    QVector<TableInfo> tables;
    {
        QSqlQuery q(database);
        q.setForwardOnly(true);
        if (!q.exec(QStringLiteral(
                "SELECT TABLE_NAME FROM information_schema.TABLES "
                "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_TYPE = 'BASE TABLE' "
                "ORDER BY TABLE_NAME"))) {
            const QString err = q.lastError().text().trimmed();
            q.finish();
            return fail(QStringLiteral("Не удалось получить список таблиц MySQL: %1")
                            .arg(err));
        }
        while (q.next()) {
            TableInfo info;
            info.name = q.value(0).toString();
            tables.append(info);
        }
        if (q.lastError().isValid()) {
            const QString err = q.lastError().text().trimmed();
            q.finish();
            return fail(QStringLiteral("Ошибка чтения списка таблиц MySQL: %1").arg(err));
        }
    }
    if (tables.isEmpty())
        return fail(QStringLiteral("В текущей базе MySQL нет таблиц для резервного копирования."));

    {
        QHash<QString, int> tableIndex;
        for (int i = 0; i < tables.size(); ++i)
            tableIndex.insert(tables.at(i).name, i);

        QSqlQuery q(database);
        q.setForwardOnly(true);
        if (!q.exec(QStringLiteral(
                "SELECT c.TABLE_NAME, c.COLUMN_NAME, LOWER(c.DATA_TYPE) "
                "FROM information_schema.COLUMNS c "
                "JOIN information_schema.TABLES t "
                "  ON t.TABLE_SCHEMA = c.TABLE_SCHEMA "
                " AND t.TABLE_NAME = c.TABLE_NAME "
                " AND t.TABLE_TYPE = 'BASE TABLE' "
                "WHERE c.TABLE_SCHEMA = DATABASE() "
                "ORDER BY c.TABLE_NAME, c.ORDINAL_POSITION"))) {
            const QString err = q.lastError().text().trimmed();
            q.finish();
            return fail(QStringLiteral("Не удалось получить описание колонок MySQL: %1")
                            .arg(err));
        }
        while (q.next()) {
            const QString tableName = q.value(0).toString();
            const int idx = tableIndex.value(tableName, -1);
            if (idx < 0)
                continue;
            ColumnInfo col;
            col.name = q.value(1).toString();
            col.dataType = q.value(2).toString();
            tables[idx].columns.append(col);
        }
        if (q.lastError().isValid()) {
            const QString err = q.lastError().text().trimmed();
            q.finish();
            return fail(QStringLiteral("Ошибка чтения описания колонок MySQL: %1").arg(err));
        }
    }

    for (const TableInfo& table : tables) {
        if (table.columns.isEmpty()) {
            return fail(QStringLiteral("В таблице `%1` не найдено колонок.")
                            .arg(table.name));
        }
    }

    QByteArray header;
    header += "-- BKO MySQL data-only backup\n";
    header += "-- format: bko-mysql-data/v1\n";
    header += "-- database: " + commentSafe(databaseName).toUtf8() + "\n";
    header += "-- schema_version: " + commentSafe(schemaVersion).toUtf8() + "\n";
    header += "-- server_version: " + commentSafe(serverVersion).toUtf8() + "\n";
    header += "-- created_at: "
              + QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8() + "\n";
    header += "-- tables: " + QByteArray::number(tables.size()) + "\n";
    header += "--\n";
    header += "-- Data only: base tables (DELETE + INSERT). No views, triggers or DDL.\n";
    header += "-- Restore into an initialized schema 35 using the mysql client:\n";
    header += "--   mysql --default-character-set=utf8mb4 -u <user> -p <db> < backup.sql\n";
    header += "--\n";
    header += "SET NAMES utf8mb4;\n";
    header += "SET @OLD_FOREIGN_KEY_CHECKS=@@FOREIGN_KEY_CHECKS, FOREIGN_KEY_CHECKS=0;\n";
    header += "SET @OLD_UNIQUE_CHECKS=@@UNIQUE_CHECKS, UNIQUE_CHECKS=0;\n";
    header += "SET @OLD_SQL_MODE=@@SQL_MODE, SQL_MODE='NO_AUTO_VALUE_ON_ZERO';\n";
    header += "SET @OLD_TIME_ZONE=@@TIME_ZONE, TIME_ZONE='+00:00';\n";
    header += "SET @OLD_AUTOCOMMIT=@@AUTOCOMMIT, AUTOCOMMIT=0;\n";
    header += "START TRANSACTION;\n";
    if (!writeData(header))
        return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                        .arg(file.errorString()));

    qint64 totalRows = 0;

    for (const TableInfo& table : tables) {
        const QString tableSql = quotedIdentifier(table.name);
        const QByteArray tableSqlUtf8 = tableSql.toUtf8();

        QStringList columnNames;
        QStringList selectColumns;
        QVector<ValueKind> kinds;
        columnNames.reserve(table.columns.size());
        selectColumns.reserve(table.columns.size());
        kinds.reserve(table.columns.size());

        for (const ColumnInfo& col : table.columns) {
            columnNames.append(quotedIdentifier(col.name));
            const ValueKind kind = kindForDataType(col.dataType);
            kinds.append(kind);
            const QString ident = quotedIdentifier(col.name);
            if (kind == ValueKind::Cast)
                selectColumns.append(QStringLiteral("CAST(%1 AS CHAR)").arg(ident));
            else
                selectColumns.append(ident);
        }
        const QByteArray columnList = columnNames.join(QStringLiteral(", ")).toUtf8();

        QByteArray tableHeader;
        tableHeader += "\n-- Data for table ";
        tableHeader += commentSafe(table.name).toUtf8();
        tableHeader += "\nDELETE FROM ";
        tableHeader += tableSqlUtf8;
        tableHeader += ";\n";
        if (!writeData(tableHeader))
            return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                            .arg(file.errorString()));

        QByteArray insertPrefix = "INSERT INTO ";
        insertPrefix += tableSqlUtf8;
        insertPrefix += " (";
        insertPrefix += columnList;
        insertPrefix += ") VALUES\n";

        QSqlQuery rowQuery(database);
        rowQuery.setForwardOnly(true);
        const QString selectSql = QStringLiteral("SELECT %1 FROM %2")
            .arg(selectColumns.join(QStringLiteral(", ")), tableSql);
        if (!rowQuery.exec(selectSql)) {
            const QString err = rowQuery.lastError().text().trimmed();
            rowQuery.finish();
            return fail(QStringLiteral("Не удалось прочитать таблицу `%1`: %2")
                            .arg(table.name, err));
        }

        auto formatRow = [&](const QSqlQuery& query, QByteArray* out) {
            QByteArray row;
            row.reserve(table.columns.size() * 12);
            row.append('(');
            for (int i = 0; i < kinds.size(); ++i) {
                if (i > 0)
                    row.append(',');
                appendValue(row, query.value(i), kinds.at(i));
            }
            row.append(')');
            *out = std::move(row);
        };

        QByteArray batch = insertPrefix;
        int batchRows = 0;
        qint64 tableRows = 0;

        auto flushBatch = [&]() -> bool {
            if (batchRows == 0)
                return true;
            batch.append(";\n");
            const bool ok = writeData(batch);
            batch = insertPrefix;
            batchRows = 0;
            return ok;
        };

        auto addRow = [&](const QByteArray& row) -> bool {
            if (batchRows > 0)
                batch.append(",\n");
            batch.append(row);
            ++batchRows;
            ++tableRows;
            ++totalRows;
            if (batchRows >= 100 || batch.size() >= 1024 * 1024)
                return flushBatch();
            return true;
        };

        int idIndex = -1;
        int parentIndex = -1;
        for (int i = 0; i < table.columns.size(); ++i) {
            const QString name = table.columns.at(i).name;
            if (idIndex < 0 && name.compare(QStringLiteral("id"), Qt::CaseInsensitive) == 0)
                idIndex = i;
            if (parentIndex < 0
                && name.compare(QStringLiteral("parent_id"), Qt::CaseInsensitive) == 0)
                parentIndex = i;
        }
        const bool needsParentFirst = idIndex >= 0 && parentIndex >= 0;

        if (!needsParentFirst) {
            while (rowQuery.next()) {
                QByteArray row;
                formatRow(rowQuery, &row);
                if (!addRow(row)) {
                    const QString err = file.errorString();
                    rowQuery.finish();
                    return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                                    .arg(err));
                }
            }
            if (rowQuery.lastError().isValid()) {
                const QString err = rowQuery.lastError().text().trimmed();
                rowQuery.finish();
                return fail(QStringLiteral("Ошибка чтения таблицы `%1`: %2")
                                .arg(table.name, err));
            }
            if (!flushBatch()) {
                return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                                .arg(file.errorString()));
            }
        } else {
            // locations (и любые таблицы с id/parent_id) выгружаются
            // родителями вперёд: триггер иерархии MySQL срабатывает на
            // INSERT даже при FOREIGN_KEY_CHECKS=0.
            QVector<BufferedRow> buffered;
            while (rowQuery.next()) {
                BufferedRow row;
                formatRow(rowQuery, &row.values);
                const QVariant idValue = rowQuery.value(idIndex);
                const QVariant parentValue = rowQuery.value(parentIndex);
                row.id = idValue.isNull() ? QString() : idValue.toString();
                row.parentId = parentValue.isNull() ? QString() : parentValue.toString();
                buffered.append(std::move(row));
            }
            if (rowQuery.lastError().isValid()) {
                const QString err = rowQuery.lastError().text().trimmed();
                rowQuery.finish();
                return fail(QStringLiteral("Ошибка чтения таблицы `%1`: %2")
                                .arg(table.name, err));
            }
            rowQuery.finish();

            QHash<QString, int> idToIndex;
            idToIndex.reserve(buffered.size());
            for (int i = 0; i < buffered.size(); ++i) {
                if (!buffered.at(i).id.isEmpty())
                    idToIndex.insert(buffered.at(i).id, i);
            }

            QHash<QString, QVector<int>> children;
            QVector<int> roots;
            roots.reserve(buffered.size());
            for (int i = 0; i < buffered.size(); ++i) {
                const BufferedRow& row = buffered.at(i);
                if (row.parentId.isEmpty() || !idToIndex.contains(row.parentId)) {
                    roots.append(i);
                } else {
                    children[row.parentId].append(i);
                }
            }

            QVector<int> queue;
            queue.reserve(buffered.size());
            for (int root : roots)
                queue.append(root);
            QVector<bool> visited(buffered.size(), false);
            QVector<int> order;
            order.reserve(buffered.size());

            int head = 0;
            while (head < queue.size()) {
                const int idx = queue.at(head++);
                if (idx < 0 || idx >= buffered.size() || visited.at(idx))
                    continue;
                visited[idx] = true;
                order.append(idx);
                const QString& id = buffered.at(idx).id;
                if (id.isEmpty())
                    continue;
                const auto it = children.constFind(id);
                if (it == children.constEnd())
                    continue;
                for (int child : it.value()) {
                    if (!visited.at(child))
                        queue.append(child);
                }
            }
            // На случай повреждённого цикла в иерархии: не теряем строки.
            for (int i = 0; i < buffered.size(); ++i) {
                if (!visited.at(i)) {
                    visited[i] = true;
                    order.append(i);
                }
            }

            for (int idx : order) {
                if (idx < 0 || idx >= buffered.size())
                    continue;
                if (!addRow(buffered.at(idx).values)) {
                    return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                                    .arg(file.errorString()));
                }
            }
            if (!flushBatch()) {
                return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                                .arg(file.errorString()));
            }
        }

        if (!writeText(QStringLiteral("-- rows: %1\n").arg(tableRows))) {
            return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                            .arg(file.errorString()));
        }
        result.tables.append(table.name);
    }

    QByteArray footer;
    footer += "\n-- rows: " + QByteArray::number(totalRows) + "\n";
    footer += "COMMIT;\n";
    footer += "SET AUTOCOMMIT=@OLD_AUTOCOMMIT;\n";
    footer += "SET FOREIGN_KEY_CHECKS=@OLD_FOREIGN_KEY_CHECKS;\n";
    footer += "SET UNIQUE_CHECKS=@OLD_UNIQUE_CHECKS;\n";
    footer += "SET SQL_MODE=@OLD_SQL_MODE;\n";
    footer += "SET TIME_ZONE=@OLD_TIME_ZONE;\n";
    footer += "-- completed_at: "
              + QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8() + "\n";
    if (!writeData(footer))
        return fail(QStringLiteral("Не удалось записать файл резервной копии: %1")
                        .arg(file.errorString()));

    {
        QSqlQuery done(database);
        if (!done.exec(QStringLiteral("COMMIT"))) {
            const QString err = done.lastError().text().trimmed();
            return fail(QStringLiteral("Не удалось завершить согласованный снимок "
                                       "MySQL: %1").arg(err));
        }
        inTransaction = false;
    }

    if (!file.commit()) {
        return fail(QStringLiteral("Не удалось сохранить файл резервной копии: %1")
                        .arg(file.errorString()));
    }
    QFile::setPermissions(targetPath,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    result.ok = true;
    result.error.clear();
    result.tableCount = tables.size();
    result.rowCount = totalRows;
    result.sizeBytes = QFileInfo(targetPath).size();
    return result;
}

} // namespace MySqlDataBackup
