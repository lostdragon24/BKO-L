#include "bkoimporter.h"

#include "modules/equipmentops/componentdict.h"  // этап 21: автопополнение справочников

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTextStream>
#include <QVector>

#include <exception>
#include "database/dbquery.h"

namespace {

// ---------------------------------------------------------------------
// Текст / кодировка
// ---------------------------------------------------------------------

/** Таблица Windows-1251 для байтов 0x80..0xFF. */
const ushort kCp1251[128] = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021,
    0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7,
    0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7,
    0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417,
    0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
    0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427,
    0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437,
    0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447,
    0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F
};

bool hasCyrillic(const QString &s)
{
    for (QChar c : s) {
        const ushort u = c.unicode();
        if (u >= 0x0400 && u <= 0x04FF)
            return true;
    }
    return false;
}

bool hasHighLatin1(const QString &s)
{
    for (QChar c : s) {
        if (c.unicode() >= 0x80 && c.unicode() <= 0xFF)
            return true;
    }
    return false;
}

/** Одна строка значения, без переводов строк и мусорных NUL. */

QString normalizedDate(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.isEmpty())
        return QString();

    // MySQL-дампы часто содержат "нулевые" даты.
    if (s.startsWith("0000-00-00") || s.startsWith("0000/00/00"))
        return QString();

    // ISO с временем: оставляем только дату.
    if (s.size() >= 10 && s.at(4) == '-' && s.at(7) == '-') {
        const QString d = s.left(10);
        QDate date = QDate::fromString(d, "yyyy-MM-dd");
        if (date.isValid() && date.year() > 1900)
            return date.toString(Qt::ISODate);
    }

    static const QStringList formats = {
        "dd.MM.yyyy", "d.M.yyyy", "dd/MM/yyyy", "d/M/yyyy",
        "yyyy.MM.dd", "yyyy/MM/dd", "dd-MM-yyyy"
    };
    for (const QString &fmt : formats) {
        QString part = s;
        const int dot = part.indexOf(' ');
        if (dot > 0)
            part = part.left(dot);
        const QDate date = QDate::fromString(part, fmt);
        if (date.isValid() && date.year() > 1900)
            return date.toString(Qt::ISODate);
    }
    return QString();
}

QString dateOrToday(const QString &raw)
{
    const QString d = normalizedDate(raw);
    return d.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : d;
}

bool truthy(const QString &s)
{
    const QString v = s.trimmed().toLower();
    return v == "1" || v == "true" || v == "yes" || v == "да" ||
           v == "y" || v == "on";
}

QString firstNonEmpty(const QStringList &values)
{
    for (const QString &v : values) {
        if (!v.trimmed().isEmpty())
            return v.trimmed();
    }
    return QString();
}

/** Число с мягким разбором: запятая как разделитель дробной части. */
double flexibleNumber(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.isEmpty())
        return 0.0;
    s.replace(',', '.');
    bool ok = false;
    const double v = s.toDouble(&ok);
    return ok ? v : 0.0;
}

/** Только цифры (номера поставщиков и т.п.). */
bool isNumericOnly(const QString &s)
{
    if (s.trimmed().isEmpty())
        return false;
    for (QChar c : s.trimmed()) {
        if (!c.isDigit())
            return false;
    }
    return true;
}

/**
 * Дата из legacy-разборов вида день/месяц/год строками (Garantia_sis).
 * Защита: любые пропуски/невалидные значения дают пустую строку.
 */
QString legacyDmyDate(const QString &day, const QString &month, const QString &year)
{
    const int d = day.trimmed().toInt();
    const int m = month.trimmed().toInt();
    const int y = year.trimmed().toInt();
    if (y < 1900 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31)
        return QString();
    const QDate date(y, m, d);
    if (!date.isValid())
        return QString();
    return date.toString(Qt::ISODate);
}

/** Дата-время legacy (yyyy-MM-dd HH:mm:ss); иначе ISO-дата. */
QString normalizedDateTime(const QString &raw)
{
    const QString s = raw.trimmed();
    if (s.isEmpty() || s.startsWith(QStringLiteral("0000-00-00")))
        return QString();

    static const QStringList formats = {
        "yyyy-MM-dd HH:mm:ss", "yyyy-MM-ddTHH:mm:ss", "yyyy-MM-dd HH:mm"
    };
    for (const QString &fmt : formats) {
        const QDateTime dt = QDateTime::fromString(s.left(19), fmt);
        if (dt.isValid())
            return dt.toString(Qt::ISODate);
    }

    // Дата без времени.
    const QString d = normalizedDate(s);
    if (!d.isEmpty())
        return d;

    // dd.MM.yyyy HH:mm и родственные: отрезаем время и разбираем дату.
    const int space = s.indexOf(' ');
    if (space > 0)
        return normalizedDate(s.left(space));
    return QString();
}

// ---------------------------------------------------------------------
// Разбор SQL-дампа MySQL
// ---------------------------------------------------------------------

/** Разбить SQL-текст на инструкции, не трогая строки и комментарии. */
QStringList splitStatements(const QString &sql)
{
    QStringList statements;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool inBacktick = false;
    bool inLineComment = false;
    bool inBlockComment = false;

    for (int i = 0; i < sql.size(); ++i) {
        const QChar c = sql.at(i);
        const QChar next = (i + 1 < sql.size()) ? sql.at(i + 1) : QChar();

        if (inLineComment) {
            if (c == '\n')
                inLineComment = false;
            continue;
        }
        if (inBlockComment) {
            if (c == '*' && next == '/') {
                inBlockComment = false;
                ++i;
            }
            continue;
        }
        if (!inSingle && !inDouble && !inBacktick) {
            if (c == '-' && next == '-' && (i == 0 || sql.at(i - 1).isSpace())) {
                inLineComment = true;
                ++i;
                continue;
            }
            if (c == '#') {
                inLineComment = true;
                continue;
            }
            if (c == '/' && next == '*') {
                inBlockComment = true;
                ++i;
                continue;
            }
            if (c == ';') {
                if (!current.trimmed().isEmpty())
                    statements << current;
                current.clear();
                continue;
            }
        }

        if (c == '\'' && !inDouble && !inBacktick)
            inSingle = !inSingle;
        else if (c == '"' && !inSingle && !inBacktick)
            inDouble = !inDouble;
        else if (c == '`' && !inSingle && !inDouble)
            inBacktick = !inBacktick;

        current.append(c);
    }
    if (!current.trimmed().isEmpty())
        statements << current;
    return statements;
}

int findMatchingParen(const QString &s, int openPos)
{
    int depth = 0;
    bool inSingle = false;
    bool inDouble = false;
    bool inBacktick = false;
    for (int i = openPos; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == '\'' && !inDouble && !inBacktick) {
            // Учитываем экранирование и удвоенные кавычки.
            if (inSingle && i + 1 < s.size() && s.at(i + 1) == '\'') {
                ++i;
                continue;
            }
            inSingle = !inSingle;
        } else if (c == '"' && !inSingle && !inBacktick) {
            if (inDouble && i + 1 < s.size() && s.at(i + 1) == '"') {
                ++i;
                continue;
            }
            inDouble = !inDouble;
        } else if (c == '`' && !inSingle && !inDouble) {
            inBacktick = !inBacktick;
        } else if (!inSingle && !inDouble && !inBacktick) {
            if (c == '(')
                ++depth;
            else if (c == ')') {
                --depth;
                if (depth == 0)
                    return i;
            }
        }
    }
    return -1;
}

QString parseQuoted(const QString &s, int &i, QChar quote)
{
    // Дампы BKO используют SQL-стандартное экранирование кавычек
    // удвоением ("") и НЕ применяют backslash-escape MySQL: одиночный
    // обратный слэш - обычный символ значения (например, "C:\" или "\").
    // Это согласовано с findMatchingParen()/splitStatements(), которые
    // тоже не трактуют '\' как escape.
    QString out;
    ++i; // открывающая кавычка
    while (i < s.size()) {
        const QChar c = s.at(i);
        if (c == quote) {
            if (i + 1 < s.size() && s.at(i + 1) == quote) {
                out.append(quote);
                i += 2;
                continue;
            }
            ++i;
            break;
        }
        out.append(c);
        ++i;
    }
    return out;
}

/** Разобрать VALUES-кортежи. Возвращает список строк. */
QList<QVariantList> parseTuples(const QString &s, int start)
{
    QList<QVariantList> rows;
    int i = start;
    const int n = s.size();

    while (i < n) {
        while (i < n && (s.at(i).isSpace() || s.at(i) == ','))
            ++i;
        if (i >= n || s.at(i) != '(')
            break;
        ++i;

        QVariantList row;
        bool closed = false;
        while (i < n) {
            while (i < n && s.at(i).isSpace())
                ++i;
            if (i >= n)
                break;
            if (s.at(i) == ')') {
                ++i;
                closed = true;
                break;
            }

            QVariant value;
            const QChar c = s.at(i);
            if (c == '\'' || c == '"') {
                value = parseQuoted(s, i, c);
            } else if (s.mid(i, 4).compare("NULL", Qt::CaseInsensitive) == 0 &&
                       (i + 4 >= n || !s.at(i + 4).isLetterOrNumber())) {
                value = QVariant();
                i += 4;
            } else if (s.mid(i, 7).compare("_binary", Qt::CaseInsensitive) == 0) {
                i += 7;
                while (i < n && s.at(i).isSpace())
                    ++i;
                if (i < n && (s.at(i) == '\'' || s.at(i) == '"'))
                    value = parseQuoted(s, i, s.at(i));
                else
                    value = QVariant();
            } else {
                const int begin = i;
                int depth = 0;
                while (i < n) {
                    const QChar ch = s.at(i);
                    if (ch == '(')
                        ++depth;
                    else if (ch == ')') {
                        if (depth == 0)
                            break;
                        --depth;
                    } else if (ch == ',' && depth == 0) {
                        break;
                    }
                    ++i;
                }
                const QString raw = s.mid(begin, i - begin).trimmed();
                if (raw.isEmpty() || raw.compare("NULL", Qt::CaseInsensitive) == 0)
                    value = QVariant();
                else
                    value = raw;
            }

            row << value;

            while (i < n && s.at(i).isSpace())
                ++i;
            if (i < n && s.at(i) == ',') {
                ++i;
                continue;
            }
            if (i < n && s.at(i) == ')') {
                ++i;
                closed = true;
                break;
            }
            break;
        }

        if (closed)
            rows << row;
        else
            break;
    }
    return rows;
}

/** Извлечь имена колонок из CREATE TABLE. */
QStringList parseCreateColumns(const QString &statement)
{
    static const QRegularExpression tableRe(
        R"(^\s*CREATE\s+TABLE\s+(?:IF\s+NOT\s+EXISTS\s+)?`?([A-Za-z0-9_]+)`?)",
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = tableRe.match(statement);
    if (!m.hasMatch())
        return {};

    const int open = statement.indexOf('(', m.capturedEnd());
    if (open < 0)
        return {};
    const int close = findMatchingParen(statement, open);
    if (close < 0)
        return {};

    const QString body = statement.mid(open + 1, close - open - 1);

    // Колонки могут быть записаны как по одной на строку (mysqldump),
    // так и несколькими в строке. Режем тело CREATE TABLE по запятым
    // верхнего уровня, не задевая varchar(60), enum('a','b') и DEFAULT.
    QStringList defs;
    int start = 0;
    int depth = 0;
    bool inSingle = false;
    bool inDouble = false;
    bool inBacktick = false;
    for (int i = 0; i < body.size(); ++i) {
        const QChar c = body.at(i);
        if (inSingle) {
            if (c == QLatin1Char('\'')) {
                if (i + 1 < body.size() && body.at(i + 1) == QLatin1Char('\''))
                    ++i;
                else
                    inSingle = false;
            }
            continue;
        }
        if (inDouble) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < body.size() && body.at(i + 1) == QLatin1Char('"'))
                    ++i;
                else
                    inDouble = false;
            }
            continue;
        }
        if (inBacktick) {
            if (c == QLatin1Char('`'))
                inBacktick = false;
            continue;
        }
        if (c == QLatin1Char('\''))
            inSingle = true;
        else if (c == QLatin1Char('"'))
            inDouble = true;
        else if (c == QLatin1Char('`'))
            inBacktick = true;
        else if (c == QLatin1Char('('))
            ++depth;
        else if (c == QLatin1Char(')'))
            --depth;
        else if (c == QLatin1Char(',') && depth == 0) {
            defs << body.mid(start, i - start);
            start = i + 1;
        }
    }
    defs << body.mid(start);

    static const QRegularExpression keyRe(
        R"(^\s*(PRIMARY|UNIQUE|KEY|CONSTRAINT|INDEX|FOREIGN|FULLTEXT|SPATIAL)\b)",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression backtickRe(R"(^\s*`([^`]+)`\s+)");
    static const QRegularExpression plainRe(
        R"(^\s*([A-Za-z_][A-Za-z0-9_]*)\s+(?:varchar|char|text|tinytext|mediumtext|longtext|int|bigint|smallint|tinyint|decimal|numeric|double|float|datetime|date|timestamp|time|year|blob|varbinary|binary|enum|set|bit|bool|boolean|json))",
        QRegularExpression::CaseInsensitiveOption);

    QStringList columns;
    for (const QString &def : defs) {
        if (keyRe.match(def).hasMatch())
            continue;
        QRegularExpressionMatch cm = backtickRe.match(def);
        if (cm.hasMatch()) {
            columns << cm.captured(1);
            continue;
        }
        cm = plainRe.match(def);
        if (cm.hasMatch())
            columns << cm.captured(1);
    }
    return columns;
}

class SqliteBkoSource : public BkoSource
{
public:
    explicit SqliteBkoSource(const QString &filePath)
        : m_path(filePath)
        , m_connectionName(QStringLiteral("bko_import_src_%1")
                               .arg(reinterpret_cast<quintptr>(this)))
    {
    }

    ~SqliteBkoSource() override
    {
        if (m_db.isOpen())
            m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }

