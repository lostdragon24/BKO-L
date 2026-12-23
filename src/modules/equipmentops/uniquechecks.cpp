#include "uniquechecks.h"

#include "database/db_utils.h"

#include <QSqlQuery>
#include "database/dbquery.h"

// Этап 19 (баг №1 от пользователя): проверка уникальности номеров
// объектов учёта при сохранении (аналог настройки BKO).
namespace uniquechecks {

namespace {

/** Совпадения по одному полю equipment (field - serial_number или
 *  inventory_number); значение ищется без учёта регистра, пустые
 *  значения игнорируются; excludeId - своя карточка при редактировании
 *  (пустое = новая карточка - фильтр не добавляется: пустой QString
 *  уходит в SQLite как NULL и id <> NULL отсекал бы все строки). */
QStringList fieldConflicts(const QString &fieldName, const QString &value,
                           const QString &label, const QString &excludeId)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty())
        return {};

    QString sql = QStringLiteral(
        "SELECT COALESCE(t.name, ''), COALESCE(e.network_name, ''), "
        "       COALESCE(e.alias, ''), COALESCE(e.model, ''), e.%1 "
        "FROM equipment e LEFT JOIN equipment_types t ON t.id = e.type_id "
        "WHERE COALESCE(TRIM(e.%1), '') <> '' "
        "  AND UPPER(TRIM(e.%1)) = UPPER(?)").arg(fieldName);
    QVariantList binds { trimmed };
    const QString exclude = excludeId.trimmed();
    if (!exclude.isEmpty()) {
        // Свою карточку при редактировании исключаем по id.
        sql += QStringLiteral(" AND e.id <> ?");
        binds << exclude;
    }
    sql += QStringLiteral(
        " ORDER BY COALESCE(e.network_name, e.alias, e.model, t.name, e.id)");

    QStringList lines;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        const QString typeName = q.value(0).toString();
        const QString networkName = q.value(1).toString();
        const QString alias = q.value(2).toString();
        const QString model = q.value(3).toString();
        const QString number = q.value(4).toString();

        // Имя объекта-конкурента: сетевое имя -> псевдоним -> модель.
        QString obj = networkName;
        if (obj.isEmpty())
            obj = alias;
        if (obj.isEmpty())
            obj = model;
        if (obj.isEmpty())
            obj = QStringLiteral("без имени");
        const QString withType = typeName.isEmpty()
            ? obj : QStringLiteral("%1 <b>%2</b>").arg(typeName, obj);
        lines << QStringLiteral("%1 <b>%2</b> занят объектом %3")
                     .arg(label, number, withType);
    }
    return lines;
}

/** Совпадения по одному полю комплектующих (equipment_components;
 *  этап 21 п.1: уникальность серийных/инвентарных номеров распространяется
 *  и на комплектующие). Исключение - своя строка по id. */
QStringList componentFieldConflicts(const QString &fieldName,
                                    const QString &value,
                                    const QString &label,
                                    const QString &excludeId)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty())
        return {};

    QString sql = QStringLiteral(
        "SELECT c.component_type, COALESCE(c.model, ''), "
        "       COALESCE(e.network_name, ''), COALESCE(e.alias, ''), "
        "       COALESCE(e.model, ''), c.%1 "
        "FROM equipment_components c "
        "LEFT JOIN equipment e ON e.id = c.equipment_id "
        "WHERE COALESCE(TRIM(c.%1), '') <> '' "
        "  AND UPPER(TRIM(c.%1)) = UPPER(?)").arg(fieldName);
    QVariantList binds { trimmed };
    const QString exclude = excludeId.trimmed();
    if (!exclude.isEmpty()) {
        sql += QStringLiteral(" AND c.id <> ?");
        binds << exclude;
    }
    sql += QStringLiteral(" ORDER BY COALESCE(c.model, c.%1)").arg(fieldName);

    QStringList lines;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        const QString typeCode = q.value(0).toString();
        const QString compModel = q.value(1).toString();
        const QString networkName = q.value(2).toString();
        const QString alias = q.value(3).toString();
        const QString hostModel = q.value(4).toString();
        const QString number = q.value(5).toString();

        // Объект-владелец: сетевое имя -> псевдоним -> модель.
        QString host = networkName;
        if (host.isEmpty())
            host = alias;
        if (host.isEmpty())
            host = hostModel;
        const QString shown = compModel.isEmpty()
            ? typeCode : QStringLiteral("%1 (%2)").arg(compModel, typeCode);
        lines << QStringLiteral("%1 <b>%2</b> - уже у комплектующего %3 на объекте %4")
                     .arg(label, number, shown,
                          host.isEmpty() ? QStringLiteral("-") : host);
    }
    return lines;
}

} // namespace

QStringList checkEquipment(const Check &check)
{
    QStringList all;
    if (check.checkSerial)
        all << fieldConflicts(QStringLiteral("serial_number"), check.serial,
                              QStringLiteral("Серийный №"), check.excludeId);
    if (check.checkInventory)
        all << fieldConflicts(QStringLiteral("inventory_number"), check.inventory,
                              QStringLiteral("Инвентарный №"), check.excludeId);
    return all;
}

QStringList checkComponents(const Check &check)
{
    QStringList all;
    if (check.checkSerial)
        all << componentFieldConflicts(QStringLiteral("serial_number"),
                                       check.serial,
                                       QStringLiteral("Серийный №"),
                                       check.excludeId);
    if (check.checkInventory)
        all << componentFieldConflicts(QStringLiteral("inventory_number"),
                                       check.inventory,
                                       QStringLiteral("Инвентарный №"),
                                       check.excludeId);
    return all;
}

} // namespace uniquechecks
