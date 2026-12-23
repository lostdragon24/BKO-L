// Этап 5: EquipmentOps - операции на записи техники.
// Порт legacy BKO: Копия техники (CopyToolStripMenuItem, spec §22),
// Полное удаление REMOVE_TEHN (MOD_REMOVE), массовое удаление по месту
// (mnuDeltoBranch) и удаление пустой локации (DeleteBranche).
//
// Принципы порта (как в PeripheryOps):
//  - только prepared SQL (bind-параметры);
//  - всё в транзакции, ошибка -> rollback;
//  - id - UUID (GENID() заменён на DatabaseManager::generateUuid());
//  - модуль не показывает UI: отчёты возвращаются структурами;
//  - таблицы без FK на equipment подчистятся ЯВНО, каскадные (FK
//    ON DELETE CASCADE) тоже удаляются руками - защита от БД, где
//    PRAGMA foreign_keys = off.

#include "equipmentops.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDebug>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include "database/dbquery.h"
#include "database/sqldialect.h"

namespace EquipmentOps {

// ---------------------------------------------------------------------
// Отчёты
// ---------------------------------------------------------------------
int DeepDeleteCounts::total() const
{
    return components + networkInterfaces + networkPorts + equipmentPci
         + software + users + notes + repairs + repairParts + repairEvents
         + movements + guarantees + maintenance + maintenancePlan + reminders
         + attachments + inventoryLines + cableLines;
}

bool DeepDeleteCounts::any() const
{
    return total() > 0 || children > 0;
}

QString CloneResult::report() const
{
    QStringList lines;
    if (ok)
        lines << QStringLiteral("📋 Копия создана.");
    else
        lines << QStringLiteral("❌ Копия не создана: %1").arg(errors.join("; "));
    if (ok) {
        lines << QStringLiteral("Псевдоним клона: %1").arg(newAlias);
        lines << QStringLiteral("Скопировано комплектующих: %1").arg(componentsCloned);
        lines << QStringLiteral("id клона: %1").arg(newId);
    }
    return lines.join(QLatin1Char('\n'));
}

QString DeepDeleteResult::report() const
{
    QStringList lines;
    if (alreadyGone)
        lines << QStringLiteral("Запись уже была удалена ранее.");
    else if (ok)
        lines << QStringLiteral("🗑 Полное удаление выполнено: удалено строк - %1.")
                     .arg(rowsDeleted);
    else
        lines << QStringLiteral("❌ Удаление не выполнено.");
    if (childrenRemoved && childrenRemovedCount > 0)
        lines << QStringLiteral("Удалено записей-детей (периферии): %1 ")
                     .arg(childrenRemovedCount);
    if (!childrenRemoved && childrenDetached > 0)
        lines << QStringLiteral("Отвязано записей-детей (остались на месте): %1")
                     .arg(childrenDetached);
    if (!errors.isEmpty())
        lines << QStringLiteral("Ошибок: %1.\n%2")
                     .arg(errors.size())
                     .arg(errors.join(QLatin1Char('\n')));
    return lines.join(QLatin1Char('\n'));
}

// ---------------------------------------------------------------------
// Вспомогательные: читаемая подпись таблицы (для журнала)
// ---------------------------------------------------------------------
namespace {

QString errorText(DbQuery &q, const QString &context)
{
    return QStringLiteral("%1: %2").arg(context, q.lastError().text());
}

/** Обёртка DELETE/UPDATE: выполняет запрос, возвращает успех; число
 *  затронутых строк аккумулирует в @p affected. */
bool execCount(DbQuery &q, int *affected, QString *errorOut)
{
    if (!q.exec()) {
        if (errorOut)
            *errorOut = q.lastError().text();
        qWarning() << "EquipmentOps:" << q.lastError().text() << "\n"
                   << q.lastQuery();
        return false;
    }
    if (affected)
        *affected += q.numRowsAffected();
    return true;
}

/** Список всех записей поддерева: запись + все потомки по
 *  parent_equipment_id (legacy PCL); 0/пустая строка = нет родителя. */
QStringList descendantIds(const QString &rootId, QString *errorOut)
{
    QStringList ids;
    DbQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral(
        "WITH RECURSIVE kids(id) AS ( "
        "  SELECT ? "
        "  UNION ALL "
        "  SELECT e.id FROM equipment e "
        "  JOIN kids k ON e.parent_equipment_id = k.id "
        "             AND COALESCE(TRIM(e.parent_equipment_id), '') <> '' "
        "             AND TRIM(e.parent_equipment_id) <> '0' "
        ") SELECT id FROM kids"));
    q.addBindValue(rootId);
    if (!q.exec()) {
        if (errorOut)
            *errorOut = errorText(q, QStringLiteral("выборка поддерева PCL"));
        return ids;
    }
    while (q.next())
        ids << q.value(0).toString();
    return ids;
}

} // namespace