    bool open(QString *error)
    {
        m_db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
        m_db.setDatabaseName(m_path);
        m_db.setConnectOptions("QSQLITE_OPEN_READONLY");
        if (!m_db.open()) {
            if (error)
                *error = m_db.lastError().text();
            return false;
        }

        DbQuery q(m_db);
        if (!q.exec("SELECT name FROM sqlite_master WHERE type IN ('table','view')")) {
            if (error)
                *error = q.lastError().text();
            return false;
        }
        while (q.next()) {
            const QString name = q.value(0).toString();
            if (name.startsWith("sqlite_", Qt::CaseInsensitive))
                continue;
            m_tables << name;
            m_byLower.insert(name.toLower(), name);
        }
        return true;
    }

    QString kind() const override { return QStringLiteral("SQLite"); }
    QString path() const override { return m_path; }
    QStringList tableNames() const override { return m_tables; }
    bool hasTable(const QString &name) const override
    {
        return m_byLower.contains(name.toLower());
    }

    const BkoTable *table(const QString &name) const override
    {
        const QString lower = name.toLower();
        auto it = m_cache.find(lower);
        if (it != m_cache.end())
            return &it.value();

        auto nameIt = m_byLower.constFind(lower);
        if (nameIt == m_byLower.constEnd())
            return nullptr;

        BkoTable t;
        t.name = nameIt.value();
        DbQuery q(m_db);
        if (!q.exec(QStringLiteral("SELECT * FROM \"%1\"").arg(t.name)))
            return nullptr;

        const int count = q.record().count();
        for (int i = 0; i < count; ++i)
            t.columns << q.record().fieldName(i);
        while (q.next()) {
            QVariantList row;
            for (int i = 0; i < count; ++i)
                row << q.value(i);
            t.rows << row;
        }
        m_cache.insert(lower, t);
        return &m_cache[lower];
    }

    int rowCount(const QString &name) const override
    {
        const BkoTable *t = table(name);
        return t ? t->rows.size() : 0;
    }

private:
    QString m_path;
    QString m_connectionName;
    mutable QSqlDatabase m_db;
    QStringList m_tables;
    QHash<QString, QString> m_byLower;
    mutable QHash<QString, BkoTable> m_cache;
};

class SqlDumpBkoSource : public BkoSource
{
public:
    explicit SqlDumpBkoSource(const QString &filePath) : m_path(filePath) {}

    bool open(QString *error)
    {
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = file.errorString();
            return false;
        }
        const QByteArray data = file.readAll();
        file.close();
        if (data.isEmpty()) {
            if (error)
                *error = QStringLiteral("Файл пуст");
            return false;
        }

        const QString sql = QString::fromUtf8(data);
        const QStringList statements = splitStatements(sql);
        for (const QString &stmt : statements) {
            const QString head = stmt.trimmed().left(64).toUpper();
            if (head.startsWith("CREATE TABLE"))
                parseCreate(stmt);
            else if (head.startsWith("INSERT INTO") || head.startsWith("REPLACE INTO"))
                parseInsert(stmt);
        }

        if (m_tables.isEmpty()) {
            if (error)
                *error = QStringLiteral("В дампе не найдено ни одной таблицы BKO");
            return false;
        }
        return true;
    }

    QString kind() const override { return QStringLiteral("SQL-дамп MySQL"); }
    QString path() const override { return m_path; }
    QStringList tableNames() const override { return m_tables; }
    bool hasTable(const QString &name) const override
    {
        return m_byLower.contains(name.toLower());
    }
    const BkoTable *table(const QString &name) const override
    {
        auto it = m_byLower.constFind(name.toLower());
        if (it == m_byLower.constEnd())
            return nullptr;
        auto cacheIt = m_cache.constFind(it.value());
        if (cacheIt == m_cache.constEnd())
            return nullptr;
        return &cacheIt.value();
    }
    int rowCount(const QString &name) const override
    {
        const BkoTable *t = table(name);
        return t ? t->rows.size() : 0;
    }

