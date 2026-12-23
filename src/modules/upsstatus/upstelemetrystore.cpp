#include "upstelemetrystore.h"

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

QVariant nullableInt(int value)
{
    return value < 0 ? QVariant() : QVariant(value);
}

QVariant nullableReal(double value)
{
    return value < 0.0 ? QVariant() : QVariant(value);
}

} // namespace

UpsSnapshot UpsTelemetryStore::load(const QString &equipmentId,
                                    UpsTelemetryState *state)
{
    UpsSnapshot result;
    if (state)
        *state = UpsTelemetryState();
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
        "SELECT COALESCE(manufacturer, ''), COALESCE(model, ''), "
        "       COALESCE(name, ''), battery_status, charge_percent, "
        "       runtime_minutes, seconds_on_battery, battery_voltage, "
        "       battery_temperature, input_line_bads, input_voltage, "
        "       input_frequency, input_present, output_source, "
        "       output_voltage, output_frequency, output_load_percent, alarms "
        "FROM ups_status WHERE equipment_id = ?"), { equipmentId });
    if (!q.next())
        return result;

    result.manufacturer = q.value(0).toString();
    result.model = q.value(1).toString();
    result.name = q.value(2).toString();
    result.batteryStatus = q.value(3).isNull() ? 0 : q.value(3).toInt();
    result.chargePercent = q.value(4).isNull() ? -1 : q.value(4).toInt();
    result.runtimeMinutes = q.value(5).isNull() ? -1 : q.value(5).toInt();
    result.secondsOnBattery = q.value(6).isNull() ? -1 : q.value(6).toInt();
    result.batteryVoltage = q.value(7).isNull() ? -1.0 : q.value(7).toDouble();
    result.batteryTemperature = q.value(8).isNull() ? -1.0 : q.value(8).toDouble();
    result.inputLineBads = q.value(9).isNull() ? -1 : q.value(9).toInt();
    result.inputVoltage = q.value(10).isNull() ? -1.0 : q.value(10).toDouble();
    result.inputFrequency = q.value(11).isNull() ? -1.0 : q.value(11).toDouble();
    result.inputPresent = q.value(12).isNull() ? -1 : q.value(12).toInt();
    result.outputSource = q.value(13).isNull() ? 0 : q.value(13).toInt();
    result.outputVoltage = q.value(14).isNull() ? -1.0 : q.value(14).toDouble();
    result.outputFrequency = q.value(15).isNull() ? -1.0 : q.value(15).toDouble();
    result.outputLoadPercent = q.value(16).isNull() ? -1 : q.value(16).toInt();
    result.alarms = q.value(17).isNull() ? -1 : q.value(17).toInt();
    result.ok = true;
    return result;
}

bool UpsTelemetryStore::saveSuccess(const QString &equipmentId,
                                    const UpsSnapshot &snapshot,
                                    QString *error)
{
    if (equipmentId.isEmpty()) {
        setError(error, QStringLiteral("Не выбрано оборудование."));
        return false;
    }
    if (!snapshot.ok) {
        setError(error, snapshot.error.isEmpty()
                            ? QStringLiteral("Опрос SNMP завершился ошибкой.")
                            : snapshot.error);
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
    del.prepare(QStringLiteral("DELETE FROM ups_status WHERE equipment_id = ?"));
    del.addBindValue(equipmentId);
    if (!del.exec())
        return fail(del.lastError().text());

    DbQuery ins(db);
    ins.prepare(QStringLiteral(
        "INSERT INTO ups_status("
        "  equipment_id, manufacturer, model, name, battery_status, "
        "  charge_percent, runtime_minutes, seconds_on_battery, "
        "  battery_voltage, battery_temperature, input_line_bads, "
        "  input_voltage, input_frequency, input_present, output_source, "
        "  output_voltage, output_frequency, output_load_percent, alarms, "
        "  last_polled_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    ins.addBindValue(equipmentId);
    ins.addBindValue(snapshot.manufacturer.isEmpty()
                         ? QVariant() : QVariant(snapshot.manufacturer));
    ins.addBindValue(snapshot.model.isEmpty() ? QVariant() : QVariant(snapshot.model));
    ins.addBindValue(snapshot.name.isEmpty() ? QVariant() : QVariant(snapshot.name));
    ins.addBindValue(nullableInt(snapshot.batteryStatus));
    ins.addBindValue(nullableInt(snapshot.chargePercent));
    ins.addBindValue(nullableInt(snapshot.runtimeMinutes));
    ins.addBindValue(nullableInt(snapshot.secondsOnBattery));
    ins.addBindValue(nullableReal(snapshot.batteryVoltage));
    ins.addBindValue(nullableReal(snapshot.batteryTemperature));
    ins.addBindValue(nullableInt(snapshot.inputLineBads));
    ins.addBindValue(nullableReal(snapshot.inputVoltage));
    ins.addBindValue(nullableReal(snapshot.inputFrequency));
    ins.addBindValue(nullableInt(snapshot.inputPresent));
    ins.addBindValue(nullableInt(snapshot.outputSource));
    ins.addBindValue(nullableReal(snapshot.outputVoltage));
    ins.addBindValue(nullableReal(snapshot.outputFrequency));
    ins.addBindValue(nullableInt(snapshot.outputLoadPercent));
    ins.addBindValue(nullableInt(snapshot.alarms));
    ins.addBindValue(now);
    if (!ins.exec())
        return fail(ins.lastError().text());

    DbQuery upd(db);
    upd.prepare(QStringLiteral(
        "UPDATE equipment SET snmp_last_poll = ?, snmp_last_success = ?, "
        "       snmp_last_error = NULL WHERE id = ?"));
    upd.addBindValue(now);
    upd.addBindValue(now);
    upd.addBindValue(equipmentId);
    if (!upd.exec())
        return fail(upd.lastError().text());

    if (!db.commit()) {
        const QString text = db.lastError().text();
        db.rollback();
        setError(error, text);
        return false;
    }
    return true;
}

bool UpsTelemetryStore::saveError(const QString &equipmentId,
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