// =====================================================================
// Копия техники (спека §22)
// =====================================================================
CloneResult cloneEquipment(const QString &equipmentId, const CloneOptions &options)
{
    CloneResult result;
    QSqlDatabase connection = DatabaseManager::instance().database();

    // Источник.
    QSqlRecord src;
    {
        DbQuery q(connection);
        q.prepare(QStringLiteral("SELECT * FROM equipment WHERE id = ?"));
        q.addBindValue(equipmentId);
        if (!q.exec()) {
            result.errors << errorText(q, QStringLiteral("SELECT источника"));
            return result;
        }
        if (!q.next()) {
            result.errors << QStringLiteral("Запись техники не найдена: %1")
                                   .arg(equipmentId);
            return result;
        }
        src = q.record();
    }

    const QString newId = dbu::uuid();

    // Клон псевдонима: … (копия) (пустой -> (копия)).
    const QString srcAlias = src.value(QLatin1String("alias")).toString();
    const QString newAlias = srcAlias.trimmed().isEmpty()
                                 ? QStringLiteral("(копия)")
                                 : srcAlias + QStringLiteral(" (копия)");
    result.newId = newId;
    result.newAlias = newAlias;

    // Спека §22: серийные/лицензионные №№, №№ пломб и чеки/SF очищаются
    // перед вставкой (лишние реквизиты не наследуются); инвентарный №
    // в legacy не очищался (INV_NO_SYSTEM, инвентарь по необходимости).
    QHash<QString, QVariant> overrides;
    overrides.insert(QStringLiteral("id"), newId);
    overrides.insert(QStringLiteral("alias"), newAlias);
    overrides.insert(QStringLiteral("parent_equipment_id"), QVariant()); // PCL-клон
    if (options.clearSerials)
        overrides.insert(QStringLiteral("serial_number"), QVariant());
    if (options.clearSeal) {
        // №№ пломб + дата пломбировки (Nplomb/Dplomb) и чеки/SF (SF №/dataSF).
        overrides.insert(QStringLiteral("seal_number"), QVariant());
        overrides.insert(QStringLiteral("seal_date"), QVariant());
        overrides.insert(QStringLiteral("invoice_number"), QVariant());
    }
    if (options.clearInventory)
        overrides.insert(QStringLiteral("inventory_number"), QVariant());
    // Клон - новая единица учёта: флаги списания сбрасываются.
    overrides.insert(QStringLiteral("is_written_off"), 0);
    overrides.insert(QStringLiteral("write_off_date"), QVariant());

    // Клон - только чистая запись; created_at/updated_at пусть проставит БД.
    const QSet<QString> skip = {
        QStringLiteral("created_at"),
        QStringLiteral("updated_at")
    };

    QStringList columns;
    QStringList placeholders;
    QVariantList values;
    for (int i = 0; i < src.count(); ++i) {
        const QString name = src.fieldName(i);
        if (skip.contains(name)) {
            // Пропущенные колонки не конфликтуют с overrides
            // (id сдаётся отдельно, служебные даты пусть проставит БД).
            overrides.remove(name);
            continue;
        }
        columns << SqlDialect::instance().quoteIdentifier(name);
        placeholders << QStringLiteral("?");
        if (overrides.contains(name))
            values << overrides.take(name);
        else
            values << src.value(i);
    }
    // все вставленные override-поля должны попасть в VALUES
    // (колонки отсутствовать не могут - cloned из той же таблицы).
    if (!overrides.isEmpty()) {
        result.errors << QStringLiteral("Неожиданные поля оборудования: %1")
                                .arg(QStringList(overrides.keys())
                                         .join(", "));
        return result;
    }

    if (!connection.transaction()) {
        result.errors << QStringLiteral("Не удалось начать транзакцию: %1")
                                .arg(connection.lastError().text());
        return result;
    }

    bool ok = true;
    {
        DbQuery ins(connection);
        ins.prepare(QStringLiteral(
            "INSERT INTO equipment (%1) VALUES (%2)")
            .arg(columns.join(QStringLiteral(", ")),
                 placeholders.join(QStringLiteral(", "))));
        for (const QVariant &v : QVariantList(values))
            ins.addBindValue(v);
        if (!ins.exec()) {
            result.errors << errorText(ins, QStringLiteral("INSERT копии"));
            ok = false;
        }
    }

    // Комплектующие: строки equipment_components клонируются (SN -
    // согласно опции), сетевые интерфейсы/порты/PCI НЕ копируются
    // (решение по спеке §22: клон пустой).
    if (ok && options.cloneComponents) {
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "SELECT * FROM equipment_components WHERE equipment_id = ?"));
        q.addBindValue(equipmentId);
        if (q.exec()) {
            while (q.next() && ok) {
                const QSqlRecord row = q.record();
                // id строки - НОВЫЙ UUID (строка-клон), created_at пусть
                // проставит БД; equipment_id -> запись-клон.
                const QSet<QString> skipComp = {
                    QStringLiteral("created_at")
                };
                QStringList cCols, cPlaceh;
                QVariantList cVals;
                for (int i = 0; i < row.count(); ++i) {
                    const QString name = row.fieldName(i);
                    if (skipComp.contains(name))
                        continue;
                    cCols << name;
                    cPlaceh << QStringLiteral("?");
                    if (name == QLatin1String("id"))
                        cVals << QVariant(dbu::uuid());
                    else if (name == QLatin1String("equipment_id"))
                        cVals << QVariant(newId);
                    else if (name == QLatin1String("serial_number")
                             && options.clearSerials)
                        cVals << QVariant();
                    else
                        cVals << row.value(i);
                }
                DbQuery ic(connection);
                ic.prepare(QStringLiteral(
                    "INSERT INTO equipment_components (%1) VALUES (%2)")
                    .arg(cCols.join(QStringLiteral(", ")),
                         cPlaceh.join(QStringLiteral(", "))));
                for (const QVariant &v : cVals)
                    ic.addBindValue(v);
                if (!ic.exec()) {
                    // Диагностика: логируем сам SQL и значения bind-ов.
                    QStringList vv;
                    for (const QVariant &v : cVals)
                        vv << (v.isNull() ? QStringLiteral("<NULL>")
                                          : QStringLiteral("<%1>%2")
                                                .arg(QString(v.typeName()), v.toString()));
                    qWarning() << "EquipmentOps: INSERT комплектующей ошибка" << ic.lastError().text()
                               << "\nSQL:" << ic.lastQuery()
                               << "\nbindings:" << vv.join(QStringLiteral(" | "));
                    result.errors << errorText(
                        ic, QStringLiteral("INSERT комплектующей"));
                    ok = false;
                } else {
                    ++result.componentsCloned;
                }
            }
        } else {
            result.errors << errorText(q, QStringLiteral("SELECT комплектующих"));
            ok = false;
        }
    }

    if (!ok) {
        connection.rollback();
        return result;
    }
    if (!connection.commit()) {
        result.errors << QStringLiteral("COMMIT не удался: %1")
                                .arg(connection.lastError().text());
        connection.rollback();
        return result;
    }

    result.ok = true;

    DatabaseManager &db = DatabaseManager::instance();
    db.logAction(QStringLiteral("copy"), QStringLiteral("equipment"), newId,
                 QStringLiteral("Копия записи %1 (комплектующих: %2, "
                                "серийники: %3, инв.№: %4)")
                     .arg(equipmentId)
                     .arg(result.componentsCloned)
                     .arg(options.clearSerials ? QStringLiteral("очищены")
                                               : QStringLiteral("сохранены"))
                     .arg(options.clearInventory ? QStringLiteral("очищен")
                                                 : QStringLiteral("сохранён")));
    return result;
}