private:
    void parseCreate(const QString &statement)
    {
        static const QRegularExpression re(
            R"(^\s*CREATE\s+TABLE\s+(?:IF\s+NOT\s+EXISTS\s+)?`?([A-Za-z0-9_]+)`?)",
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch m = re.match(statement);
        if (!m.hasMatch())
            return;
        const QString name = m.captured(1);
        const QStringList columns = parseCreateColumns(statement);
        if (columns.isEmpty())
            return;
        const QString lower = name.toLower();
        if (!m_byLower.contains(lower)) {
            m_tables << name;
            m_byLower.insert(lower, name);
        }
        const QString canonical = m_byLower.value(lower);
        BkoTable &t = m_cache[canonical];
        t.name = canonical;
        t.columns = columns;
    }

    void parseInsert(const QString &statement)
    {
        static const QRegularExpression re(
            R"(^\s*(?:INSERT|REPLACE)\s+(?:IGNORE\s+)?INTO\s+`?([A-Za-z0-9_]+)`?)",
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch m = re.match(statement);
        if (!m.hasMatch())
            return;

        const QString name = m.captured(1);
        int pos = m.capturedEnd();
        const int n = statement.size();
        while (pos < n && statement.at(pos).isSpace())
            ++pos;

        QStringList columns;
        if (pos < n && statement.at(pos) == '(') {
            const int close = findMatchingParen(statement, pos);
            if (close < 0)
                return;
            const QString colPart = statement.mid(pos + 1, close - pos - 1);
            static const QRegularExpression colRe(R"(`([^`]+)`|([A-Za-z_][A-Za-z0-9_]*))");
            auto it = colRe.globalMatch(colPart);
            while (it.hasNext()) {
                const QRegularExpressionMatch cm = it.next();
                columns << (cm.captured(1).isEmpty() ? cm.captured(2) : cm.captured(1));
            }
            pos = close + 1;
        }

        static const QRegularExpression valuesRe(
            R"(\bVALUES\b)", QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch vm = valuesRe.match(statement, pos);
        if (!vm.hasMatch())
            return;
        pos = vm.capturedEnd();

        const QString lower = name.toLower();
        if (!m_byLower.contains(lower)) {
            m_tables << name;
            m_byLower.insert(lower, name);
        }
        const QString canonical = m_byLower.value(lower);
        BkoTable &t = m_cache[canonical];
        if (t.name.isEmpty())
            t.name = canonical;
        if (t.columns.isEmpty()) {
            if (columns.isEmpty())
                return;
            t.columns = columns;
        }

        // Сопоставляем порядок колонок INSERT с каноническим порядком таблицы.
        QVector<int> columnMap;
        columnMap.reserve(t.columns.size());
        for (const QString &canonicalColumn : t.columns) {
            int idx = -1;
            for (int i = 0; i < columns.size(); ++i) {
                if (columns.at(i).compare(canonicalColumn, Qt::CaseInsensitive) == 0) {
                    idx = i;
                    break;
                }
            }
            columnMap << idx;
        }

        const QList<QVariantList> rows = parseTuples(statement, pos);
        t.rows.reserve(t.rows.size() + rows.size());
        for (const QVariantList &row : rows) {
            QVariantList fixed;
            fixed.reserve(t.columns.size());
            for (int idx : columnMap)
                fixed << (idx >= 0 && idx < row.size() ? row.at(idx) : QVariant());
            t.rows << fixed;
        }
    }

    QString m_path;
    QStringList m_tables;
    QHash<QString, QString> m_byLower;
    QHash<QString, BkoTable> m_cache;
};

// ---------------------------------------------------------------------
// Импортёр
// ---------------------------------------------------------------------

/** Результат классификации legacy-записи kompy. */
struct LegacyClassification
{
    QString typeName;   // канонический тип в equipment_types
    QString category;   // каноническая категория
    QString legacyTag;  // исходный TipTehn (для legacy_type_tag)
};

/**
 * Классификация по TipTehn, а не по русскому тексту TIP_COMPA.
 * Значения тегов и категорий согласованы с seed_sqlite.sql и
 * миграцией v24 (KEYB/MOUSE/SOUND не должны становиться Телефоном).
 * Для неизвестных/пустых тегов остаётся текстовая эвристика.
 */
LegacyClassification classifyLegacy(const QString &tip, const QString &model)
{
    const QString tag = tip.trimmed().toLower();
    const QString m = model.toLower();

    auto make = [&](const QString &typeName, const QString &category,
                    bool keepTag = true) {
        LegacyClassification c;
        c.typeName = typeName;
        c.category = category;
        c.legacyTag = keepTag ? tip.trimmed() : QString();
        return c;
    };
    auto is = [&](const char *t) { return tag == QLatin1String(t); };

    // --- Точные legacy-теги BKO -------------------------------------
    if (is("pc")) {
        // TIP_COMPA уточняет назначение системного блока.
        if (m.contains(QStringLiteral("сервер")) || m.contains(QLatin1String("server")))
            return make(QStringLiteral("Сервер"), QStringLiteral("server"));
        if (m.contains(QStringLiteral("ноутбук")) || m.contains(QStringLiteral("нетбук"))
            || m.contains(QLatin1String("laptop")))
            return make(QStringLiteral("Ноутбук"), QStringLiteral("pc"));
        return make(QStringLiteral("АРМ (Рабочая станция)"), QStringLiteral("pc"));
    }
    if (is("printer"))
        return make(QStringLiteral("Принтер"), QStringLiteral("printer"));
    if (is("mfu"))
        return make(QStringLiteral("МФУ"), QStringLiteral("printer"));
    if (is("kopir"))
        return make(QStringLiteral("Копир"), QStringLiteral("printer"));
    if (is("monitor"))
        return make(QStringLiteral("Монитор"), QStringLiteral("monitor"));
    if (is("net")) {
        if (m.contains(QStringLiteral("маршрут")) || m.contains(QLatin1String("router")))
            return make(QStringLiteral("Маршрутизатор"), QStringLiteral("network"));
        return make(QStringLiteral("Коммутатор"), QStringLiteral("network"));
    }
    if (is("scaner") || is("scanner"))
        return make(QStringLiteral("Сканер"), QStringLiteral("scaner"));
    if (is("fax"))
        return make(QStringLiteral("Факс"), QStringLiteral("peripheral"));
    if (is("phone"))
        return make(QStringLiteral("Телефон"), QStringLiteral("peripheral"));
    if (is("keyb"))
        return make(QStringLiteral("Клавиатура"), QStringLiteral("peripheral"));
    if (is("mouse"))
        return make(QStringLiteral("Мышь"), QStringLiteral("peripheral"));
    if (is("ibp") || is("ups"))
        return make(QStringLiteral("ИБП"), QStringLiteral("ups"));
    if (is("server"))
        return make(QStringLiteral("Сервер"), QStringLiteral("server"));
    // OT/PHOTO/ZIP/USB/SOUND/FS/CNT и прочие неклассифицированные
    // legacy-теги - единый тип Прочее оборудование.
    if (is("ot") || is("photo") || is("zip") || is("usb") || is("sound")
        || is("fs") || is("cnt"))
        return make(QStringLiteral("Прочее оборудование"), QStringLiteral("other"));

    // --- Неизвестный/пустой TipTehn: текстовая эвристика -------------
    const QString s = tag + QLatin1Char(' ') + m;
    auto fallback = [&](const QString &typeName, const QString &category) {
        return make(typeName, category, false);
    };
    if (s.contains(QStringLiteral("сервер")) || s.contains(QLatin1String("server")))
        return fallback(QStringLiteral("Сервер"), QStringLiteral("server"));
    if (s.contains(QStringLiteral("ноутбук")) || s.contains(QStringLiteral("нетбук"))
        || s.contains(QLatin1String("laptop")))
        return fallback(QStringLiteral("Ноутбук"), QStringLiteral("pc"));
    if (s.contains(QStringLiteral("сканер")) || s.contains(QLatin1String("scanner"))
        || s.contains(QLatin1String("scaner")))
        return fallback(QStringLiteral("Сканер"), QStringLiteral("scaner"));
    if (s.contains(QStringLiteral("мфу")) || s.contains(QLatin1String("mfu")))
        return fallback(QStringLiteral("МФУ"), QStringLiteral("printer"));
    if (s.contains(QStringLiteral("копир")) || s.contains(QLatin1String("copier"))
        || s.contains(QLatin1String("kopir")))
        return fallback(QStringLiteral("Копир"), QStringLiteral("printer"));
    if (s.contains(QStringLiteral("принтер")) || s.contains(QLatin1String("printer"))
        || s.contains(QStringLiteral("плоттер")) || s.contains(QLatin1String("plotter")))
        return fallback(QStringLiteral("Принтер"), QStringLiteral("printer"));
    if (s.contains(QStringLiteral("монитор")) || s.contains(QLatin1String("monitor")))
        return fallback(QStringLiteral("Монитор"), QStringLiteral("monitor"));
    if (s.contains(QStringLiteral("маршрут")) || s.contains(QLatin1String("router")))
        return fallback(QStringLiteral("Маршрутизатор"), QStringLiteral("network"));
    if (s.contains(QStringLiteral("коммутатор")) || s.contains(QStringLiteral("свитч"))
        || s.contains(QStringLiteral("сетев")) || s.contains(QLatin1String("switch"))
        || s.contains(QLatin1String("network")))
        return fallback(QStringLiteral("Коммутатор"), QStringLiteral("network"));
    if (s.contains(QStringLiteral("ибп")) || s.contains(QLatin1String("ups"))
        || s.contains(QStringLiteral("батаре")))
        return fallback(QStringLiteral("ИБП"), QStringLiteral("ups"));
    if (s.contains(QStringLiteral("клавиат")) || s.contains(QLatin1String("keyboard")))
        return fallback(QStringLiteral("Клавиатура"), QStringLiteral("peripheral"));
    if (s.contains(QStringLiteral("мышь")) || s.contains(QLatin1String("mouse")))
        return fallback(QStringLiteral("Мышь"), QStringLiteral("peripheral"));
    if (s.contains(QStringLiteral("факс")) || s.contains(QLatin1String("fax")))
        return fallback(QStringLiteral("Факс"), QStringLiteral("peripheral"));
    if (s.contains(QStringLiteral("телефон")) || s.contains(QLatin1String("phone")))
        return fallback(QStringLiteral("Телефон"), QStringLiteral("peripheral"));
    if (s.contains(QStringLiteral("арм")) || s.contains(QStringLiteral("компьютер"))
        || s.contains(QStringLiteral("системный блок"))
        || s.contains(QStringLiteral("рабочая станция"))
        || s.contains(QStringLiteral(" пк")) || s.contains(QStringLiteral("пк ")))
        return fallback(QStringLiteral("АРМ (Рабочая станция)"), QStringLiteral("pc"));
    return fallback(QStringLiteral("Прочее оборудование"), QStringLiteral("other"));
}

} // namespace

// ---------------------------------------------------------------------
// BkoTable
// ---------------------------------------------------------------------

int BkoTable::columnIndex(const QString &column) const
{
    for (int i = 0; i < columns.size(); ++i) {
        if (columns.at(i).compare(column, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

QVariant BkoTable::cell(int row, const QString &column) const
{
    if (row < 0 || row >= rows.size())
        return QVariant();
    const int col = columnIndex(column);
    if (col < 0 || col >= rows.at(row).size())
        return QVariant();
    return rows.at(row).at(col);
}

QString BkoTable::text(int row, const QString &column) const
{
    return cell(row, column).toString().trimmed();
}

double BkoTable::number(int row, const QString &column) const
{
    return cell(row, column).toDouble();
}

int BkoTable::integer(int row, const QString &column) const
{
    return cell(row, column).toInt();
}

// ---------------------------------------------------------------------
// BkoSource
// ---------------------------------------------------------------------

std::unique_ptr<BkoSource> BkoSource::open(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Не удалось открыть файл: %1").arg(file.errorString());
        return nullptr;
    }
    const QByteArray head = file.read(8192);
    file.close();

    const bool isSqlite = head.startsWith("SQLite format 3") ||
                          QFileInfo(path).suffix().compare("db", Qt::CaseInsensitive) == 0 ||
                          QFileInfo(path).suffix().compare("sqlite", Qt::CaseInsensitive) == 0 ||
                          QFileInfo(path).suffix().compare("sqlite3", Qt::CaseInsensitive) == 0;
    if (isSqlite) {
        auto src = std::make_unique<SqliteBkoSource>(path);
        QString err;
        if (src->open(&err))
            return src;
        if (error)
            *error = err;
        return nullptr;
    }

    auto dump = std::make_unique<SqlDumpBkoSource>(path);
    QString err;
    if (dump->open(&err))
        return dump;
    if (error)
        *error = err;
    return nullptr;
}

// ---------------------------------------------------------------------
// BkoImporter::Context
// ---------------------------------------------------------------------

struct BkoImporter::Context
{
    Context(BkoSource &s, const BkoImportOptions &o, BkoImportResult &r,
            const ProgressFn &p)
        : source(s), options(o), result(r), progress(p),
          db(DatabaseManager::instance().database())
    {
        current = 0;
        total = 1;
    }

    BkoSource &source;
    const BkoImportOptions &options;
    BkoImportResult &result;
    ProgressFn progress;
    QSqlDatabase db;

    int current = 0;
    int total = 1;
    int warnCount = 0;

    QHash<QString, QString> typeCache;
    QHash<QString, QString> locationCache;
    QHash<QString, QString> personCache;
    QHash<QString, QString> manufacturerCache;
    QHash<QString, QString> supplierCache;
    QHash<QString, QString> dictionaryIdCache;
    bool passwordNoteShown = false; // одноразовое предупреждение про XOR-пароли USER_COMP

    QString text(const BkoTable &t, int row, const QString &column) const
    {
        QString s = t.text(row, column);
        if (options.repairEncoding)
            s = BkoImporter::decodeLegacyText(s);
        s.remove(QChar('\0'));
        return s.trimmed();
    }

    QString rawText(const BkoTable &t, int row, const QString &column) const
    {
        return t.cell(row, column).toString().trimmed();
    }

    void warn(const QString &message)
    {
        if (warnCount >= 250) {
            if (warnCount == 250)
                result.warnings << QStringLiteral("… дальнейшие предупреждения скрыты");
            ++warnCount;
            return;
        }
        ++warnCount;
        result.warnings << message;
    }

    void tick(const QString &message)
    {
        ++current;
        if (progress && (current == 1 || current % 20 == 0 || current >= total))
            progress(current, total, message);
    }

    bool exec(const QString &sql, const QVariantList &bindings = {})
    {
        DbQuery q(db);
        if (!q.prepare(sql)) {
            warn(QStringLiteral("SQL: %1 (%2)").arg(q.lastError().text(), sql.left(120)));
            return false;
        }
        for (const QVariant &v : bindings)
            q.addBindValue(v);
        if (!q.exec()) {
            warn(QStringLiteral("SQL: %1 (%2)").arg(q.lastError().text(), sql.left(120)));
            return false;
        }
        return true;
    }

    QVariant scalar(const QString &sql, const QVariantList &bindings = {})
    {
        DbQuery q(db);
        q.prepare(sql);
        for (const QVariant &v : bindings)
            q.addBindValue(v);
        if (!q.exec()) {
            warn(QStringLiteral("SQL: %1 (%2)").arg(q.lastError().text(), sql.left(120)));
            return QVariant();
        }
        return q.next() ? q.value(0) : QVariant();
    }

    QString mapped(const QString &entity, const QString &legacyId)
    {
        if (legacyId.isEmpty())
            return QString();
        return scalar(QStringLiteral("SELECT new_id FROM legacy_id_map "
                                     "WHERE entity=? AND legacy_id=?"),
                      {entity, legacyId}).toString();
    }

    void remember(const QString &entity, const QString &legacyId, const QString &newId)
    {
        if (legacyId.isEmpty() || newId.isEmpty())
            return;
        exec(QStringLiteral("INSERT INTO legacy_id_map(entity, legacy_id, new_id) "
                            "VALUES(?,?,?) "
                            "ON CONFLICT(entity, legacy_id) DO UPDATE SET new_id=excluded.new_id"),
             {entity, legacyId, newId});
    }

    QString findOrCreateManufacturer(const QString &name)
    {
        const QString n = name.trimmed();
        if (n.isEmpty())
            return QString();
        const QString key = n.toLower();
        if (manufacturerCache.contains(key))
            return manufacturerCache.value(key);

        QString id = scalar(QStringLiteral("SELECT id FROM manufacturers "
                                           "WHERE name=? COLLATE NOCASE LIMIT 1"),
                            {n}).toString();
        if (id.isEmpty()) {
            id = dbu::uuid();
            exec(QStringLiteral("INSERT INTO manufacturers(id,name) VALUES(?,?)"), {id, n});
            ++result.manufacturers;
        }
        manufacturerCache.insert(key, id);
        return id;
    }

    QString findOrCreateSupplier(const QString &name)
    {
        const QString n = name.trimmed();
        if (n.isEmpty())
            return QString();
        const QString key = n.toLower();
        if (supplierCache.contains(key))
            return supplierCache.value(key);

        QString id = scalar(QStringLiteral("SELECT id FROM suppliers "
                                           "WHERE name=? COLLATE NOCASE LIMIT 1"),
                            {n}).toString();
        if (id.isEmpty()) {
            id = dbu::uuid();
            exec(QStringLiteral("INSERT INTO suppliers(id,name) VALUES(?,?)"), {id, n});
        }
        supplierCache.insert(key, id);
        return id;
    }

    QString findOrCreatePerson(const QString &name, const QString &phone = QString(),
                               const QString &position = QString(),
                               const QString &department = QString(),
                               const QString &email = QString())
    {
        const QString n = name.trimmed();
        if (n.isEmpty())
            return QString();
        const QString key = n.toLower();
        if (personCache.contains(key)) {
            const QString id = personCache.value(key);
            if (!phone.isEmpty())
                exec(QStringLiteral("UPDATE responsible_persons SET phone=COALESCE(NULLIF(phone,''),?) "
                                    "WHERE id=?"), {phone, id});
            return id;
        }

        QString id = scalar(QStringLiteral("SELECT id FROM responsible_persons "
                                           "WHERE name=? COLLATE NOCASE LIMIT 1"),
                            {n}).toString();
        if (id.isEmpty()) {
            id = dbu::uuid();
            exec(QStringLiteral("INSERT INTO responsible_persons"
                                "(id,name,position,department,phone,email) VALUES(?,?,?,?,?,?)"),
                 {id, n, position, department, phone, email});
            ++result.responsible;
        } else if (!phone.isEmpty() || !position.isEmpty() || !department.isEmpty() || !email.isEmpty()) {
            exec(QStringLiteral("UPDATE responsible_persons SET "
                                "phone=COALESCE(NULLIF(phone,''),?), "
                                "position=COALESCE(NULLIF(position,''),?), "
                                "department=COALESCE(NULLIF(department,''),?), "
                                "email=COALESCE(NULLIF(email,''),?) WHERE id=?"),
                 {phone, position, department, email, id});
        }
        personCache.insert(key, id);
        return id;
    }

    /** Найти/создать локацию. Для повторного импорта старых баз
     *  допускается усыновление легаси-узлов: отдел старого импорта
     *  становится зданием/этажом, корневой кабинет - кабинетом этажа. */
    QString findOrCreateLocation(const QString &name, const QString &parentId,
                                 const QString &type = QStringLiteral("room"),
                                 const QString &address = QString(),
                                 bool archived = false)
    {
        const QString n = name.trimmed();
        if (n.isEmpty())
            return QString();
        const QString key = type + "|" + parentId + "|" + n.toLower();
        if (locationCache.contains(key))
            return locationCache.value(key);

        QString existingParent;
        QString existingType;
        auto findExisting = [&](const QString &typeFilter,
                                bool allowParentless) -> QString {
            QVariantList params{n, typeFilter};
            QString sql = QStringLiteral(
                "SELECT id, COALESCE(parent_id,''), type FROM locations "
                "WHERE name=? COLLATE NOCASE AND type=?");
            if (!parentId.isEmpty()) {
                sql += allowParentless
                           ? QStringLiteral(" AND (parent_id=? OR COALESCE(parent_id,'')='')")
                           : QStringLiteral(" AND parent_id=?");
                params << parentId;
            } else {
                sql += QStringLiteral(" AND COALESCE(parent_id,'')=''");
            }
            sql += QStringLiteral(" LIMIT 1");

            DbQuery q(db);
            q.prepare(sql);
            for (const QVariant &v : params)
                q.addBindValue(v);
            if (q.exec() && q.next()) {
                existingParent = q.value(1).toString();
                existingType = q.value(2).toString();
                return q.value(0).toString();
            }
            return QString();
        };

        QString id = findExisting(type, false);
        if (id.isEmpty()) {
            // Старый импорт создавал филиалы/отделы типом department,
            // а кабинеты - в корне. Усыновляем их, чтобы повторный
            // импорт не плодил дубли и поправил иерархию.
            if (type == QLatin1String("building")
                || type == QLatin1String("floor")) {
                id = findExisting(QStringLiteral("department"), true);
            } else if (type == QLatin1String("room") && !parentId.isEmpty()) {
                id = findExisting(QStringLiteral("room"), true);
            }
        }

        if (!id.isEmpty()) {
            if (existingParent != parentId || existingType != type) {
                exec(QStringLiteral("UPDATE locations SET parent_id=?, type=? "
                                    "WHERE id=?"),
                     {parentId.isEmpty() ? QVariant() : QVariant(parentId),
                      type, id});
            }
        } else {
            id = dbu::uuid();
            exec(QStringLiteral("INSERT INTO locations"
                                "(id,name,type,parent_id,address,is_archived) "
                                "VALUES(?,?,?,?,?,?)"),
                 {id, n, type, parentId.isEmpty() ? QVariant() : QVariant(parentId),
                  address, archived ? 1 : 0});
            ++result.locations;
        }
        locationCache.insert(key, id);
        return id;
    }

    QString findLocationByName(const QString &name)
    {
        if (name.trimmed().isEmpty())
            return QString();
        return scalar(QStringLiteral("SELECT id FROM locations WHERE name=? COLLATE NOCASE "
                                     "ORDER BY type LIMIT 1"),
                      {name.trimmed()}).toString();
    }

    QString typeForCategory(const QString &category)
    {
        const QString key = QStringLiteral("cat:") + category;
        if (typeCache.contains(key))
            return typeCache.value(key);
        QString id = scalar(QStringLiteral("SELECT id FROM equipment_types "
                                           "WHERE category=? ORDER BY sort_order LIMIT 1"),
                            {category}).toString();
        if (id.isEmpty()) {
            id = scalar(QStringLiteral("SELECT id FROM equipment_types "
                                       "ORDER BY sort_order LIMIT 1")).toString();
        }
        typeCache.insert(key, id);
        return id;
    }

    /** Канонический тип по имени; если такого типа нет - по категории. */
    QString typeForName(const QString &name, const QString &category)
    {
        const QString n = name.trimmed();
        if (n.isEmpty())
            return typeForCategory(category);
        const QString key = QStringLiteral("name:") + n.toLower();
        if (typeCache.contains(key))
            return typeCache.value(key);
        QString id = scalar(QStringLiteral("SELECT id FROM equipment_types "
                                           "WHERE name=? COLLATE NOCASE "
                                           "ORDER BY sort_order LIMIT 1"),
                            {n}).toString();
        if (id.isEmpty())
            id = typeForCategory(category);
        typeCache.insert(key, id);
        return id;
    }

    QString findOrCreateSoftwareCatalog(const QString &name, const QString &publisher,
                                        const QString &licenseType)
    {
        const QString n = name.trimmed();
        if (n.isEmpty())
            return QString();
        QString id = scalar(QStringLiteral("SELECT id FROM software_catalog "
                                           "WHERE name=? COLLATE NOCASE LIMIT 1"),
                            {n}).toString();
        if (id.isEmpty()) {
            id = dbu::uuid();
            exec(QStringLiteral("INSERT INTO software_catalog(id,name,publisher,license_type) "
                                "VALUES(?,?,?,?)"),
                 {id, n, publisher, licenseType});
        }
        return id;
    }
};

// ---------------------------------------------------------------------
// Публичные методы
// ---------------------------------------------------------------------

QString BkoImportResult::summary() const
{
    QStringList lines;
    lines << QStringLiteral("Подразделения и кабинеты: %1").arg(locations);
    lines << QStringLiteral("Ответственные лица: %1").arg(responsible);
    lines << QStringLiteral("Производители: %1").arg(manufacturers);
    lines << QStringLiteral("Справочники: %1").arg(dictionaries);
    lines << QStringLiteral("Техника: %1").arg(equipment);
    lines << QStringLiteral("Комплектующие: %1").arg(components);
    lines << QStringLiteral("Сетевые интерфейсы: %1").arg(interfaces);
    lines << QStringLiteral("Перемещения: %1").arg(movements);
    lines << QStringLiteral("Ремонты: %1").arg(repairs);
    lines << QStringLiteral("Картриджи: %1").arg(cartridges);
    lines << QStringLiteral("Заправки картриджей: %1").arg(cartridgeRefills);
    lines << QStringLiteral("Установки ПО: %1").arg(software);
    lines << QStringLiteral("Склад: %1").arg(warehouse);
    lines << QStringLiteral("Пользователи ПК: %1").arg(pcUsers);
    lines << QStringLiteral("Заметки: %1").arg(notes);
    lines << QStringLiteral("Гарантии: %1").arg(warranties);
    lines << QStringLiteral("Гарантии по компонентам: %1").arg(componentWarranties);
    lines << QStringLiteral("Сетевые порты: %1").arg(netPorts);
    lines << QStringLiteral("Реакции на заявки: %1").arg(repairEvents);
    lines << QStringLiteral("Журнал СКС: %1").arg(cableLines);
    lines << QStringLiteral("Планы ППР: %1").arg(maintenancePlans);
    lines << QStringLiteral("Пропущено (уже импортировано): %1").arg(skipped);

    if (!warnings.isEmpty()) {
        lines << QString();
        lines << QStringLiteral("Предупреждения (%1):").arg(warnings.size());
        const int maxShow = 40;
        for (int i = 0; i < warnings.size() && i < maxShow; ++i)
            lines << QStringLiteral("  • ") + warnings.at(i);
        if (warnings.size() > maxShow)
            lines << QStringLiteral("  • … ещё %1").arg(warnings.size() - maxShow);
    }
    return lines.join('\n');
}

QString BkoImporter::decodeLegacyText(const QString &text)
{
    if (text.isEmpty() || hasCyrillic(text) || !hasHighLatin1(text))
        return text;

    QString decoded;
    decoded.reserve(text.size());
    bool convertedAny = false;
    for (QChar c : text) {
        const ushort u = c.unicode();
        if (u <= 0x7F) {
            decoded.append(c);
        } else if (u >= 0x80 && u <= 0xBF) {
            // Непрерывный диапазон 0x80..0xBF отображается таблицей.
            decoded.append(QChar(kCp1251[u - 0x80]));
            convertedAny = true;
        } else if (u >= 0xC0 && u <= 0xFF) {
            decoded.append(QChar(0x0410 + (u - 0xC0)));
            convertedAny = true;
        } else {
            // Символ вне Latin-1 - вероятно, строка уже в Unicode.
            return text;
        }
    }
    return (convertedAny && hasCyrillic(decoded)) ? decoded : text;
}

BkoImportResult BkoImporter::import(BkoSource &source,
                                    const BkoImportOptions &options,
                                    const ProgressFn &progress)
{
    BkoImportResult result;
    DatabaseManager &manager = DatabaseManager::instance();
    if (!manager.isConnected()) {
        result.ok = false;
        result.errors << QStringLiteral("Нет подключения к базе данных");
        return result;
    }

    Context ctx(source, options, result, progress);

    // Общий объём для прогресса.
    int total = 0;
    const QStringList counted = {
        "SPR_FILIAL", "SPR_OTD_FILIAL", "SPR_KAB", "SPR_OTV", "SPR_USER", "SPR_PROIZV",
        "kompy", "dvig", "Remont", "CARTRIDG", "CARTRIDG_Z", "CARTRIDG_D",
        "SOFT_INSTALL", "Sclad",
        // Этап 9А: дозаполнение legacy-таблиц.
        "SES_Pass", "OTD_O", "USER_COMP", "Zametki", "ZAM_OTD", "Garantia_sis",
        "garant_comp", "net_port", "remonty_plus", "TBL_NET_MAG", "TBL_PPR"
    };
    for (const QString &t : counted)
        total += source.rowCount(t);
    ctx.total = qMax(1, total);

    QSqlDatabase db = manager.database();
    if (!db.transaction()) {
        result.ok = false;
        result.errors << QStringLiteral("Не удалось начать транзакцию: %1")
                             .arg(db.lastError().text());
        return result;
    }

    try {
        if (options.directories)
            importDirectories(ctx);
        if (options.equipment)
            importEquipment(ctx);
        if (options.movements)
            importMovements(ctx);
        if (options.repairs)
            importRepairs(ctx);
        if (options.repairEvents)
            importRepairEvents(ctx);
        if (options.pcUsers)
            importEquipmentUsers(ctx);
        if (options.notes)
            importLegacyNotes(ctx);
        if (options.guarantees)
            importGuarantees(ctx);
        if (options.componentWarranties)
            importComponentWarranties(ctx);
        if (options.netPorts)
            importNetPorts(ctx);
        if (options.cableJournal)
            importCableJournal(ctx);
        if (options.maintenancePlans)
            importMaintenancePlans(ctx);
        if (options.cartridges)
            importCartridges(ctx);
        if (options.software)
            importSoftware(ctx);
        if (options.warehouse)
            importWarehouse(ctx);

        // Единый стандарт IP (обратная связь): пустой ip_address карточек
        // заполняем адресом первого интерфейса вкладки Сеть (то же
        // правило, что миграция 29) - импорт мог принести интерфейсы без
        // IP в карточке оборудования. Заданные значения не затираются.
        ctx.exec(QStringLiteral(
            "UPDATE equipment SET ip_address = ("
            "  SELECT ni.ip_address FROM network_interfaces ni "
            "  WHERE ni.equipment_id = equipment.id "
            "    AND COALESCE(TRIM(ni.ip_address), '') <> '' "
            "  ORDER BY ni.created_at, %1 LIMIT 1) "
            "WHERE COALESCE(TRIM(equipment.ip_address), '') = '' "
            "  AND EXISTS (SELECT 1 FROM network_interfaces ni2 "
            "              WHERE ni2.equipment_id = equipment.id "
            "                AND COALESCE(TRIM(ni2.ip_address), '') <> '')")
            .arg(dbu::interfaceInsertOrder()));

        if (!db.commit()) {
            result.ok = false;
            result.errors << QStringLiteral("Не удалось зафиксировать транзакцию: %1")
                                 .arg(db.lastError().text());
            db.rollback();
        }
    } catch (const std::exception &e) {
        db.rollback();
        result.ok = false;
        result.errors << QStringLiteral("Импорт прерван: %1").arg(QString::fromUtf8(e.what()));
    }

    if (progress)
        progress(ctx.total, ctx.total, QStringLiteral("Готово"));
    return result;
}

// ---------------------------------------------------------------------
// Справочники
// ---------------------------------------------------------------------

void BkoImporter::importDirectories(Context &ctx)
{
    BkoSource &src = ctx.source;

    // ---- Здания: SPR_FILIAL -> building ------------------------------
    // Легаси-иерархия BKO: Филиал \ Отдел \ Кабинет. Новая:
    // Здание \ Этаж \ Кабинет. Филиал становится зданием, отдел - этажом,
    // кабинет - кабинетом.
    if (const BkoTable *t = src.table("SPR_FILIAL")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString name = firstNonEmpty({ctx.text(*t, r, "FILIAL"),
                                                ctx.text(*t, r, "Name")});
            if (name.isEmpty()) {
                ctx.tick(QStringLiteral("Здания"));
                continue;
            }
            const QString id = ctx.findOrCreateLocation(
                name, QString(), QStringLiteral("building"),
                ctx.text(*t, r, "A"), truthy(ctx.text(*t, r, "ARHIV")));
            ctx.remember(QStringLiteral("spr_filial"),
                         ctx.rawText(*t, r, "ID"), id);
            ctx.tick(QStringLiteral("Здание: %1").arg(name));
        }
    }

    // ---- Этажи: SPR_OTD_FILIAL -> floor под зданием ------------------
    // Современные дампы: N_Otd - отдел (этаж), Filial - филиал (здание).
    // Старые дампы: отдел хранится в FILIAL/Name без ссылки на филиал -
    // тогда отдел становится зданием (как и при пустом филиале).
    if (const BkoTable *t = src.table("SPR_OTD_FILIAL")) {
        const bool modern = t->columnIndex(QStringLiteral("N_Otd")) >= 0;
        for (int r = 0; r < t->rows.size(); ++r) {
            QString department = modern
                ? ctx.text(*t, r, "N_Otd")
                : firstNonEmpty({ctx.text(*t, r, "FILIAL"),
                                 ctx.text(*t, r, "Name")});
            if (department.isEmpty()) {
                ctx.tick(QStringLiteral("Этажи"));
                continue;
            }
            const QString filial = modern
                ? firstNonEmpty({ctx.text(*t, r, "Filial"),
                                 ctx.text(*t, r, "N_F")})
                : QString();
            const QString address = ctx.text(*t, r, "A");
            const bool archived = truthy(ctx.text(*t, r, "ARHIV"));
            QString id;
            if (filial.isEmpty()) {
                // Филиала нет - отдел становится зданием.
                id = ctx.findOrCreateLocation(department, QString(),
                                              QStringLiteral("building"),
                                              address, archived);
            } else {
                const QString buildingId = ctx.findOrCreateLocation(
                    filial, QString(), QStringLiteral("building"));
                id = ctx.findOrCreateLocation(department, buildingId,
                                              QStringLiteral("floor"),
                                              address, archived);
            }
            ctx.remember(QStringLiteral("spr_otd_filial"),
                         ctx.rawText(*t, r, "ID"), id);
            ctx.tick(QStringLiteral("Этаж: %1").arg(department));
        }
    }

    // ---- Кабинеты: SPR_KAB -> room под этажом (или зданием) ----------
    if (const BkoTable *t = src.table("SPR_KAB")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString name = ctx.text(*t, r, "Name");
            if (name.isEmpty()) {
                ctx.tick(QStringLiteral("Кабинеты"));
                continue;
            }
            const QString filial = firstNonEmpty({ctx.text(*t, r, "N_F"),
                                                  ctx.text(*t, r, "Filial")});
            const QString department = firstNonEmpty({ctx.text(*t, r, "N_M"),
                                                      ctx.text(*t, r, "N_Otd")});
            QString parentId;
            if (!filial.isEmpty()) {
                const QString buildingId = ctx.findOrCreateLocation(
                    filial, QString(), QStringLiteral("building"));
                parentId = department.isEmpty()
                    ? buildingId
                    : ctx.findOrCreateLocation(department, buildingId,
                                               QStringLiteral("floor"));
            } else if (!department.isEmpty()) {
                // Филиала нет - отдел становится зданием.
                parentId = ctx.findOrCreateLocation(
                    department, QString(), QStringLiteral("building"));
            }
            const QString id = ctx.findOrCreateLocation(
                name, parentId, QStringLiteral("room"),
                ctx.text(*t, r, "A"), truthy(ctx.text(*t, r, "ARHIV")));
            ctx.remember(QStringLiteral("spr_kab"),
                         ctx.rawText(*t, r, "ID"), id);
            ctx.tick(QStringLiteral("Кабинет: %1").arg(name));
        }
    }

    // ---- Ответственные лица -----------------------------------------
    for (const QString &tableName : {QStringLiteral("SPR_OTV"),
                                     QStringLiteral("SPR_USER")}) {
        const BkoTable *t = src.table(tableName);
        if (!t)
            continue;
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString name = ctx.text(*t, r, "Name");
            if (name.isEmpty()) {
                ctx.tick(QStringLiteral("Ответственные"));
                continue;
            }
            const QString id = ctx.findOrCreatePerson(
                name,
                ctx.text(*t, r, "Phone"),
                ctx.text(*t, r, "A"),
                ctx.text(*t, r, "B"),
                ctx.text(*t, r, "C"));
            ctx.remember(tableName.toLower(), ctx.rawText(*t, r, "ID"), id);
            ctx.tick(QStringLiteral("Ответственный: %1").arg(name));
        }
    }

    // ---- Производители ----------------------------------------------
    if (const BkoTable *t = src.table("SPR_PROIZV")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString name = firstNonEmpty({ctx.text(*t, r, "PROIZV"),
                                                ctx.text(*t, r, "Name")});
            if (name.isEmpty()) {
                ctx.tick(QStringLiteral("Производители"));
                continue;
            }
            const QString id = ctx.findOrCreateManufacturer(name);
            ctx.remember(QStringLiteral("spr_proizv"), ctx.rawText(*t, r, "iD"), id);
            ctx.tick(QStringLiteral("Производитель: %1").arg(name));
        }
    }

    // ---- Универсальные справочники SPR_* ----------------------------
    QSet<QString> excluded = {
        "spr_filial", "spr_otd_filial", "spr_kab", "spr_otv", "spr_user",
        "spr_proizv", "spr_svt"
    };

    for (const QString &tableName : src.tableNames()) {
        const QString lower = tableName.toLower();
        if (!lower.startsWith("spr_") || excluded.contains(lower))
            continue;
        const BkoTable *t = src.table(tableName);
        if (!t || t->rows.isEmpty())
            continue;

        const QString dictType = lower.mid(4);
        for (int r = 0; r < t->rows.size(); ++r) {
            // Имя: сначала Name, затем первый осмысленный текстовый столбец.
            QString name = ctx.text(*t, r, "Name");
            if (name.isEmpty())
                name = ctx.text(*t, r, "FILIAL");
            if (name.isEmpty())
                name = ctx.text(*t, r, "Uroven");
            if (name.isEmpty())
                name = ctx.text(*t, r, "PROIZV");

            if (name.isEmpty()) {
                for (const QString &col : t->columns) {
                    const QString lc = col.toLower();
                    if (lc == "id" || lc == "proizv" || lc == "prim" ||
                        lc == "a" || lc == "b" || lc == "c" || lc == "arhiv")
                        continue;
                    const QString v = ctx.text(*t, r, col);
                    if (!v.isEmpty()) {
                        name = v;
                        break;
                    }
                }
            }
            if (name.isEmpty()) {
                ctx.tick(QStringLiteral("Справочник %1").arg(tableName));
                continue;
            }

            const QString key = dictType + "|" + name.toLower();
            QString dictRowId = ctx.dictionaryIdCache.value(key);
            if (dictRowId.isEmpty()) {
                dictRowId = ctx.scalar(QStringLiteral(
                    "SELECT id FROM dictionaries "
                    "WHERE dict_type=? AND name=? COLLATE NOCASE LIMIT 1"),
                    {dictType, name}).toString();
            }
            if (dictRowId.isEmpty()) {
                const QString id = dbu::uuid();
                if (ctx.exec(QStringLiteral("INSERT INTO dictionaries"
                                            "(id,dict_type,name,proizv,prim,a,b,c,is_archived) "
                                            "VALUES(?,?,?,?,?,?,?,?,?)"),
                             {id, dictType, name,
                              ctx.text(*t, r, "Proizv"),
                              ctx.text(*t, r, "Prim"),
                              ctx.text(*t, r, "A"),
                              ctx.text(*t, r, "B"),
                              ctx.text(*t, r, "C"),
                              truthy(ctx.text(*t, r, "ARHIV")) ? 1 : 0})) {
                    ++ctx.result.dictionaries;
                    ctx.dictionaryIdCache.insert(key, id);
                    dictRowId = id;
                }
            } else {
                ctx.dictionaryIdCache.insert(key, dictRowId);
            }
            if (!dictRowId.isEmpty())
                ctx.remember(QStringLiteral("dict_%1").arg(dictType),
                             ctx.rawText(*t, r, "ID"), dictRowId);
            ctx.tick(QStringLiteral("Справочник %1").arg(tableName));
        }
    }

    // ---- Объекты: SES_Pass (паспорт/обследование помещения) и --------
    //      OTD_O (доп. данные отдела: телефон, ответственный, адрес).
    // Этап 9А: обе таблицы уточняют уже импортированные locations, поэтому
    // выполняются внутри импорта справочников (map SPR_* уже построен).
    importObjectSurveys(ctx);
}

