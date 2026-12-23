#include "printeroidstore.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QSet>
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

QVector<PrinterOidRule> PrinterOidStore::load(const QString &equipmentId)
{
    QVector<PrinterOidRule> result;
    if (equipmentId.isEmpty())
        return result;

    DbQuery q = dbu::select(QStringLiteral(
        "SELECT label, oid, role, supply_type, supply_class, unit, "
        "       COALESCE(max_oid, ''), invert, enabled, sort_order "
        "FROM printer_oid_rules WHERE equipment_id = ? "
        "ORDER BY sort_order, id"), { equipmentId });
    while (q.next()) {
        PrinterOidRule rule;
        rule.label = q.value(0).toString();
        rule.oid = q.value(1).toString();
        rule.role = q.value(2).toString();
        rule.supplyType = q.value(3).toInt();
        rule.supplyClass = q.value(4).toInt();
        rule.unit = q.value(5).toString();
        rule.maxOid = q.value(6).toString();
        rule.invert = q.value(7).toInt() != 0;
        rule.enabled = q.value(8).toInt() != 0;
        rule.sortOrder = q.value(9).toInt();
        result.append(rule);
    }
    return result;
}

bool PrinterOidStore::save(const QString &equipmentId,
                           const QVector<PrinterOidRule> &rules,
                           QString *error)
{
    if (equipmentId.isEmpty()) {
        setError(error, QStringLiteral("Не выбрано оборудование."));
        return false;
    }

    QVector<PrinterOidRule> normalized;
    normalized.reserve(rules.size());
    QSet<QString> seenOids;
    bool hasPageCounter = false;

    for (int i = 0; i < rules.size(); ++i) {
        PrinterOidRule rule = rules.at(i);
        rule.label = rule.label.trimmed();
        rule.role = rule.role == QLatin1String("page_counter")
            ? QStringLiteral("page_counter")
            : QStringLiteral("supply");
        rule.unit = rule.unit == QLatin1String("absolute")
            ? QStringLiteral("absolute")
            : QStringLiteral("percent");
        rule.oid = PrinterSnmp::normalizeOid(rule.oid);
        if (rule.oid.isEmpty()) {
            setError(error, QStringLiteral(
                "Строка %1: укажите числовой OID (например, "
                "1.3.6.1.4.1.11.2.3.9.1.1.2.1.1).").arg(i + 1));
            return false;
        }
        if (seenOids.contains(rule.oid)) {
            setError(error, QStringLiteral(
                "OID %1 указан дважды - каждому правилу нужен свой OID.")
                .arg(rule.oid));
            return false;
        }
        seenOids.insert(rule.oid);

        if (rule.role == QLatin1String("page_counter")) {
            if (hasPageCounter) {
                setError(error, QStringLiteral(
                    "Счётчик страниц можно задать только одним правилом."));
                return false;
            }
            hasPageCounter = true;
            rule.maxOid.clear();
            rule.unit = QStringLiteral("percent");
            rule.invert = false;
        } else if (rule.unit == QLatin1String("absolute")
                   && !rule.maxOid.trimmed().isEmpty()) {
            rule.maxOid = PrinterSnmp::normalizeOid(rule.maxOid);
            if (rule.maxOid.isEmpty()) {
                setError(error, QStringLiteral(
                    "Строка %1: OID максимума имеет неверный формат.")
                    .arg(i + 1));
                return false;
            }
        } else {
            rule.maxOid.clear();
        }

        if (rule.label.isEmpty()) {
            rule.label = rule.role == QLatin1String("page_counter")
                ? QStringLiteral("Счётчик страниц")
                : QStringLiteral("Расходник %1").arg(i + 1);
        }
        rule.sortOrder = i;
        normalized.append(rule);
    }

    QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.transaction()) {
        setError(error, db.lastError().text());
        return false;
    }

    auto fail = [&](const QString &text) {
        db.rollback();
        setError(error, text);
        return false;
    };

    DbQuery del(db);
    del.prepare(QStringLiteral(
        "DELETE FROM printer_oid_rules WHERE equipment_id = ?"));
    del.addBindValue(equipmentId);
    if (!del.exec())
        return fail(del.lastError().text());

    for (const PrinterOidRule &rule : normalized) {
        DbQuery ins(db);
        ins.prepare(QStringLiteral(
            "INSERT INTO printer_oid_rules("
            "  id, equipment_id, sort_order, role, label, oid, supply_type, "
            "  supply_class, unit, max_oid, invert, enabled, "
            "  created_at, updated_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
            "       CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)"));
        ins.addBindValue(dbu::uuid());
        ins.addBindValue(equipmentId);
        ins.addBindValue(rule.sortOrder);
        ins.addBindValue(rule.role);
        ins.addBindValue(rule.label);
        ins.addBindValue(rule.oid);
        ins.addBindValue(rule.supplyType);
        ins.addBindValue(rule.supplyClass);
        ins.addBindValue(rule.unit);
        ins.addBindValue(rule.maxOid.isEmpty() ? QVariant()
                                              : QVariant(rule.maxOid));
        ins.addBindValue(rule.invert ? 1 : 0);
        ins.addBindValue(rule.enabled ? 1 : 0);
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