// =====================================================================
// Подсчёт связей (диалог подтверждения REMOVE_TEHN)
// =====================================================================
DeepDeleteCounts countRefs(const QString &equipmentId, QString *errorOut)
{
    DeepDeleteCounts c;
    if (errorOut)
        errorOut->clear();
    if (equipmentId.trimmed().isEmpty())
        return c;

    DbQuery q(DatabaseManager::instance().database());
    // Один SELECT со скалярными подзапросами: все таблицы со ссылкой
    // на equipment (FK и голые ссылки) - см. комментарии modуля.
    q.prepare(QStringLiteral(
        "SELECT "
        " (SELECT COUNT(*) FROM equipment_components   WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM network_interfaces     WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM network_ports          WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM equipment_pci          WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM software_installations WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM equipment_users        WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM notes                  WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM repairs                WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM repair_parts  rp JOIN repairs r ON r.id = rp.repair_id "
        "    WHERE r.equipment_id = :id), "
        " (SELECT COUNT(*) FROM repair_events re JOIN repairs r ON r.id = re.repair_id "
        "    WHERE r.equipment_id = :id), "
        " (SELECT COUNT(*) FROM movements              WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM guarantees             WHERE equipment_id = :id "
        "    OR component_id IN (SELECT id FROM equipment_components "
        "                        WHERE equipment_id = :id)), "
        " (SELECT COUNT(*) FROM maintenance            WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM maintenance_plan       WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM reminders              WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM equipment_attachments  "
        "    WHERE entity_type = 'equipment' AND entity_id = :id), "
        " (SELECT COUNT(*) FROM inventory_lines        WHERE equipment_id = :id), "
        " (SELECT COUNT(*) FROM cable_journal          WHERE equipment_id = :id "
        "    OR commutator_id = :id OR commutator_equipment_id = :id), "
        " (SELECT COUNT(*) FROM equipment WHERE parent_equipment_id = :id)"));
    q.bindValue(QStringLiteral(":id"), equipmentId);
    if (!q.exec()) {
        if (errorOut)
            *errorOut = errorText(q, QStringLiteral("подсчёт связей"));
        qWarning() << "EquipmentOps::countRefs:" << q.lastError().text();
        return c;
    }
    if (!q.next())
        return c;
    c.components        = q.value(0).toInt();
    c.networkInterfaces = q.value(1).toInt();
    c.networkPorts      = q.value(2).toInt();
    c.equipmentPci      = q.value(3).toInt();
    c.software          = q.value(4).toInt();
    c.users             = q.value(5).toInt();
    c.notes             = q.value(6).toInt();
    c.repairs           = q.value(7).toInt();
    c.repairParts       = q.value(8).toInt();
    c.repairEvents      = q.value(9).toInt();
    c.movements         = q.value(10).toInt();
    c.guarantees        = q.value(11).toInt();
    c.maintenance       = q.value(12).toInt();
    c.maintenancePlan   = q.value(13).toInt();
    c.reminders         = q.value(14).toInt();
    c.attachments       = q.value(15).toInt();
    c.inventoryLines    = q.value(16).toInt();
    c.cableLines        = q.value(17).toInt();
    c.children          = q.value(18).toInt();
    return c;
}