// ---------------------------------------------------------------------
// Техника
// ---------------------------------------------------------------------

void BkoImporter::importEquipment(Context &ctx)
{
    const BkoTable *t = ctx.source.table("kompy");
    if (!t)
        return;

    QHash<QString, QString> parentLinks;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "ID");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("Техника"));
            continue;
        }
        if (!ctx.mapped("kompy", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Техника #%1 уже импортирована").arg(legacyId));
            continue;
        }

        auto tx = [&](const char *column) {
            return ctx.text(*t, r, QString::fromLatin1(column));
        };

        const QString tip = firstNonEmpty({tx("TipTehn"), tx("TIP_COMPA"), tx("SYS_PR")});
        const QString model = firstNonEmpty({tx("TIP_COMPA"), tx("SYS_PR"), tx("TipTehn")});
        const LegacyClassification cls = classifyLegacy(tip, model);
        const QString category = cls.category;

        QString networkName = firstNonEmpty({tx("NET_NAME"), tx("PSEVDONIM")});
        if (networkName.isEmpty())
            networkName = QStringLiteral("BKO-%1").arg(legacyId);

        // Расположение: Филиал=здание, Отдел(MESTO)=этаж, Кабинет=kabn.
        // Если филиала нет - отдел становится зданием; если кабинета нет -
        // техника привязывается к этажу (или к зданию).
        QString locationId;
        if (ctx.options.directories) {
            const QString filial = tx("FILIAL");
            const QString department = tx("MESTO");
            const QString room = tx("kabn");
            QString buildingId;
            QString floorId;
            if (!filial.isEmpty()) {
                buildingId = ctx.findOrCreateLocation(
                    filial, QString(), QStringLiteral("building"));
                if (!department.isEmpty())
                    floorId = ctx.findOrCreateLocation(
                        department, buildingId, QStringLiteral("floor"));
            } else if (!department.isEmpty()) {
                // Филиала нет - отдел становится зданием.
                buildingId = ctx.findOrCreateLocation(
                    department, QString(), QStringLiteral("building"));
            }
            if (!room.isEmpty()) {
                const QString parentId = floorId.isEmpty() ? buildingId : floorId;
                locationId = ctx.findOrCreateLocation(
                    room, parentId, QStringLiteral("room"));
            }
            if (locationId.isEmpty())
                locationId = floorId.isEmpty() ? buildingId : floorId;
        }

        const QString responsibleId = ctx.findOrCreatePerson(
            tx("OTvetstvennyj"), tx("TELEPHONE"));

        const QString manufacturerName = firstNonEmpty({
            tx("MB_Proizvod"), tx("MONITOR_PROIZV"), tx("PRINTER_PROIZV_1"),
            tx("NET_PROIZV_1"), tx("CPUProizv1"), tx("CASE_PROIZV")
        });
        const QString manufacturerId = ctx.findOrCreateManufacturer(manufacturerName);

        const QString status = truthy(tx("Spisan")) ? QStringLiteral("storage")
                                                    : QStringLiteral("working");
        const QString created = normalizedDate(tx("date"));
        const QString id = dbu::uuid();
        const QString notes = firstNonEmpty({
            tx("ZAMETKI"),
            QStringLiteral("Импортировано из BKO, запись #%1").arg(legacyId)
        });

        const bool inserted = ctx.exec(
            QStringLiteral(
                "INSERT INTO equipment("
                "id,type_id,category,legacy_type_tag,model,manufacturer_id,location_id,responsible_id,"
                "network_name,ip_address,mac_address,serial_number,inventory_number,"
                "nomenclature_number,os,antivirus,arrival_date,purchase_date,price,book_value,"
                "warranty_until,status,barcode,snmp_community,snmp_enabled,is_written_off,"
                "write_off_date,off_balance_date,notes,created_at,updated_at) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
            {id,
             ctx.typeForName(cls.typeName, category),
             category,
             cls.legacyTag.isEmpty() ? QVariant() : QVariant(cls.legacyTag),
             model,
             manufacturerId.isEmpty() ? QVariant() : QVariant(manufacturerId),
             locationId.isEmpty() ? QVariant() : QVariant(locationId),
             responsibleId.isEmpty() ? QVariant() : QVariant(responsibleId),
             networkName,
             tx("NET_IP_1"),
             tx("NET_MAC_1"),
             tx("Ser_N_SIS"),
             tx("INV_NO_SYSTEM"),
             tx("SFAktNo"),
             tx("OS"),
             tx("ANTIVIRUS"),
             normalizedDate(tx("DataVVoda")),
             normalizedDate(tx("dataSF")),
             tx("CenaRub").toDouble(),
             tx("StoimRub").toDouble(),
             normalizedDate(tx("Garantia_Sist")),
             status,
             tx("BARKODE"),
             tx("SNMP_COMMUNITY"),
             truthy(tx("SNMP")) ? 1 : 0,
             truthy(tx("Spisan")) ? 1 : 0,
             normalizedDate(tx("data_sp")),
             normalizedDate(tx("date_nb")),
             notes,
             created.isEmpty() ? QDateTime::currentDateTime().toString(Qt::ISODate)
                               : created,
             QDateTime::currentDateTime().toString(Qt::ISODate)});

        if (!inserted) {
            ctx.warn(QStringLiteral("Не удалось импортировать технику #%1").arg(legacyId));
            ctx.tick(QStringLiteral("Техника"));
            continue;
        }

        ctx.remember("kompy", legacyId, id);
        ++ctx.result.equipment;

        if (!tx("PCL").isEmpty() && tx("PCL") != "0")
            parentLinks.insert(id, tx("PCL"));

        // ---- Комплектующие -----------------------------------------
        if (ctx.options.components) {
            auto addComponent = [&](const QString &type, int pos,
                                    const QString &modelName, const QString &serial,
                                    const QString &manufacturer,
                                    const QString &spec1 = QString(),
                                    const QString &spec2 = QString(),
                                    const QString &spec3 = QString(),
                                    const QString &spec4 = QString()) {
                if (modelName.trimmed().isEmpty() && serial.trimmed().isEmpty())
                    return;
                const QString compId = dbu::uuid();
                const QString manId = ctx.findOrCreateManufacturer(manufacturer);
                // Этап 21 (багрепорт №6): справочник моделей комплектующих
                // пополняется автоматически (как в БКО) - модель с
                // производителем и характеристиками.
                componentdict::ensureModel(type, modelName, manId, manufacturer,
                                           spec1, spec2, spec3, spec4);
                if (ctx.exec(QStringLiteral(
                        "INSERT INTO equipment_components("
                        "id,equipment_id,component_type,model,manufacturer_id,serial_number,"
                        "position,spec1,spec2,spec3,spec4) VALUES(?,?,?,?,?,?,?,?,?,?,?)"),
                        {compId, id, type, modelName,
                         manId.isEmpty() ? QVariant() : QVariant(manId),
                         serial, pos, spec1, spec2, spec3, spec4}))
                    ++ctx.result.components;
            };

            for (int i = 1; i <= 4; ++i) {
                addComponent("cpu", i, tx(qPrintable(QStringLiteral("CPU%1").arg(i))),
                             QString(), tx(qPrintable(QStringLiteral("CPUProizv%1").arg(i))),
                             tx(qPrintable(QStringLiteral("CPUmhz%1").arg(i))),
                             tx(qPrintable(QStringLiteral("CPUSocket%1").arg(i))));
            }
            for (int i = 1; i <= 8; ++i) {
                addComponent("ram", i, tx(qPrintable(QStringLiteral("RAM_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("RAM_SN_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("RAM_PROIZV_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("RAM_speed_%1").arg(i))));
            }
            for (int i = 1; i <= 8; ++i) {
                addComponent("storage", i,
                             tx(qPrintable(QStringLiteral("HDD_Name_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("HDD_SN_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("HDD_PROIZV_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("HDD_OB_%1").arg(i))));
            }
            addComponent("motherboard", 1, tx("MB_NAME"), tx("Mb_Id"), tx("Mb_Proizvod"),
                         tx("Mb_Chip"));
            addComponent("gpu", 1, tx("SVGA_NAME"), tx("SVGA_SN"), tx("SVGA_PROIZV"),
                         tx("SVGA_OB_RAM"));
            addComponent("gpu", 2, tx("SVGA2_NAME"), tx("SVGA2_SN"), tx("SVGA2_PROIZV"),
                         tx("SVGA2_OB_RAM"));
            addComponent("sound", 1, tx("SOUND_NAME"), tx("SOUND_SN"), tx("SOUND_PROIZV"));
            addComponent("optical", 1, tx("CD_NAME"), tx("CD_SN"), tx("CD_PROIZV"),
                         tx("CD_SPEED"));
            addComponent("optical", 2, tx("CDRW_NAME"), tx("CDRW_SN"), tx("CDRW_PROIZV"),
                         tx("CDRW_SPEED"));
            addComponent("optical", 3, tx("DVD_NAME"), tx("DVD_SN"), tx("DVD_PROIZV"),
                         tx("DVD_SPEED"));
            // FDD не импортируется: дисковод убран как устаревшая сущность.
            addComponent("modem", 1, tx("MODEM_NAME"), tx("MODEM_SN"), tx("MODEM_PROIZV"));
            addComponent("keyboard", 1, tx("KEYBOARD_NAME"), tx("KEYBOARD_SN"),
                         tx("KEYBOARD_PROIZV"));
            addComponent("mouse", 1, tx("MOUSE_NAME"), tx("MOUSE_SN"), tx("MOUSE_PROIZV"));
            addComponent("monitor", 1, tx("MONITOR_NAME"), tx("MONITOR_SN"),
                         tx("MONITOR_PROIZV"), tx("MONITOR_DUM"));
            addComponent("monitor", 2, tx("MONITOR_NAME2"), tx("MONITOR_SN2"),
                         tx("MONITOR_PROIZV2"), tx("MONITOR_DUM2"));
            addComponent("ups", 1, tx("IBP_NAME"), tx("IBP_SN"), tx("IBP_PROIZV"));
            addComponent("cardreader", 1, tx("CREADER_NAME"), tx("CREADER_SN"),
                         tx("CREADER_PROIZV"));
            addComponent("case", 1, tx("CASE_NAME"), tx("CASE_SN"), tx("CASE_PROIZV"));
            addComponent("psu", 1, tx("BLOCK"), tx("SN_BLOCK"), tx("PROIZV_BLOCK"));
            addComponent("usb", 1, tx("USB_NAME"), tx("USB_SN"), tx("USB_PROIZV"));
            addComponent("pci", 1, tx("PCI_NAME"), tx("PCI_SN"), tx("PCI_PROIZV"));
            addComponent("scanner", 1, tx("SCANER_NAME"), tx("SCANER_SN"),
                         tx("SCANER_PROIZV"));

            for (int i = 1; i <= 4; ++i) {
                addComponent("printer", i,
                             tx(qPrintable(QStringLiteral("PRINTER_NAME_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("PRINTER_SN_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("PRINTER_PROIZV_%1").arg(i))),
                             tx(qPrintable(QStringLiteral("PORT_%1").arg(i))));
            }

            // ---- Сетевые интерфейсы --------------------------------
            for (int i = 1; i <= 2; ++i) {
                const QString ifName = tx(qPrintable(QStringLiteral("NET_NAME_%1").arg(i)));
                const QString ip = tx(qPrintable(QStringLiteral("NET_IP_%1").arg(i)));
                const QString mac = tx(qPrintable(QStringLiteral("NET_MAC_%1").arg(i)));
                if (ifName.isEmpty() && ip.isEmpty() && mac.isEmpty())
                    continue;
                if (ctx.exec(QStringLiteral(
                        "INSERT INTO network_interfaces"
                        "(id,equipment_id,name,ip_address,mac_address,notes) "
                        "VALUES(?,?,?,?,?,?)"),
                        {dbu::uuid(), id, ifName, ip, mac,
                         tx(qPrintable(QStringLiteral("NET_PROIZV_%1").arg(i)))}))
                    ++ctx.result.interfaces;
            }
        }

        ctx.tick(QStringLiteral("Техника: %1").arg(networkName));
    }

    // ---- Связи компьютер -> периферия (PCL) -----------------------
    for (auto it = parentLinks.constBegin(); it != parentLinks.constEnd(); ++it) {
        const QString parentId = ctx.mapped("kompy", it.value());
        if (parentId.isEmpty())
            continue;
        ctx.exec(QStringLiteral("UPDATE equipment SET parent_equipment_id=? WHERE id=?"),
                 {parentId, it.key()});
    }
}

// ---------------------------------------------------------------------
// Перемещения
// ---------------------------------------------------------------------

void BkoImporter::importMovements(Context &ctx)
{
    const BkoTable *t = ctx.source.table("dvig");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "ID");
        const QString equipmentId = ctx.mapped("kompy", ctx.rawText(*t, r, "Id_Comp"));
        if (legacyId.isEmpty() || equipmentId.isEmpty() ||
            !ctx.mapped("dvig", legacyId).isEmpty()) {
            if (!equipmentId.isEmpty())
                ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Перемещения"));
            continue;
        }

        const QString fromName = ctx.text(*t, r, "oldMesto");
        const QString toName = ctx.text(*t, r, "NewMesto");
        const QString fromId = ctx.options.directories
                                   ? ctx.findOrCreateLocation(fromName, QString())
                                   : ctx.findLocationByName(fromName);
        const QString toId = ctx.options.directories
                                 ? ctx.findOrCreateLocation(toName, QString())
                                 : ctx.findLocationByName(toName);

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO movements(id,equipment_id,from_location_id,to_location_id,"
                "reason,date,user_login) VALUES(?,?,?,?,?,?,?)"),
                {id, equipmentId,
                 fromId.isEmpty() ? QVariant() : QVariant(fromId),
                 toId.isEmpty() ? QVariant() : QVariant(toId),
                 ctx.text(*t, r, "Prich"),
                 dateOrToday(ctx.text(*t, r, "data")),
                 QString()})) {
            ctx.remember("dvig", legacyId, id);
            ++ctx.result.movements;
        }
        ctx.tick(QStringLiteral("Перемещения"));
    }
}

// ---------------------------------------------------------------------
// Ремонты
// ---------------------------------------------------------------------

void BkoImporter::importRepairs(Context &ctx)
{
    const BkoTable *t = ctx.source.table("Remont");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "Id");
        const QString equipmentId = ctx.mapped("kompy", ctx.rawText(*t, r, "Id_Comp"));
        if (legacyId.isEmpty() || !ctx.mapped("Remont", legacyId).isEmpty()) {
            if (!equipmentId.isEmpty())
                ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Ремонты"));
            continue;
        }

        const bool closed = truthy(ctx.text(*t, r, "zakryt"));
        const QString responsible = ctx.findOrCreatePerson(
            ctx.text(*t, r, "otvetstv"), ctx.text(*t, r, "phone"));

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO repairs("
                "id,equipment_id,number,request_date,description,level,crit_rem,master,"
                "reason,status,responsible_id,source,phone,deadline,close_date,cost,"
                "is_closed,notes,prefix) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                {id,
                 equipmentId.isEmpty() ? QVariant() : QVariant(equipmentId),
                 ctx.text(*t, r, "NomerRemKomp"),
                 dateOrToday(firstNonEmpty({ctx.text(*t, r, "Date"),
                                            ctx.text(*t, r, "startdate")})),
                 ctx.text(*t, r, "Remont"),
                 ctx.text(*t, r, "Uroven"),
                 ctx.text(*t, r, "krit_rem"),
                 ctx.text(*t, r, "Master"),
                 ctx.text(*t, r, "name_of_remont"),
                 closed ? QStringLiteral("done") : QStringLiteral("open"),
                 responsible.isEmpty() ? QVariant() : QVariant(responsible),
                 ctx.text(*t, r, "istochnik"),
                 ctx.text(*t, r, "phone"),
                 normalizedDate(ctx.text(*t, r, "srok")),
                 normalizedDate(ctx.text(*t, r, "stopdate")),
                 ctx.text(*t, r, "Summ").toDouble(),
                 closed ? 1 : 0,
                 ctx.text(*t, r, "MeMo"),
                 ctx.text(*t, r, "PREF")})) {
            ctx.remember("Remont", legacyId, id);
            ++ctx.result.repairs;
        }
        ctx.tick(QStringLiteral("Ремонты"));
    }
}

// ---------------------------------------------------------------------
// Картриджи
// ---------------------------------------------------------------------

void BkoImporter::importCartridges(Context &ctx)
{
    // Этап 21 п.7: легаси-таблицы cartridges / cartridge_refills /
    // cartridge_movements удалены миграцией 17 - учёт картриджей ведёт
    // универсальный склад ЗИП (zi_cartridge_models / zi_cartridge_ledger),
    // привязка моделей картриджей - справочником совместимости.
    const BkoTable *t = ctx.source.table("CARTRIDG");
    const int rows = t ? t->rows.size() : 0;
    ctx.result.skipped += rows;
    if (rows > 0)
        ctx.tick(QStringLiteral("Картриджи: пропущено (%1) - учёт в <b>Складе ЗИП</b>")
                     .arg(rows));
}
void BkoImporter::importSoftware(Context &ctx)
{
    const BkoTable *t = ctx.source.table("SOFT_INSTALL");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "Id");
        if (legacyId.isEmpty() || !ctx.mapped("SOFT_INSTALL", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Программное обеспечение"));
            continue;
        }

        const QString name = ctx.text(*t, r, "Soft");
        if (name.isEmpty()) {
            ctx.tick(QStringLiteral("Программное обеспечение"));
            continue;
        }

        const QString publisher = ctx.text(*t, r, "Publisher");
        const QString licenseType = ctx.text(*t, r, "t_lic");
        const QString catalogId = ctx.findOrCreateSoftwareCatalog(name, publisher, licenseType);
        const QString equipmentId = ctx.mapped("kompy", ctx.rawText(*t, r, "Id_Comp"));
        const QString id = dbu::uuid();

        if (ctx.exec(QStringLiteral(
                "INSERT INTO software_installations("
                "id,equipment_id,software_id,software_name,license_key,license_type,"
                "install_date,expire_date,publisher,notes) VALUES(?,?,?,?,?,?,?,?,?,?)"),
                {id,
                 equipmentId.isEmpty() ? QVariant() : QVariant(equipmentId),
                 catalogId.isEmpty() ? QVariant() : QVariant(catalogId),
                 name,
                 ctx.text(*t, r, "L_key"),
                 licenseType,
                 normalizedDate(ctx.text(*t, r, "d_p")),
                 normalizedDate(ctx.text(*t, r, "d_o")),
                 publisher,
                 ctx.text(*t, r, "TIP")})) {
            ctx.remember("SOFT_INSTALL", legacyId, id);
            ++ctx.result.software;
        }
        ctx.tick(QStringLiteral("Программное обеспечение: %1").arg(name));
    }
}

// ---------------------------------------------------------------------
// Склад
// ---------------------------------------------------------------------

void BkoImporter::importWarehouse(Context &ctx)
{
    // Этап 21 п.7: легаси-таблица warehouse_items (и заявки склада)
    // удалена миграцией 17 - приход материалов выполняется в складе ЗИП.
    const BkoTable *t = ctx.source.table("Sclad");
    const int rows = t ? t->rows.size() : 0;
    ctx.result.skipped += rows;
    if (rows > 0)
        ctx.tick(QStringLiteral("Склад: пропущено (%1) - учёт в <b>Складе ЗИП</b>")
                     .arg(rows));
}
void BkoImporter::importObjectSurveys(Context &ctx)
{
    // ---- SES_Pass: обследование помещения ----------------------------
    if (const BkoTable *t = ctx.source.table("SES_Pass")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString legacyId = ctx.rawText(*t, r, "Id");
            if (legacyId.isEmpty()) {
                ctx.tick(QStringLiteral("Объекты: SES_Pass"));
                continue;
            }
            if (!ctx.mapped("SES_Pass", legacyId).isEmpty()) {
                ++ctx.result.skipped;
                ctx.tick(QStringLiteral("Объекты: SES_Pass"));
                continue;
            }

            const QString idOf = ctx.rawText(*t, r, "id_OF");
            const QString locationId = firstNonEmpty({
                ctx.mapped("spr_otd_filial", idOf),
                ctx.mapped("spr_filial", idOf)
            });
            if (locationId.isEmpty()) {
                ctx.warn(QStringLiteral(
                    "SES_Pass #%1: объект (id_OF=%2) не найден среди импортированных "
                    "подразделений - запись пропущена").arg(legacyId, idOf));
                ctx.tick(QStringLiteral("Объекты: SES_Pass"));
                continue;
            }

            // Колонки без нативных колонок - одним текстом в notes.
            QStringList extra;
            const QStringList extraNames = { "Pl1Pk", "ob1Pk", "teplo", "nalpom" };
            for (const QString &name : extraNames) {
                const QString value = ctx.text(*t, r, name);
                if (!value.isEmpty())
                    extra << QStringLiteral("%1=%2").arg(name, value);
            }
            const QString extraText = extra.isEmpty()
                ? QString()
                : QStringLiteral("SES_Pass: %1").arg(extra.join(QStringLiteral("; ")));

            const QString ploshad = ctx.text(*t, r, "Ploshad");
            const QString visota = ctx.text(*t, r, "visota");
            const bool ok = ctx.exec(QStringLiteral(
                "UPDATE locations SET "
                "   area             = COALESCE(area, ?), "
                "   height           = COALESCE(height, ?), "
                "   has_ventilation  = MAX(COALESCE(has_ventilation,0), ?), "
                "   has_water_supply = MAX(COALESCE(has_water_supply,0), ?), "
                "   has_sewer        = MAX(COALESCE(has_sewer,0), ?), "
                "   finish_notes     = COALESCE(NULLIF(finish_notes,''), ?), "
                "   furniture_notes  = COALESCE(NULLIF(furniture_notes,''), ?), "
                "   notes            = COALESCE(NULLIF(notes,''), ?) "
                "WHERE id = ?"),
                {ploshad.isEmpty() ? QVariant() : flexibleNumber(ploshad),
                 visota.isEmpty() ? QVariant() : flexibleNumber(visota),
                 truthy(ctx.text(*t, r, "vent")) ? 1 : 0,
                 truthy(ctx.text(*t, r, "voda")) ? 1 : 0,
                 truthy(ctx.text(*t, r, "kanal")) ? 1 : 0,
                 ctx.text(*t, r, "otdelka"),
                 ctx.text(*t, r, "mebel"),
                 extraText.isEmpty() ? QVariant() : QVariant(extraText),
                 locationId});
            if (ok)
                ctx.remember("SES_Pass", legacyId, locationId);
            ctx.tick(QStringLiteral("Объекты: SES_Pass"));
        }
    }

    // ---- OTD_O: доп. данные отдела -----------------------------------
    if (const BkoTable *t = ctx.source.table("OTD_O")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString legacyId = ctx.rawText(*t, r, "ID");
            if (legacyId.isEmpty()) {
                ctx.tick(QStringLiteral("Объекты: OTD_O"));
                continue;
            }
            if (!ctx.mapped("OTD_O", legacyId).isEmpty()) {
                ++ctx.result.skipped;
                ctx.tick(QStringLiteral("Объекты: OTD_O"));
                continue;
            }

            const QString idOtd = ctx.rawText(*t, r, "Id_OTD");
            const QString locationId = firstNonEmpty({
                ctx.mapped("spr_otd_filial", idOtd),
                ctx.mapped("spr_filial", idOtd)
            });
            if (locationId.isEmpty()) {
                ctx.warn(QStringLiteral(
                    "OTD_O #%1: объект (Id_OTD=%2) не найден среди импортированных "
                    "подразделений - запись пропущена").arg(legacyId, idOtd));
                ctx.tick(QStringLiteral("Объекты: OTD_O"));
                continue;
            }

            const QString responsibleId = ctx.findOrCreatePerson(ctx.text(*t, r, "OTV"));
            const bool ok = ctx.exec(QStringLiteral(
                "UPDATE locations SET "
                "   phone          = COALESCE(NULLIF(phone,''), ?), "
                "   address        = COALESCE(NULLIF(address,''), ?), "
                "   notes          = COALESCE(NULLIF(notes,''), ?), "
                "   responsible_id = COALESCE(responsible_id, ?) "
                "WHERE id = ?"),
                {ctx.text(*t, r, "Phone"),
                 ctx.text(*t, r, "ADRESS"),
                 ctx.text(*t, r, "Prim"),
                 responsibleId.isEmpty() ? QVariant() : QVariant(responsibleId),
                 locationId});
            if (ok)
                ctx.remember("OTD_O", legacyId, locationId);
            ctx.tick(QStringLiteral("Объекты: OTD_O"));
        }
    }
}

