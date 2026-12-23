#include "dbquery.h"
#include "sqldialect.h"

DbQuery::DbQuery()
    : QSqlQuery()
{
}

DbQuery::DbQuery(QSqlDatabase db)
    : QSqlQuery(db)
{
}

DbQuery::DbQuery(const QString& query, QSqlDatabase db)
    : QSqlQuery(db)
{
    if (!query.isEmpty())
        QSqlQuery::exec(SqlDialect::instance().translate(query));
}

bool DbQuery::prepare(const QString& query)
{
    return QSqlQuery::prepare(SqlDialect::instance().translate(query));
}

bool DbQuery::exec(const QString& query)
{
    return QSqlQuery::exec(SqlDialect::instance().translate(query));
}

bool DbQuery::exec()
{
    return QSqlQuery::exec();
}