// =====================================================================
// Полное удаление (REMOVE_TEHN)
// =====================================================================
DeepDeleteResult deepDelete(const QString &equipmentId,
                            const DeepDeleteOptions &options)
{
    DeepDeleteResult result;
    QSqlDatabase connection = DatabaseManager::instance().database();

    if (equipmentId.trimmed().isEmpty()) {
        result.errors << QStringLiteral("Пустой id техники.");
        return result;
    }

    // Запись вообще существует? (норма для массовой операции)
    if (dbu::scalar(QStringLiteral(
            "SELECT COUNT(*) FROM equipment WHERE id = ?"),
            { equipmentId }).toInt() == 0) {
        result.alreadyGone = true;
        result.ok = true;
        return result;
    }

    // Список: сама запись + все потомки по parent_equipment_id.
    QStringList ids{ equipmentId };
    if (options.deleteChildren) {
        QString idsError;
        ids = descendantIds(equipmentId, &idsError);
        if (!idsError.isEmpty()) {
            // Удалять частично нельзя - иначе периферия останется сиротой.
            result.errors << idsError
                          << QStringLiteral("Операция отменена: не удалось "
                                            "вычислить поддерево периферии.");
            return result;
        }
    }

    // Место родителя для отвязки детей (ребёнок остаётся там,
    // где стоял родитель: периферия ПК без своего места).
    const QVariant parentLocation = dbu::scalar(QStringLiteral(
        "SELECT location_id FROM equipment WHERE id = ?"), { equipmentId });

    if (!connection.transaction()) {
        result.errors << QStringLiteral("Не удалось начать транзакцию: %1")
                                .arg(connection.lastError().text());
        return result;
    }

    bool ok = true;

    // Дети-периферия отвязка ДО удаления записи (REMOVE_TEHN в VB:
    // периферия не удалялась). Если удалить запись раньше, FK
    // ON DELETE SET NULL обнулит PCL раньше нас и наследование места
    // не сработает: ребёнок должен остаться там, где стоял родитель.
    if (!options.deleteChildren) {
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "UPDATE equipment "
            "SET parent_equipment_id = NULL, updated_at = CURRENT_TIMESTAMP, "
            "    location_id = CASE "
            "        WHEN COALESCE(TRIM(location_id), '') = '' THEN ? "
            "        ELSE location_id END "
            "WHERE parent_equipment_id = ?"));
        q.addBindValue(parentLocation);
        q.addBindValue(equipmentId);
        QString err;
        if (!execCount(q, &result.childrenDetached, &err)) {
            result.errors << QStringLiteral("Не удалось отвязать периферию: %1")
                                    .arg(err);
            ok = false;
        }
    }

    if (!ok) {
        connection.rollback();
        return result;
    }

    for (const QString &sid : ids) {
        if (!ok)
            break;
        int sidRows = 0; // удалено/затронуто строк одной записи

        // ---------- 1. Таблицы БЕЗ FK на equipment ----------
        // Вложения (entity-generic, FK нет).
        {
            DbQuery q(connection);
            q.prepare(QStringLiteral(
                "DELETE FROM equipment_attachments "
                "WHERE entity_type = 'equipment' AND entity_id = ?"));
            q.addBindValue(sid);
            QString err;
            if (!execCount(q, &sidRows, &err)) {
                result.errors << QStringLiteral("Не удалось удалить вложения: %1")
                                        .arg(err);
                ok = false;
                break;
            }
        }

        // Гарантии: по записи И по компонентам записи (garant_comp связан
        // с компонентами по Id_Comp -> гарантии компонентов гибнут вместе
        // с ними!). Ремонты: без FK (remonty_plus/remont).
        const QStringList firstWave = {
            // Гарантии записи и её компонентов (до удаления компонентов).
            QStringLiteral("DELETE FROM guarantees WHERE equipment_id = ? "
                           "OR component_id IN (SELECT id FROM equipment_components "
                           "                    WHERE equipment_id = ?) "),
            // Запчасти и события ремонтов (FK только на repairs).
            QStringLiteral("DELETE FROM repair_parts WHERE repair_id IN "
                           "(SELECT id FROM repairs WHERE equipment_id = ?)"),
            QStringLiteral("DELETE FROM repair_events WHERE repair_id IN "
                           "(SELECT id FROM repairs WHERE equipment_id = ?)"),
            QStringLiteral("DELETE FROM repairs WHERE equipment_id = ?"),
            // Планы ППР, напоминания, заметки.
            QStringLiteral("DELETE FROM maintenance_plan WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM reminders WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM notes WHERE equipment_id = ?"),
            // Соответствие legacy-идентификаторов.
            QStringLiteral("DELETE FROM legacy_id_map WHERE new_id = ?"),
        };
        for (const QString &sql : firstWave) {
            DbQuery q(connection);
            q.prepare(sql);
            // Число bind-мест = число '?' в SQL (у guarantees их два).
            const int binds = sql.count(QLatin1Char('?'));
            for (int i = 0; i < binds; ++i)
                q.addBindValue(sid);
            QString err;
            if (!execCount(q, &sidRows, &err)) {
                result.errors << QStringLiteral("Не удалась подчистка %1: %2")
                                     .arg(QString(sql).left(48))
                                     .arg(err);
                ok = false;
                break;
            }
        }
        if (!ok)
            break;

        // ---------- 2. Истории-документы: связь обнуля ----------
        const QStringList nullifyWave = {
            // Строки инвентаризаций: факт сессии остаётся.
            QStringLiteral("UPDATE inventory_lines SET equipment_id = NULL "
                           "WHERE equipment_id = ?"),
            // Кабельный журнал: svt и коммутатор - записи техники;
            // линия (кабель) остаётся без ссылки.
            QStringLiteral("UPDATE cable_journal SET equipment_id = NULL "
                           "WHERE equipment_id = ?"),
            QStringLiteral("UPDATE cable_journal SET commutator_equipment_id = NULL "
                           "WHERE commutator_equipment_id = ?"),
            QStringLiteral("UPDATE cable_journal SET commutator_id = NULL "
                           "WHERE commutator_id = ?"),
        };
        for (const QString &sql : nullifyWave) {
            DbQuery q(connection);
            q.prepare(sql);
            q.addBindValue(sid);
            QString err;
            if (!execCount(q, &sidRows, &err)) {
                result.errors << QStringLiteral("Не удалось обнулить связи: %1 (%2)")
                                     .arg(QString(sql).left(48))
                                     .arg(err);
                ok = false;
                break;
            }
        }
        if (!ok)
            break;

        // ---------- 3. Каскадные таблицы (FK CASCADE) - и явный DELETE ----------
        const QStringList cascadeWave = {
            QStringLiteral("DELETE FROM equipment_components WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM network_interfaces  WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM network_ports       WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM equipment_pci       WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM software_installations WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM equipment_users     WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM maintenance          WHERE equipment_id = ?"),
            QStringLiteral("DELETE FROM movements            WHERE equipment_id = ?"),
        };
        for (const QString &sql : cascadeWave) {
            DbQuery q(connection);
            q.prepare(sql);
            q.addBindValue(sid);
            QString err;
            if (!execCount(q, &sidRows, &err)) {
                result.errors << QStringLiteral("Не удалось удалить связи %1: %2")
                                     .arg(QString(sql).left(48))
                                     .arg(err);
                ok = false;
                break;
            }
        }
        if (!ok)
            break;

        // ---------- 4. Сама запись ----------
        {
            DbQuery q(connection);
            q.prepare(QStringLiteral("DELETE FROM equipment WHERE id = ?"));
            q.addBindValue(sid);
            QString err;
            if (!execCount(q, &sidRows, &err)) {
                result.errors << QStringLiteral("DELETE equipment: %1")
                                        .arg(err);
                ok = false;
                break;
            }
        }
        result.rowsDeleted += sidRows;
        if (sid != equipmentId && sidRows > 0)
            ++result.childrenRemovedCount;
    }

    if (!ok) {
        connection.rollback();
        return result;
    }
    if (!connection.commit()) {
        result.errors << QStringLiteral("COMMIT не удался: %1")
                                .arg(connection.lastError().text());
        connection.rollback();
        return result;
    }

    result.ok = true;
    result.childrenRemoved = options.deleteChildren;

    DatabaseManager &db = DatabaseManager::instance();
    db.logAction(QStringLiteral("remove_tehn"), QStringLiteral("equipment"),
                 equipmentId,
                 QStringLiteral("ПОЛНОЕ УДАЛЕНИЕ (REMOVE_TEHN): строк %1, "
                                "детей удалено %2 / отвязано %3")
                     .arg(result.rowsDeleted)
                     .arg(options.deleteChildren ? result.childrenRemovedCount : 0)
                     .arg(options.deleteChildren ? 0 : result.childrenDetached));
    return result;
}