// ---------------------------------------------------------------------
// Этап 9А: USER_COMP -> equipment_users
// ---------------------------------------------------------------------
//
// Legacy-колонки (struktura_bko.sql; вариант по spec §15: Pass/UMEMO):
//   ID, ID_COMP, USERNAME, PASSWORD, EMAIL, EPASS, FIO, icq, PDC, MEMO, jabber.
// Пароль переносятся как есть: это XOR-строки legacy (ключ 1234567890),
// расшифровка - xorcipher::xorCrypt(s, false); предупреждение в отчёте.

void BkoImporter::importEquipmentUsers(Context &ctx)
{
    const BkoTable *t = ctx.source.table("USER_COMP");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "ID");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("Пользователи ПК"));
            continue;
        }
        if (!ctx.mapped("USER_COMP", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Пользователи ПК"));
            continue;
        }

        const QString equipmentId =
            ctx.mapped("kompy", ctx.rawText(*t, r, "ID_COMP"));
        if (equipmentId.isEmpty()) {
            ctx.warn(QStringLiteral(
                "USER_COMP #%1: компьютер (ID_COMP=%2) не импортирован - "
                "запись пропущена").arg(legacyId, ctx.rawText(*t, r, "ID_COMP")));
            ctx.tick(QStringLiteral("Пользователи ПК"));
            continue;
        }

        const QString name = firstNonEmpty({
            ctx.text(*t, r, "FIO"),
            ctx.text(*t, r, "USERNAME")
        });
        if (name.isEmpty()) {
            ctx.tick(QStringLiteral("Пользователи ПК"));
            continue;
        }

        const QString password = firstNonEmpty({
            ctx.text(*t, r, "PASSWORD"),
            ctx.text(*t, r, "Pass")
        });
        if (!password.isEmpty() && !ctx.passwordNoteShown) {
            ctx.passwordNoteShown = true;
            ctx.warn(QStringLiteral(
                "Пароли USER_COMP (PASSWORD/EPASS) переносятся как есть - "
                "это legacy-XOR-строки (ключ 1234567890), расшифровка: "
                "xorcipher::xorCrypt(значение, false)."));
        }

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO equipment_users("
                "id,equipment_id,name,login,password_hash,email,email_password,"
                "icq,jabber,pdc,memo,legacy_id,is_active) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,1)"),
                {id, equipmentId, name,
                 ctx.text(*t, r, "USERNAME"),                // login (spec §15)
                 password,                                   // XOR-строка как есть
                 ctx.text(*t, r, "EMAIL"),
                 ctx.text(*t, r, "EPASS"),
                 ctx.text(*t, r, "icq"),
                 ctx.text(*t, r, "jabber"),
                 truthy(ctx.text(*t, r, "PDC")) ? 1 : 0,
                 firstNonEmpty({ctx.text(*t, r, "MEMO"),
                                ctx.text(*t, r, "UMEMO")}),  // UMEMO - вариант spec
                 legacyId})) {
            ctx.remember("USER_COMP", legacyId, id);
            ++ctx.result.pcUsers;
        }
        ctx.tick(QStringLiteral("Пользователи ПК"));
    }
}

