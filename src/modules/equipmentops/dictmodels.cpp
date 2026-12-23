#include "dictmodels.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "database/dbquery.h"

// ---------------------------------------------------------------------
// Код справочника моделей по названию типа техники / категории.
// BKO-справочники (судя по импорту SPR_*):
//   printer/mfu/kopir/scaner/monitor/ibp/mouse/keyboard/phone/fax/
//   photo/sound/optical/modem/usb/net/net_dev/dev_net/other …
// ---------------------------------------------------------------------
QString dictmodels::codeForTypeName(const QString &typeName,
                                    const QString &category)
{
    const QString s = (typeName + " " + category).toLower();

    if (s.contains(QStringLiteral("мфу")))
        return QStringLiteral("mfu");
    if (s.contains(QStringLiteral("копир")))
        return QStringLiteral("kopir");
    if (s.contains(QStringLiteral("принтер")) || s.contains(QStringLiteral("плоттер")))
        return QStringLiteral("printer");
    if (s.contains(QStringLiteral("сканер")))
        return QStringLiteral("scaner");
    if (s.contains(QStringLiteral("монитор")))
        return QStringLiteral("monitor");
    if (s.contains(QStringLiteral("ибп")) || s.contains(QLatin1String("ups"))
        || s.contains(QStringLiteral("батаре")))
        return QStringLiteral("ibp");
    if (s.contains(QStringLiteral("клавиат")))
        return QStringLiteral("keyboard");
    if (s.contains(QStringLiteral("мышь")))
        return QStringLiteral("mouse");
    if (s.contains(QStringLiteral("телефон")))
        return QStringLiteral("phone");
    if (s.contains(QStringLiteral("факс")))
        return QStringLiteral("fax");
    if (s.contains(QStringLiteral("фото")))
        return QStringLiteral("photo");
    if (s.contains(QStringLiteral("звук")))
        return QStringLiteral("sound");
    if (s.contains(QStringLiteral("оптичес")) || s.contains(QStringLiteral("привод"))
        || s.contains(QLatin1String("dvd")) || s.contains(QLatin1String("cd-"))
        || s.contains(QLatin1String("cd ")) || s.contains(QLatin1String("fdd"))
        || s.contains(QStringLiteral("дискет")))
        return QStringLiteral("optical");
    if (s.contains(QStringLiteral("модем")))
        return QStringLiteral("modem");
    if (s.contains(QLatin1String("usb")))
        return QStringLiteral("usb");
    if (s.contains(QStringLiteral("коммутатор")) || s.contains(QStringLiteral("маршрутиз"))
        || s.contains(QStringLiteral("свитч")) || s.contains(QStringLiteral("роутер"))
        || s.contains(QLatin1String("hub")) || s.contains(QStringLiteral("конвертор"))
        || s.contains(QStringLiteral("сетев")))
        // Сетевые устройства: типы (net_dev) + модели устройств
        // (dev_net) + сетевые адаптеры/карты (net).
        return QStringLiteral("net");
    if (s.contains(QStringLiteral("прочее")) || s.contains(QLatin1String("other")))
        // Обратная связь пользователя: тип Прочее оборудование
        // (и любые типы категории other - ленточные библиотеки,
        // преобразователи интерфейсов, контроллеры…) - единый
        // справочник моделей Прочее оборудование (dict other).
        return QStringLiteral("other");
    if (s.contains(QStringLiteral("контейнер")) || s.contains(QStringLiteral("корпус")))
        return QStringLiteral("other");
    return QString();
}

QStringList dictmodels::listModels(const QStringList &dictTypes)
{
    QStringList out;
    if (dictTypes.isEmpty())
        return out;

    // Несколько кодов - объединение без повторов (нетто-список).
    QStringList where;
    QVariantList binds;
    for (const QString &t : dictTypes) {
        if (t.trimmed().isEmpty())
            continue;
        where << QStringLiteral("dict_type = ?");
        binds << t.trimmed();
    }
    if (where.isEmpty())
        return out;

    DbQuery q = dbu::select(QStringLiteral(
        "SELECT name FROM dictionaries "
        "WHERE (%1) AND COALESCE(name, '') <> '' "
        "  AND COALESCE(is_archived, 0) = 0 "
        "ORDER BY name COLLATE NOCASE").arg(where.join(QStringLiteral(" OR "))),
        binds);
    while (q.next()) {
        const QString name = q.value(0).toString().trimmed();
        if (!name.isEmpty() && !out.contains(name, Qt::CaseInsensitive))
            out << name;
    }
    return out;
}

bool dictmodels::contains(const QString &dictType, const QString &name)
{
    const QString t = name.trimmed();
    if (t.isEmpty())
        return false;
    // Семантика как у listModels(): архивные записи списком не видны -
    // иначе ensureEntry не доходит до ветки возврата архивной строки
    // в работу (запись числилась содержащейся, оставаясь в архиве).
    return dbu::scalar(QStringLiteral(
        "SELECT COUNT(*) FROM dictionaries "
        "WHERE dict_type = ? AND name = ? COLLATE NOCASE "
        "  AND COALESCE(is_archived, 0) = 0"),
        { dictType, t }).toInt() > 0;
}

bool dictmodels::ensureEntry(const QString &dictType, const QString &name)
{
    const QString t = name.trimmed();
    if (dictType.trimmed().isEmpty() || t.isEmpty())
        return false;
    if (contains(dictType, t))
        return true;

    // Архивная строка берётся обратно в работу (не создавать дубликат).
    // БАГА (обратная связь: автопополнение словарей устройств не работало):
    // UPDATE без совпадений в SQLite проходит УСПЕШНО с 0 затронутых
    // строк, поэтому проверка dbu::execute() здесь всегда давала true
    // и до INSERT дело никогда не доходило - новые модели не попадали
    // в справочник. Успех засчитываем только по numRowsAffected().
    DbQuery q = DatabaseManager::instance().exec(
        QStringLiteral("UPDATE dictionaries SET is_archived = 0 "
                       "WHERE dict_type = ? AND name = ? COLLATE NOCASE"),
        { dictType, t });
    if (q.lastError().isValid()) {
        qWarning() << "dictmodels::ensureEntry: restore archived failed:"
                   << q.lastError().text();
        return false;
    }
    if (q.numRowsAffected() > 0)
        return true;

    return dbu::execute(QStringLiteral(
        "INSERT OR IGNORE INTO dictionaries(id, dict_type, name) "
        "VALUES(?, ?, ?)"), { dbu::uuid(), dictType.trimmed(), t });
}
