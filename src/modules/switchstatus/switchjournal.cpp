#include "switchjournal.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>
#include "database/dbquery.h"

namespace {

QSet<QString> existingJournalPorts(const QString &switchId)
{
    QSet<QString> ports;
    if (switchId.isEmpty())
        return ports;

    DbQuery q = dbu::select(
        QStringLiteral("SELECT COALESCE(commutator_port, '') "
                       "FROM cable_journal "
                       "WHERE commutator_equipment_id = ? OR commutator_id = ?"),
        {switchId, switchId});
    while (q.next()) {
        const QString key = SwitchJournal::normalizePort(q.value(0).toString());
        if (!key.isEmpty())
            ports.insert(key);
    }
    return ports;
}

QString journalNote(const SwitchPortInfo &port, bool linked, bool multiDevice)
{
    QStringList parts;
    parts << QStringLiteral("SNMP: линия создана автоматически");

    if (multiDevice) {
        parts << QStringLiteral("на порту несколько СВТ: %1; СВТ не указан")
                     .arg(port.matchedDevices.join(QStringLiteral(", ")));
    } else if (linked) {
        if (!port.macs.isEmpty())
            parts << QStringLiteral("MAC: %1")
                         .arg(port.macs.join(QStringLiteral(", ")));
    } else if (!port.macs.isEmpty()) {
        parts << QStringLiteral("MAC: %1; СВТ не найден в БД")
                     .arg(port.macs.join(QStringLiteral(", ")));
    } else {
        parts << QStringLiteral("MAC не найден; СВТ не указан");
    }

    return parts.join(QStringLiteral("; "));
}

QString switchLabel(const QString &switchId)
{
    const QString label = dbu::scalar(
        QStringLiteral("SELECT COALESCE(NULLIF(TRIM(alias), ''), "
                       "NULLIF(TRIM(network_name), ''), "
                       "NULLIF(TRIM(inventory_number), ''), '') "
                       "FROM equipment WHERE id = ?"),
        {switchId}).toString().simplified();
    if (!label.isEmpty())
        return label;
    return switchId.left(8);
}

QString uniqueLineId(const QString &base, QSet<QString> *used)
{
    QString candidate = base;
    int suffix = 2;
    while (used->contains(candidate)) {
        candidate = QStringLiteral("%1 #%2").arg(base).arg(suffix);
        ++suffix;
    }
    used->insert(candidate);
    return candidate;
}

} // namespace

QString SwitchJournal::normalizePort(const QString &port)
{
    QString key;
    key.reserve(port.size());
    for (const QChar c : port) {
        if (!c.isSpace())
            key += c.toCaseFolded();
    }

    // ifName на Cisco - Gi0/1, в журнале могли ввести полное
    // GigabitEthernet0/1. Сводим оба варианта к одному ключу.
    static const struct {
        const char *longName;
        const char *shortName;
    } prefixes[] = {
        {"hundredgigabitethernet", "hu"},
        {"fortygigabitethernet", "fo"},
        {"tengigabitethernet", "te"},
        {"gigabitethernet", "gi"},
        {"fastethernet", "fa"},
        {"ethernet", "et"},
        {"eth", "et"},
    };
    for (const auto &prefix : prefixes) {
        const QString longName = QString::fromLatin1(prefix.longName);
        if (key.startsWith(longName)) {
            key.replace(0, longName.size(),
                        QString::fromLatin1(prefix.shortName));
            break;
        }
    }
    return key;
}