// =====================================================================
// Массовые операции по месту (mnuDeltoBranch)
// =====================================================================
QStringList equipmentIdsForLocation(const QString &locationId, QString *errorOut)
{
    QStringList ids;
    if (errorOut)
        errorOut->clear();
    if (locationId.trimmed().isEmpty())
        return ids;

    // Поддерево локаций + техника локаций И контейнеров места
    // (периферия без своего места, лежащая в контейнере/у ПК, тоже сюда).
    // Порядок: сначала записи-дети (PCL), затем родители.
    DbQuery q = dbu::select(QStringLiteral(
        "WITH RECURSIVE sub(id) AS ( "
        "  SELECT ? "
        "  UNION ALL "
        "  SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id "
        ") "
        "SELECT DISTINCT e.id FROM equipment e "
        "LEFT JOIN containers c ON c.id = e.container_id "
        "WHERE e.location_id IN (SELECT id FROM sub) "
        "   OR c.location_id IN (SELECT id FROM sub) "
        "ORDER BY COALESCE(TRIM(e.parent_equipment_id), '') = '', e.id"),
        { locationId });

    if (q.lastError().isValid()) {
        if (errorOut)
            *errorOut = q.lastError().text();
        qWarning() << "EquipmentOps::equipmentIdsForLocation:"
                   << q.lastError().text();
        return ids;
    }
    while (q.next())
        ids << q.value(0).toString();
    return ids;
}

