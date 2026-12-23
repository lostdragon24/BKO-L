#ifndef DBQUERY_H
#define DBQUERY_H

#include <QSqlQuery>
#include <QSqlDatabase>
#include <QString>

/**
 * QSqlQuery с централизованным переводом SQLite-диалекта в MySQL.
 *
 * Заменяет QSqlQuery в коде приложения. Для SQLite перевод - no-op;
 * для MySQL перед prepare()/exec() вызывается SqlDialect::translate().
 */
class DbQuery : public QSqlQuery
{
public:
    DbQuery();
    explicit DbQuery(QSqlDatabase db);
    explicit DbQuery(const QString& query,
                     QSqlDatabase db = QSqlDatabase());

    bool prepare(const QString& query);
    bool exec(const QString& query);
    bool exec();
};

#endif // DBQUERY_H