SwitchJournalPlan SwitchJournal::buildPlan(const QString &switchId,
                                           const QVector<SwitchPortInfo> &ports)
{
    SwitchJournalPlan plan;
    plan.switchId = switchId;
    if (switchId.isEmpty()) {
        plan.error = QStringLiteral("Не выбран коммутатор для кабельного журнала.");
        return plan;
    }

    QSet<QString> existing = existingJournalPorts(switchId);

    for (const SwitchPortInfo &port : ports) {
        switch (port.state) {
        case SwitchPortInfo::Up:
            ++plan.upPorts;
            break;
        case SwitchPortInfo::Down:
            ++plan.downPorts;
            continue;
        case SwitchPortInfo::Blocked:
            ++plan.blockedPorts;
            continue;
        default:
            ++plan.unknownPorts;
            continue;
        }

        const QString portName = port.name.trimmed();
        const QString key = normalizePort(portName);
        if (key.isEmpty())
            continue;
        if (existing.contains(key)) {
            ++plan.existingPorts;
            continue;
        }

        SwitchJournalEntry entry;
        entry.commutatorPort = portName;
        entry.mac = !port.displayMac.isEmpty()
            ? port.displayMac
            : (port.macs.isEmpty() ? QString() : port.macs.first());

        const bool multiDevice = port.matchedDeviceCount > 1;
        if (multiDevice)
            ++plan.multiDevicePorts;

        if (!multiDevice && port.matchedDeviceCount == 1
            && !port.deviceId.isEmpty()) {
            entry.equipmentId = port.deviceId;
            // Порт СВТ берём только из реального MAC-совпадения:
            // network_interfaces.name или network_ports.port. Если
            // MAC найден лишь в карточке техники, порт остаётся пустым.
            entry.equipmentPort = port.deviceInterface.trimmed();
            ++plan.matchedEntries;
        } else {
            ++plan.emptyEntries;
        }

        entry.note = journalNote(port, !entry.equipmentId.isEmpty(),
                                 multiDevice);
        plan.entries.append(entry);
        // Защита от двух одинаковых портов в одном ответе SNMP.
        existing.insert(key);
    }

    return plan;
}

SwitchJournalSaveResult SwitchJournal::savePlan(const QString &switchId,
                                                const SwitchJournalPlan &plan)
{
    SwitchJournalSaveResult result;
    if (switchId.isEmpty()) {
        result.error = QStringLiteral("Не выбран коммутатор для кабельного журнала.");
        return result;
    }
    if (!plan.switchId.isEmpty() && plan.switchId != switchId) {
        result.error = QStringLiteral("План линий относится к другому коммутатору.");
        return result;
    }
    if (!plan.error.isEmpty()) {
        result.error = plan.error;
        return result;
    }
    if (plan.entries.isEmpty()) {
        result.ok = true;
        return result;
    }

    const QString label = switchLabel(switchId);
    QSet<QString> existing = existingJournalPorts(switchId);

    QSet<QString> usedLineIds;
    DbQuery lineIds = dbu::select(QStringLiteral(
        "SELECT line_id FROM cable_journal "
        "WHERE COALESCE(TRIM(line_id), '') <> ''"));
    while (lineIds.next())
        usedLineIds.insert(lineIds.value(0).toString());

    QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.transaction()) {
        result.error = QStringLiteral("Не удалось начать транзакцию кабельного журнала.");
        return result;
    }

    for (const SwitchJournalEntry &entry : plan.entries) {
        const QString key = normalizePort(entry.commutatorPort);
        if (key.isEmpty() || existing.contains(key)) {
            ++result.skipped;
            continue;
        }

        const QString lineId = uniqueLineId(
            QStringLiteral("SNMP-%1-%2").arg(label, entry.commutatorPort),
            &usedLineIds);
        const QVariant equipmentId = entry.equipmentId.isEmpty()
            ? QVariant() : QVariant(entry.equipmentId);
        const QVariant equipmentPort = entry.equipmentPort.isEmpty()
            ? QVariant() : QVariant(entry.equipmentPort);

        const bool ok = dbu::execute(
            QStringLiteral(
                "INSERT INTO cable_journal("
                "id, line_id, equipment_id, port, commutator_id, "
                "commutator_port, is_active, notes, created_at, updated_at) "
                "VALUES(?, ?, ?, ?, ?, ?, 1, ?, CURRENT_TIMESTAMP, "
                "CURRENT_TIMESTAMP)"),
            {dbu::uuid(), lineId, equipmentId, equipmentPort, switchId,
             entry.commutatorPort, entry.note});
        if (!ok) {
            db.rollback();
            result.error = QStringLiteral(
                "Не удалось сохранить линию %1 в кабельный журнал.")
                .arg(entry.commutatorPort);
            return result;
        }

        existing.insert(key);
        ++result.inserted;
    }

    if (!db.commit()) {
        db.rollback();
        result.error = QStringLiteral(
            "Не удалось зафиксировать изменения кабельного журнала.");
        return result;
    }

    if (result.inserted > 0) {
        DatabaseManager::instance().logAction(
            QStringLiteral("create"), QStringLiteral("cable_line"), switchId,
            QStringLiteral("SNMP: добавлено линий %1").arg(result.inserted));
    }

    result.ok = true;
    return result;
}