// =====================================================================
// Удаление пустой локации (DeleteBranche)
// =====================================================================
LocationContent countLocationContent(const QString &locationId, QString *errorOut)
{
    LocationContent c;
    if (errorOut)
        errorOut->clear();
    if (locationId.trimmed().isEmpty())
        return c;

    // Ровно как PlaceInfoWidget::statsForLocation: техника поддерева
    // находится и в контейнерах места (в т.ч. периферия без места).
    DbQuery q = dbu::select(QStringLiteral(
        "WITH RECURSIVE sub(id) AS ( "
        "    SELECT ? "
        "    UNION ALL "
        "    SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id ) "
        "SELECT  (SELECT COUNT(*) FROM equipment e "
        "         WHERE e.location_id IN (SELECT id FROM sub) "
        "            OR e.container_id IN "
        "               (SELECT id FROM containers WHERE location_id IN (SELECT id FROM sub))), "
        "        (SELECT COUNT(*) FROM containers "
        "         WHERE location_id IN (SELECT id FROM sub)), "
        "        (SELECT COUNT(*) FROM locations "
        "         WHERE parent_id IN (SELECT id FROM sub))"), { locationId });
    if (q.lastError().isValid()) {
        if (errorOut)
            *errorOut = q.lastError().text();
        return c;
    }
    if (q.next()) {
        c.equipment    = q.value(0).toInt();
        c.containers   = q.value(1).toInt();
        c.subLocations = q.value(2).toInt();
    }
    return c;
}