// ---------------------------------------------------------------------
// Этап 9А: Zametki / ZAM_OTD -> notes
// ---------------------------------------------------------------------
//
// Zametki (заметки по технике): id, NomerZamKomp, D_T/Date, Zametki, Master,
//   Id_Comp (+Comp_Name, Mesto_Compa) -> notes(equipment_id, ...).
// ZAM_OTD (заметки по объекту): ID, ID_ZAM/NomerZamOtd, DATE/D_T, ZAMETKA,
//   Master, ID_OTD (+uroven, vip) -> notes(location_id, ...). Объект
// ищется по карте SPR_OTD_FILIAL/SPR_FILIAL; ненайденный - пропуск
// с предупреждением (привязка к объекту для заметки обязательна).
//
// Разделение во вьюхах: zametki с equipment_id -> Zametki,
// без equipment_id (location-linked) -> ZAM_OTD.

void BkoImporter::importLegacyNotes(Context &ctx)
{
    // ---- Заметки по технике (Zametki) --------------------------------
    if (const BkoTable *t = ctx.source.table("Zametki")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString legacyId = ctx.rawText(*t, r, "Id");
            if (legacyId.isEmpty()) {
                ctx.tick(QStringLiteral("Заметки"));
                continue;
            }
            if (!ctx.mapped("Zametki", legacyId).isEmpty()) {
                ++ctx.result.skipped;
                ctx.tick(QStringLiteral("Заметки"));
                continue;
            }

            const QString equipmentId =
                ctx.mapped("kompy", ctx.rawText(*t, r, "Id_Comp"));
            if (equipmentId.isEmpty()) {
                ctx.warn(QStringLiteral(
                    "Zametki #%1: компьютер (Id_Comp=%2) не импортирован - "
                    "запись пропущена").arg(legacyId, ctx.rawText(*t, r, "Id_Comp")));
                ctx.tick(QStringLiteral("Заметки"));
                continue;
            }

            const QString id = dbu::uuid();
            if (ctx.exec(QStringLiteral(
                    "INSERT INTO notes("
                    "id,equipment_id,date,author,text,number,comp_name,"
                    "place_text,legacy_id) VALUES(?,?,?,?,?,?,?,?,?)"),
                    {id, equipmentId,
                     normalizedDateTime(firstNonEmpty({ctx.text(*t, r, "D_T"),
                                                       ctx.text(*t, r, "Date")})),
                     ctx.text(*t, r, "Master"),
                     ctx.text(*t, r, "Zametki"),
                     ctx.text(*t, r, "NomerZamKomp"),
                     ctx.text(*t, r, "Comp_Name"),
                     ctx.text(*t, r, "Mesto_Compa"),
                     legacyId})) {
                ctx.remember("Zametki", legacyId, id);
                ++ctx.result.notes;
            }
            ctx.tick(QStringLiteral("Заметки"));
        }
    }

    // ---- Заметки по объекту (ZAM_OTD) --------------------------------
    if (const BkoTable *t = ctx.source.table("ZAM_OTD")) {
        for (int r = 0; r < t->rows.size(); ++r) {
            const QString legacyId = ctx.rawText(*t, r, "ID");
            if (legacyId.isEmpty()) {
                ctx.tick(QStringLiteral("Заметки: ZAM_OTD"));
                continue;
            }
            if (!ctx.mapped("ZAM_OTD", legacyId).isEmpty()) {
                ++ctx.result.skipped;
                ctx.tick(QStringLiteral("Заметки: ZAM_OTD"));
                continue;
            }

            const QString idOtd = ctx.rawText(*t, r, "ID_OTD");
            const QString locationId = firstNonEmpty({
                ctx.mapped("spr_otd_filial", idOtd),
                ctx.mapped("spr_filial", idOtd)
            });
            if (locationId.isEmpty()) {
                ctx.warn(QStringLiteral(
                    "ZAM_OTD #%1: объект (ID_OTD=%2) не найден среди импортированных "
                    "подразделений - запись пропущена").arg(legacyId, idOtd));
                ctx.tick(QStringLiteral("Заметки: ZAM_OTD"));
                continue;
            }

            const QString id = dbu::uuid();
            if (ctx.exec(QStringLiteral(
                    "INSERT INTO notes("
                    "id,location_id,date,author,text,number,level,vip,legacy_id) "
                    "VALUES(?,?,?,?,?,?,?,?,?)"),
                    {id, locationId,
                     normalizedDateTime(firstNonEmpty({ctx.text(*t, r, "D_T"),
                                                       ctx.text(*t, r, "DATE")})),
                     ctx.text(*t, r, "Master"),
                     ctx.text(*t, r, "ZAMETKA"),
                     firstNonEmpty({ctx.text(*t, r, "NomerZamOtd"),
                                    ctx.text(*t, r, "ID_ZAM")}),
                     ctx.text(*t, r, "uroven"),
                     ctx.text(*t, r, "vip"),
                     legacyId})) {
                ctx.remember("ZAM_OTD", legacyId, id);
                ++ctx.result.notes;
            }
            ctx.tick(QStringLiteral("Заметки: ZAM_OTD"));
        }
    }
}

