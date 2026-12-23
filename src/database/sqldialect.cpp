#include "sqldialect.h"

#include <QRegularExpression>

SqlDialect& SqlDialect::instance()
{
    static SqlDialect dialect;
    return dialect;
}

void SqlDialect::setBackend(DbBackend backend)
{
    m_backend = backend;
}

DbBackend SqlDialect::backend() const
{
    return m_backend;
}

bool SqlDialect::isMySQL() const
{
    return m_backend == DbBackend::MySQL;
}

QString SqlDialect::quoteIdentifier(const QString& name) const
{
    if (isMySQL())
        return QLatin1Char('`') + QString(name).replace(QLatin1Char('`'), QStringLiteral("``"))
               + QLatin1Char('`');
    return QLatin1Char('"') + QString(name).replace(QLatin1Char('"'), QStringLiteral("\"\""))
           + QLatin1Char('"');
}

QString SqlDialect::translate(const QString& sql) const
{
    if (!isMySQL() || sql.isEmpty())
        return sql;

    QString result = sql;

    // INSERT OR IGNORE / INSERT OR REPLACE.
    static const QRegularExpression insertIgnore(
        QStringLiteral("\\bINSERT\\s+OR\\s+IGNORE\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression insertReplace(
        QStringLiteral("\\bINSERT\\s+OR\\s+REPLACE\\b"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(insertIgnore, QStringLiteral("INSERT IGNORE"));
    result.replace(insertReplace, QStringLiteral("REPLACE"));

    // SQLite COLLATE NOCASE -> MySQL case-insensitive collation.
    static const QRegularExpression collateNoCase(
        QStringLiteral("\\bCOLLATE\\s+NOCASE\\b"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(collateNoCase, QStringLiteral("COLLATE utf8mb4_0900_ai_ci"));

    // Schema fragments; harmless for runtime queries.
    static const QRegularExpression autoincrement(
        QStringLiteral("\\bAUTOINCREMENT\\b"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(autoincrement, QStringLiteral("AUTO_INCREMENT"));

    // SQLite GLOB-шаблон начала строки цифрой -> MySQL REGEXP.
    static const QRegularExpression globDigits(
        QStringLiteral("\\bGLOB\\s+'\\[0-9\\]\\*'"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(globDigits, QStringLiteral("REGEXP '^[0-9]'"));

    // SQLite date/time helpers used in a few queries.
    static const QRegularExpression datetimeNow(
        QStringLiteral("\\bdatetime\\s*\\(\\s*'now'\\s*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dateNow(
        QStringLiteral("\\bdate\\s*\\(\\s*'now'\\s*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(datetimeNow, QStringLiteral("CURRENT_TIMESTAMP"));
    result.replace(dateNow, QStringLiteral("CURRENT_DATE"));

    // SQLite julianday(a) - julianday(b) -> MySQL DATEDIFF(a, b).
    static const QRegularExpression julianDiff(
        QStringLiteral("\\bjulianday\\s*\\(([^()]*)\\)\\s*-\\s*julianday\\s*\\(([^()]*)\\)"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(julianDiff, QStringLiteral("DATEDIFF(\\1, \\2)"));

    // DATEDIFF уже возвращает целое число - внешний CAST не нужен.
    static const QRegularExpression castDateDiff(
        QStringLiteral("\\bCAST\\s*\\(\\s*(DATEDIFF\\s*\\([^()]*\\))\\s+AS\\s+INTEGER\\s*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(castDateDiff, QStringLiteral("\\1"));

    // Simple CAST(... AS TEXT/INTEGER). Complex nested expressions are
    // patched individually where they occur (reports).
    static const QRegularExpression castText(
        QStringLiteral("\\bCAST\\s*\\(([^()]*)\\s+AS\\s+TEXT\\s*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression castInteger(
        QStringLiteral("\\bCAST\\s*\\(([^()]*)\\s+AS\\s+INTEGER\\s*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    result.replace(castText, QStringLiteral("CAST(\\1 AS CHAR)"));
    result.replace(castInteger, QStringLiteral("CAST(\\1 AS SIGNED)"));

    // SQLite UPSERT -> MySQL ON DUPLICATE KEY UPDATE.
    static const QRegularExpression onConflict(
        QStringLiteral("\\bON\\s+CONFLICT\\s*\\([^)]*\\)\\s+DO\\s+UPDATE\\s+SET\\s+"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = onConflict.match(result);
    if (match.hasMatch()) {
        result.replace(match.capturedStart(), match.capturedLength(),
                       QStringLiteral("ON DUPLICATE KEY UPDATE "));
        static const QRegularExpression excludedRef(
            QStringLiteral("\\bexcluded\\.([A-Za-z_][A-Za-z0-9_]*)"),
            QRegularExpression::CaseInsensitiveOption);
        result.replace(excludedRef, QStringLiteral("VALUES(\\1)"));
    }

    return result;
}