bool deleteEmptyLocation(const QString &locationId, QString *errorOut,
                         int *locationsDeleted)
{
    if (errorOut)
        errorOut->clear();
    if (locationsDeleted)
        *locationsDeleted = 0;
    if (locationId.trimmed().isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("Пустой id места.");
        return false;
    }

    // Поддерево локаций (корень + всё вложенное). Контейнеры локаций
    // удаляются явно (FK CASCADE не полагаемся), локации - от листьев
    // к корню. API гарантирует: вызывающий проверил, что техники нет.
    DbQuery sub(DatabaseManager::instance().database());
    sub.prepare(QStringLiteral(
        "WITH RECURSIVE sub(id, depth) AS ( "
        "  SELECT ?, 0 "
        "  UNION ALL "
        "  SELECT l.id, s.depth + 1 FROM locations l JOIN sub s ON l.parent_id = s.id "
        ") SELECT id, depth FROM sub ORDER BY depth DESC, id"));
    sub.addBindValue(locationId);
    if (!sub.exec()) {
        if (errorOut)
            *errorOut = sub.lastError().text();
        qWarning() << "EquipmentOps::deleteEmptyLocation:" << sub.lastError().text();
        return false;
    }
    QStringList locIds; // самые глубокие первыми
    while (sub.next())
        locIds << sub.value(0).toString();
    if (locIds.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("Место не найдено.");
        return false;
    }

    QSqlDatabase connection = DatabaseManager::instance().database();
    if (!connection.transaction()) {
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось начать транзакцию: %1")
                                       .arg(connection.lastError().text());
        return false;
    }

    bool ok = true;
    // Контейнеры поддерева (до удаления локаций - FK CASCADE не полагаемся).
    {
        QStringList marks;
        for (int i = 0; i < locIds.size(); ++i)
            marks << QStringLiteral("?");
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "DELETE FROM containers WHERE location_id IN (%1)")
            .arg(marks.join(QLatin1String(", "))));
        for (const QString &id : locIds)
            q.addBindValue(id);
        if (!q.exec()) {
            if (errorOut)
                *errorOut = QStringLiteral(
                    "Не удалось удалить контейнеры места: %1")
                    .arg(q.lastError().text());
            ok = false;
        }
    }

    // Локации от листьев к корню.
    if (ok) {
        for (const QString &id : locIds) {
            DbQuery q(connection);
            q.prepare(QStringLiteral("DELETE FROM locations WHERE id = ?"));
            q.addBindValue(id);
            if (!q.exec()) {
                if (errorOut)
                    *errorOut = QStringLiteral("Не удалось удалить место: %1")
                                           .arg(q.lastError().text());
                ok = false;
                break;
            }
            if (locationsDeleted)
                ++*locationsDeleted;
        }
    }

    if (!ok) {
        connection.rollback();
        return false;
    }
    if (!connection.commit()) {
        if (errorOut)
            *errorOut = QStringLiteral("COMMIT не удался: %1")
                                       .arg(connection.lastError().text());
        connection.rollback();
        return false;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("delete_branche"), QStringLiteral("location"), locationId,
        QStringLiteral("Удаление места (DeleteBranche): локаций %1, контейнеров удалено")
            .arg(locIds.size()));
    return true;
}

} // namespace EquipmentOps