// ---------------------------------------------------------------------
// Этап 9А: Garantia_sis -> guarantees
// ---------------------------------------------------------------------
//
// Legacy: Id, Id_Comp, Postav, den/mesiac/god (вариант dump: Day/Month/Year),
//         day_o/month_o/Year_o (вариант dump: Day_O/Month_O/Year_O).
// Даты собираются из d/m/y строк; пустые/битые значения -> NULL.
// Postav: строка-наименование -> suppliers; только цифры (legacy-код
// SPR_Postav) в suppliers не создаются - уходят в guarantees.notes.

void BkoImporter::importGuarantees(Context &ctx)
{
    const BkoTable *t = ctx.source.table("Garantia_sis");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "Id");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("Гарантии"));
            continue;
        }
        if (!ctx.mapped("Garantia_sis", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Гарантии"));
            continue;
        }

        const QString equipmentId =
            ctx.mapped("kompy", ctx.rawText(*t, r, "Id_Comp"));

        const QString startDate = legacyDmyDate(
            firstNonEmpty({ctx.text(*t, r, "den"),    ctx.text(*t, r, "Day")}),
            firstNonEmpty({ctx.text(*t, r, "mesiac"), ctx.text(*t, r, "Month")}),
            firstNonEmpty({ctx.text(*t, r, "god"),    ctx.text(*t, r, "Year")}));
        const QString endDate = legacyDmyDate(
            firstNonEmpty({ctx.text(*t, r, "day_o"),  ctx.text(*t, r, "Day_O")}),
            firstNonEmpty({ctx.text(*t, r, "month_o"), ctx.text(*t, r, "Month_O")}),
            firstNonEmpty({ctx.text(*t, r, "year_o"), ctx.text(*t, r, "Year_O")}));

        const QString postav = ctx.text(*t, r, "Postav");
        QString supplierId;
        QString notes;
        if (!postav.isEmpty()) {
            if (isNumericOnly(postav)) {
                supplierId = ctx.mapped("spr_postav", postav);
                notes = QStringLiteral("Поставщик (legacy Postav): %1").arg(postav);
            } else {
                supplierId = ctx.findOrCreateSupplier(postav);
            }
        }

        if (equipmentId.isEmpty() && startDate.isEmpty() && endDate.isEmpty()
                && postav.isEmpty()) {
            ctx.tick(QStringLiteral("Гарантии"));
            continue;
        }

        if (equipmentId.isEmpty())
            ctx.warn(QStringLiteral(
                "Garantia_sis #%1: компьютер (Id_Comp=%2) не импортирован - "
                "гарантия перенесена без привязки к технике")
                         .arg(legacyId, ctx.rawText(*t, r, "Id_Comp")));

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO guarantees("
                "id,equipment_id,supplier_id,start_date,end_date,notes,legacy_id) "
                "VALUES(?,?,?,?,?,?,?)"),
                {id,
                 equipmentId.isEmpty() ? QVariant() : QVariant(equipmentId),
                 supplierId.isEmpty() ? QVariant() : QVariant(supplierId),
                 startDate.isEmpty() ? QVariant() : QVariant(startDate),
                 endDate.isEmpty() ? QVariant() : QVariant(endDate),
                 notes.isEmpty() ? QVariant() : QVariant(notes),
                 legacyId})) {
            ctx.remember("Garantia_sis", legacyId, id);
            ++ctx.result.warranties;
        }
        ctx.tick(QStringLiteral("Гарантии"));
    }
}

// ---------------------------------------------------------------------
// Этап 10Б: garant_comp -> guarantees (гарантии по компонентам)
// ---------------------------------------------------------------------
//
// Legacy: таблица garant_comp хранит ОДНУ запись на ПК (Id_Comp) с полями
// (стрuktur­a_bko.sql + MOD_GAR_CPL.vb, GCHTIO/PAMIAT/HARDY/...):
//   <БЛОК>_DP / _MP / _GP    - дата начала гарантии (день/месяц/год);
//   <БЛОК>_DPo / _MPo / _GPo - дата окончания;
//   <БЛОК>_POST              - поставщик (текст либо номер справочника
//                              spr_postav).
// Префиксы блоков: CPU, MB, RAM, HDD, SVGA, SOUND, CDROM, NET, MODEM,
// MONITOR, SCANER, AS, KEYBOARD, MOUSE, IBP, FS (фильтр), USB, PCI.
// FDD не импортируется - дисковод убран как устаревшая сущность.
//
// Набор дат ОДИН на блок (слот-специфичных дат в legacy нет), поэтому
// решение по сопоставлению с нативными компонентами:
//   * 0 компонент нужного типа - пропуск с предупреждением;
//   * 1 - гарантия привязывается к ней;
//   * >1 - гарантия блока покрывает ВСЕ слоты типа (position ASC), для
//     каждого создаётся своя строка guarantees; слот - порядковый номер
//     компоненты, что равно первым N по position при N=1 (единственный
//     набор дат в legacy).
// Гарантия с component_id NULL не создаётся, чтобы не загрязнять view
// Garantia_sis (условие component_id IS NULL).
//
// Идемпотентность: legacy_id_map(entity='guarantee_block',
// legacy_id = <Id_Comp>|<БЛОК>|<garant_comp.Id>#<слот>).

namespace {

struct GuaranteeBlockDef
{
    const char *prefix;  // префикс колонок в garant_comp
    const char *label;   // человекочитаемое имя блока (для отчёта)
    const char *types;   // кандидаты component_type через |
};

const GuaranteeBlockDef kGuaranteeBlocks[] = {
    { "CPU",  "процессор",         "cpu" },
    { "MB",   "материнская плата", "motherboard" },
    { "RAM",  "память",            "ram" },
    { "HDD",  "диск",              "storage" },
    { "SVGA", "видеокарта",        "gpu" },
    { "SOUND","звуковая карта",    "sound" },
    { "CDROM","привод",            "optical" },
    { "NET",  "сетевой адаптер",   "network" },
    { "MODEM","модем",             "modem" },
    { "MONITOR","монитор",         "monitor" },
    { "SCANER","сканер",           "scanner" },
    { "AS",   "прочее",            "other" },
    { "KEYBOARD","клавиатура",     "keyboard" },
    { "MOUSE","мышь",              "mouse" },
    { "IBP",  "ИБП",               "ups" },
    { "FS",   "фильтр",            "filter|other" },
    { "USB",  "USB",               "usb" },
    { "PCI",  "PCI",               "pci" },
};

} // namespace

