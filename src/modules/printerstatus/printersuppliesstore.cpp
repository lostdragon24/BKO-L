#include "printersuppliesstore.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include "database/dbquery.h"

namespace {

void setError(QString *target, const QString &text)
{
    if (target)
        *target = text;
}

} // namespace

QVector<PrinterSupply> PrinterSuppliesStore::load(const QString &equipmentId,
                                                   PrinterSupplyState *state)
{
    QVector<PrinterSupply> result;
    if (state)
        *state = PrinterSupplyState();
    if (equipmentId.isEmpty())
        return result;

    if (state) {
        DbQuery e = dbu::select(QStringLiteral(
            "SELECT COALESCE(snmp_last_poll, ''), "
            "       COALESCE(snmp_last_success, ''), "
            "       COALESCE(snmp_last_error, '') "
            "FROM equipment WHERE id = ?"), { equipmentId });
        if (e.next()) {
            state->lastPoll = e.value(0).toString();
            state->lastSuccess = e.value(1).toString();
            state->lastError = e.value(2).toString();
        }
    }

    DbQuery q = dbu::select(QStringLiteral(
        "SELECT index_suffix, marker_index, colorant_index, supply_class, "
        "       supply_type, description, unit, max_capacity, level, percent, "
        "       status, last_polled_at "
        "FROM printer_supplies WHERE equipment_id = ? "
        "ORDER BY marker_index, index_suffix"), { equipmentId });
    while (q.next()) {
        PrinterSupply s;
        s.indexSuffix = q.value(0).toString();
        s.markerIndex = q.value(1).toLongLong();
        s.colorantIndex = q.value(2).toLongLong();
        s.supplyClass = q.value(3).toLongLong();
        s.supplyType = q.value(4).toLongLong();
        s.description = q.value(5).toString();
        s.unit = q.value(6).toLongLong();
        s.maxCapacity = q.value(7).toLongLong();
        s.level = q.value(8).toLongLong();
        s.percent = q.value(9).isNull() ? -1.0 : q.value(9).toDouble();
        s.status = q.value(10).toString();
        result.append(s);
    }
    return result;
}

bool PrinterSuppliesStore::saveSuccess(const QString &equipmentId,
                                       const PrinterPollResult &result,
                                       QString *error)
{
    if (equipmentId.isEmpty()) {
        setError(error, QStringLiteral("Не выбрано оборудование."));
        return false;
    }
    if (!result.ok) {
        setError(error, result.error.isEmpty()
                            ? QStringLiteral("Опрос SNMP завершился ошибкой.")
                            : result.error);
        return false;
    }

    QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.transaction()) {
        setError(error, db.lastError().text());
        return false;
    }

    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);

    auto fail = [&](const QString &text) {
        db.rollback();
        setError(error, text);
        return false;
    };

    DbQuery del(db);
    del.prepare(QStringLiteral("DELETE FROM printer_supplies WHERE equipment_id = ?"));
    del.addBindValue(equipmentId);
    if (!del.exec())
        return fail(del.lastError().text());

    DbQuery upd(db);
    upd.prepare(QStringLiteral(
        "UPDATE equipment SET snmp_last_poll = ?, snmp_last_success = ?, "
        "       snmp_last_error = NULL, "
        "       page_counter = CASE WHEN ? >= 0 THEN ? ELSE page_counter END "
        "WHERE id = ?"));
    upd.addBindValue(now);
    upd.addBindValue(now);
    upd.addBindValue(result.pageCounter);
    upd.addBindValue(result.pageCounter);
    upd.addBindValue(equipmentId);
    if (!upd.exec())
        return fail(upd.lastError().text());

    for (const PrinterSupply &s : result.supplies) {
        DbQuery ins(db);
        ins.prepare(QStringLiteral(
            "INSERT INTO printer_supplies("
            "  id, equipment_id, index_suffix, marker_index, colorant_index, "
            "  supply_class, supply_type, description, unit, max_capacity, "
            "  level, percent, status, last_polled_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
        ins.addBindValue(dbu::uuid());
        ins.addBindValue(equipmentId);
        ins.addBindValue(s.indexSuffix);
        ins.addBindValue(s.markerIndex);
        ins.addBindValue(s.colorantIndex);
        ins.addBindValue(s.supplyClass);
        ins.addBindValue(s.supplyType);
        ins.addBindValue(s.description);
        ins.addBindValue(s.unit);
        ins.addBindValue(s.maxCapacity);
        ins.addBindValue(s.level);
        ins.addBindValue(s.percent < 0.0 ? QVariant() : QVariant(s.percent));
        ins.addBindValue(s.status);
        ins.addBindValue(now);
        if (!ins.exec())
            return fail(ins.lastError().text());
    }

    if (!db.commit()) {
        const QString text = db.lastError().text();
        db.rollback();
        setError(error, text);
        return false;
    }
    return true;
}

bool PrinterSuppliesStore::saveError(const QString &equipmentId,
                                     const QString &errorText, QString *error)
{
    if (equipmentId.isEmpty()) {
        setError(error, QStringLiteral("Не выбрано оборудование."));
        return false;
    }

    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    const bool ok = dbu::execute(QStringLiteral(
        "UPDATE equipment SET snmp_last_poll = ?, snmp_last_error = ? "
        "WHERE id = ?"), { now, errorText, equipmentId });
    if (!ok)
        setError(error, QStringLiteral("Не удалось сохранить ошибку SNMP."));
    return ok;
}