void BkoImporter::importComponentWarranties(Context &ctx)
{
    const BkoTable *t = ctx.source.table("garant_comp");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyRowId = ctx.rawText(*t, r, "Id");
        const QString keyComp = ctx.rawText(*t, r, "Id_Comp");
        const QString equipmentId = ctx.mapped("kompy", keyComp);
        if (equipmentId.isEmpty()) {
            if (!keyComp.isEmpty())
                ctx.warn(QStringLiteral(
                    "garant_comp #%1: техника (Id_Comp=%2) не импортирована - "
                    "блоки гарантий пропущены").arg(legacyRowId, keyComp));
            ctx.tick(QStringLiteral("Гарантии по компонентам"));
            continue;
        }

        for (const GuaranteeBlockDef &block : kGuaranteeBlocks) {
            const QString prefix = QString::fromLatin1(block.prefix);

            const QString startDate = legacyDmyDate(
                ctx.text(*t, r, prefix + QStringLiteral("_DP")),
                ctx.text(*t, r, prefix + QStringLiteral("_MP")),
                ctx.text(*t, r, prefix + QStringLiteral("_GP")));
            const QString endDate = legacyDmyDate(
                ctx.text(*t, r, prefix + QStringLiteral("_DPo")),
                ctx.text(*t, r, prefix + QStringLiteral("_MPo")),
                ctx.text(*t, r, prefix + QStringLiteral("_GPo")));

            if (startDate.isEmpty() && endDate.isEmpty())
                continue; // блок не заведён в legacy

            // Поставщик блока: текст -> suppliers (создание ок),
            // число -> legacy-номер справочника spr_postav.
            const QString post = ctx.text(*t, r, prefix + QStringLiteral("_POST"));
            QString supplierId;
            QString supplierNote;
            if (!post.isEmpty()) {
                if (isNumericOnly(post)) {
                    supplierId = ctx.mapped("spr_postav", post);
                    supplierNote = QStringLiteral("Поставщик (legacy POST): %1").arg(post);
                } else {
                    supplierId = ctx.findOrCreateSupplier(post);
                }
            }

            // Компоненты нативной техники нужного типа (position ASC).
            const QStringList types = QString::fromLatin1(block.types)
                                          .split('|', Qt::SkipEmptyParts);
            QVector<QPair<QString, QString>> comps; // (id, component_type)
            for (const QString &type : types) {
                DbQuery q(ctx.db);
                q.prepare(QStringLiteral(
                    "SELECT id, component_type FROM equipment_components "
                    "WHERE equipment_id=? AND component_type=? "
                    "ORDER BY position, created_at, id"));
                q.addBindValue(equipmentId);
                q.addBindValue(type);
                if (q.exec()) {
                    while (q.next())
                        comps.append({q.value(0).toString(), q.value(1).toString()});
                }
                if (!comps.isEmpty())
                    break; // первый непустой тип-кандидат
            }

            if (comps.isEmpty()) {
                ctx.warn(QStringLiteral(
                    "garant_comp #%1 (%2, блок %3): компонент типа %4 у "
                    "техники нет - гарантия блока не перенесена")
                             .arg(legacyRowId, keyComp, prefix, block.types));
                continue;
            }

            // Гарантия блока -> каждая компонента типа (слот 1..N).
            const QString keyBase = QStringLiteral("%1|%2|%3")
                                        .arg(keyComp, prefix, legacyRowId);
            int slot = 0;
            for (const auto &comp : comps) {
                ++slot;
                const QString mapKey = QStringLiteral("%1#%2").arg(keyBase)
                                                                .arg(slot);
                if (!ctx.mapped("guarantee_block", mapKey).isEmpty())
                    continue; // уже импортировано

                const QString id = dbu::uuid();
                if (ctx.exec(QStringLiteral(
                        "INSERT INTO guarantees("
                        "id,equipment_id,component_id,supplier_id,start_date,"
                        "end_date,component_type,legacy_id,notes) "
                        "VALUES(?,?,?,?,?,?,?,?,?)"),
                        {id, equipmentId, comp.first,
                         supplierId.isEmpty() ? QVariant() : QVariant(supplierId),
                         startDate.isEmpty() ? QVariant() : QVariant(startDate),
                         endDate.isEmpty() ? QVariant() : QVariant(endDate),
                         comp.second,  // тип компоненты (учитывается view garant_comp)
                         QStringLiteral("%1#%2").arg(legacyRowId).arg(slot),
                         supplierNote})) {
                    ctx.remember("guarantee_block", mapKey, id);
                    ++ctx.result.componentWarranties;
                }
            }
        }

        ctx.tick(QStringLiteral("Гарантии по компонентам"));
    }
}

// ---------------------------------------------------------------------
// Этап 9А: net_port -> network_ports
// ---------------------------------------------------------------------
//
// Legacy: Id, id_net, port, net_n, mac. id_net -> kompy (карта), привязка
// обязательна; UNIQUE(equipment_id, port) натива учитывается заранее -
// повторный порт у того же устройства пропускается с предупреждением.

void BkoImporter::importNetPorts(Context &ctx)
{
    const BkoTable *t = ctx.source.table("net_port");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "Id");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("Сетевые порты"));
            continue;
        }
        if (!ctx.mapped("net_port", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Сетевые порты"));
            continue;
        }

        const QString equipmentId =
            ctx.mapped("kompy", ctx.rawText(*t, r, "id_net"));
        if (equipmentId.isEmpty()) {
            ctx.warn(QStringLiteral(
                "net_port #%1: устройство (id_net=%2) не импортировано - "
                "запись пропущена").arg(legacyId, ctx.rawText(*t, r, "id_net")));
            ctx.tick(QStringLiteral("Сетевые порты"));
            continue;
        }

        const QString port = ctx.text(*t, r, "port");
        const QString netName = ctx.text(*t, r, "net_n");
        const QString mac = ctx.text(*t, r, "mac");
        if (port.isEmpty() && netName.isEmpty() && mac.isEmpty()) {
            ctx.tick(QStringLiteral("Сетевые порты"));
            continue;
        }

        // Уже есть порт с таким же номером у этого устройства?
        const QString existing = ctx.scalar(QStringLiteral(
            "SELECT id FROM network_ports "
            "WHERE equipment_id=? AND COALESCE(port,'')=? LIMIT 1"),
            {equipmentId, port}).toString();
        if (!existing.isEmpty()) {
            ctx.warn(QStringLiteral(
                "net_port #%1: порт <b>%2</b> уже существует у устройства - "
                "запись пропущена (в native UNIQUE)").arg(legacyId, port));
            ctx.remember("net_port", legacyId, existing);
            ctx.tick(QStringLiteral("Сетевые порты"));
            continue;
        }

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO network_ports("
                "id,equipment_id,port,net_name,mac,legacy_id) "
                "VALUES(?,?,?,?,?,?)"),
                {id, equipmentId, port, netName, mac, legacyId})) {
            ctx.remember("net_port", legacyId, id);
            ++ctx.result.netPorts;
        }
        ctx.tick(QStringLiteral("Сетевые порты"));
    }
}

// ---------------------------------------------------------------------
// Этап 9А: remonty_plus -> repair_events
// ---------------------------------------------------------------------
//
// Legacy: id, id_rem, data, master, otzyv. id_rem -> Remont (карта).
// В нативе repair_events нет legacy_id - идемпотентность обеспечивается
// картой legacy_id_map(entity='remonty_plus'). Пустая дата в legacy
// заменяется текущим моментом (DEFAULT CURRENT_TIMESTAMP натива).

void BkoImporter::importRepairEvents(Context &ctx)
{
    const BkoTable *t = ctx.source.table("remonty_plus");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "id");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("Реакции на заявки"));
            continue;
        }
        if (!ctx.mapped("remonty_plus", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Реакции на заявки"));
            continue;
        }

        const QString repairId = ctx.mapped("Remont", ctx.rawText(*t, r, "id_rem"));
        if (repairId.isEmpty()) {
            ctx.warn(QStringLiteral(
                "remonty_plus #%1: заявка (id_rem=%2) не импортирована - "
                "запись пропущена").arg(legacyId, ctx.rawText(*t, r, "id_rem")));
            ctx.tick(QStringLiteral("Реакции на заявки"));
            continue;
        }

        QString when = normalizedDateTime(ctx.text(*t, r, "data"));
        if (when.isEmpty())
            when = QDateTime::currentDateTime().toString(Qt::ISODate);

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO repair_events("
                "id,repair_id,date,author,text,is_public) VALUES(?,?,?,?,?,1)"),
                {id, repairId, when,
                 ctx.text(*t, r, "master"),
                 ctx.text(*t, r, "otzyv")})) {
            ctx.remember("remonty_plus", legacyId, id);
            ++ctx.result.repairEvents;
        }
        ctx.tick(QStringLiteral("Реакции на заявки"));
    }
}

// ---------------------------------------------------------------------
// Этап 9А: TBL_NET_MAG -> cable_journal
// ---------------------------------------------------------------------
//
// Legacy: id, id_line, tip_cab, dlin_cab, tip_cab_line, SVT, NET_PORT_SVT,
//         PHONE, SVT_MEMO, COMMUTATOR, NET_PORT_COMMUTATOR, COMMUTATOR_MEMO,
//         PREF, sID.
// SVT/COMMUTATOR -> equipment по карте kompy; значения без привязки (0 /
// не найдены) переносятся, предупреждение - в отчёт.

void BkoImporter::importCableJournal(Context &ctx)
{
    const BkoTable *t = ctx.source.table("TBL_NET_MAG");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "id");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("Журнал СКС"));
            continue;
        }
        if (!ctx.mapped("TBL_NET_MAG", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("Журнал СКС"));
            continue;
        }

        const QString svtRaw = ctx.rawText(*t, r, "SVT");
        const QString commRaw = ctx.rawText(*t, r, "COMMUTATOR");
        const QString equipmentId = ctx.mapped("kompy", svtRaw);
        const QString commutatorId = ctx.mapped("kompy", commRaw);
        if (equipmentId.isEmpty() && !svtRaw.isEmpty() && svtRaw != "0")
            ctx.warn(QStringLiteral(
                "TBL_NET_MAG #%1: СВТ (SVT=%2) не найдено в технике - "
                "связь не проставлена").arg(legacyId, svtRaw));
        if (commutatorId.isEmpty() && !commRaw.isEmpty() && commRaw != "0")
            ctx.warn(QStringLiteral(
                "TBL_NET_MAG #%1: коммутатор (COMMUTATOR=%2) не найден в технике - "
                "связь не проставлена").arg(legacyId, commRaw));

        const QString svtMemo = ctx.text(*t, r, "SVT_MEMO");
        const QString commMemo = ctx.text(*t, r, "COMMUTATOR_MEMO");

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO cable_journal("
                "id,line_id,cable_type,cable_length,panel_type,equipment_id,"
                "svt_memo,port,phone,commutator_equipment_id,commutator_port,"
                "commutator_memo,equipment_note,commutator_note,pref,sks_id,"
                "legacy_id) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                {id,
                 ctx.text(*t, r, "id_line"),
                 ctx.text(*t, r, "tip_cab"),
                 t->integer(r, "dlin_cab"),
                 ctx.text(*t, r, "tip_cab_line"),
                 equipmentId.isEmpty() ? QVariant() : QVariant(equipmentId),
                 svtMemo,
                 ctx.text(*t, r, "NET_PORT_SVT"),
                 ctx.text(*t, r, "PHONE"),
                 commutatorId.isEmpty() ? QVariant() : QVariant(commutatorId),
                 ctx.text(*t, r, "NET_PORT_COMMUTATOR"),
                 commMemo,
                 svtMemo,   // equipment_note - дубль SVT_MEMO (две колонки натива)
                 commMemo,  // commutator_note - дубль COMMUTATOR_MEMO
                 ctx.text(*t, r, "PREF"),
                 t->integer(r, "sID"),
                 legacyId})) {
            ctx.remember("TBL_NET_MAG", legacyId, id);
            ++ctx.result.cableLines;
        }
        ctx.tick(QStringLiteral("Журнал СКС"));
    }
}

// ---------------------------------------------------------------------
// Этап 9А: TBL_PPR -> maintenance_plan
// ---------------------------------------------------------------------
//
// Legacy: id, ID_COMP, TIP_CAB, TIP_TO, KVARTAL_TO, YEAR_TO.
// ID_COMP -> equipment по карте kompy; план без привязки переносится
// (equipment_id в нативе допускает NULL), предупреждение - в отчёт.

void BkoImporter::importMaintenancePlans(Context &ctx)
{
    const BkoTable *t = ctx.source.table("TBL_PPR");
    if (!t)
        return;

    for (int r = 0; r < t->rows.size(); ++r) {
        const QString legacyId = ctx.rawText(*t, r, "id");
        if (legacyId.isEmpty()) {
            ctx.tick(QStringLiteral("ППР"));
            continue;
        }
        if (!ctx.mapped("TBL_PPR", legacyId).isEmpty()) {
            ++ctx.result.skipped;
            ctx.tick(QStringLiteral("ППР"));
            continue;
        }

        const QString tipTo = ctx.text(*t, r, "TIP_TO");
        const QString kvartal = ctx.text(*t, r, "KVARTAL_TO");
        const QString year = ctx.text(*t, r, "YEAR_TO");
        const QString tipCab = ctx.text(*t, r, "TIP_CAB");

        const QString idCompRaw = ctx.rawText(*t, r, "ID_COMP");
        const QString equipmentId = ctx.mapped("kompy", idCompRaw);
        if (equipmentId.isEmpty() && !idCompRaw.isEmpty() && idCompRaw != "0")
            ctx.warn(QStringLiteral(
                "TBL_PPR #%1: техника (ID_COMP=%2) не импортирована - план "
                "перенесён без привязки").arg(legacyId, idCompRaw));

        const QString id = dbu::uuid();
        if (ctx.exec(QStringLiteral(
                "INSERT INTO maintenance_plan("
                "id,equipment_id,tip_to,kvartal,year,tip_cab,legacy_id) "
                "VALUES(?,?,?,?,?,?,?)"),
                {id,
                 equipmentId.isEmpty() ? QVariant() : QVariant(equipmentId),
                 tipTo, kvartal, year, tipCab, legacyId})) {
            ctx.remember("TBL_PPR", legacyId, id);
            ++ctx.result.maintenancePlans;
        }
        ctx.tick(QStringLiteral("ППР"));
    }
}
