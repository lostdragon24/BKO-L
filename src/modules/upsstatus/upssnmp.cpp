#include "upssnmp.h"

#include "modules/netscan/networkscanner.h"

#include <QHash>
#include <QStringList>

namespace {

// Стандартный UPS MIB (RFC 1628).
const QString kMfrOid = QStringLiteral("1.3.6.1.2.1.33.1.1.1.0");
const QString kModelOid = QStringLiteral("1.3.6.1.2.1.33.1.1.2.0");
const QString kNameOid = QStringLiteral("1.3.6.1.2.1.33.1.1.5.0");

const QString kBatteryStatusOid = QStringLiteral("1.3.6.1.2.1.33.1.2.1.0");
const QString kSecondsOnBatteryOid = QStringLiteral("1.3.6.1.2.1.33.1.2.2.0");
const QString kRuntimeOid = QStringLiteral("1.3.6.1.2.1.33.1.2.3.0");
const QString kChargeOid = QStringLiteral("1.3.6.1.2.1.33.1.2.4.0");
const QString kBatteryVoltageOid = QStringLiteral("1.3.6.1.2.1.33.1.2.5.0");
const QString kBatteryTemperatureOid = QStringLiteral("1.3.6.1.2.1.33.1.2.7.0");

const QString kInputLineBadsOid = QStringLiteral("1.3.6.1.2.1.33.1.3.1.0");
const QString kInputFrequencyOid = QStringLiteral("1.3.6.1.2.1.33.1.3.3.1.2.1");
const QString kInputVoltageOid = QStringLiteral("1.3.6.1.2.1.33.1.3.3.1.3.1");

const QString kOutputSourceOid = QStringLiteral("1.3.6.1.2.1.33.1.4.1.0");
const QString kOutputFrequencyOid = QStringLiteral("1.3.6.1.2.1.33.1.4.2.0");
const QString kOutputVoltageOid = QStringLiteral("1.3.6.1.2.1.33.1.4.4.1.2.1");
const QString kOutputLoadOid = QStringLiteral("1.3.6.1.2.1.33.1.4.4.1.5.1");

const QString kAlarmsOid = QStringLiteral("1.3.6.1.2.1.33.1.6.1.0");

QString textValue(const QHash<QString, QString> &values, const QString &oid)
{
    return values.value(oid).trimmed();
}

bool intValue(const QHash<QString, QString> &values, const QString &oid,
              qint64 *out)
{
    const QString raw = textValue(values, oid);
    if (raw.isEmpty())
        return false;
    bool ok = false;
    const qint64 value = raw.toLongLong(&ok);
    if (ok && out)
        *out = value;
    return ok;
}

bool doubleValue(const QHash<QString, QString> &values, const QString &oid,
                 double *out)
{
    const QString raw = textValue(values, oid);
    if (raw.isEmpty())
        return false;
    bool ok = false;
    const double value = raw.toDouble(&ok);
    if (ok && out)
        *out = value;
    return ok;
}

bool fetchValues(const QString &ip, const QString &community, int timeoutMs,
                 quint16 port, const std::atomic_bool *cancelled,
                 const QStringList &oids, QHash<QString, QString> *values)
{
    values->clear();
    const bool bulkAnswered = NetworkScanner::snmpGet(
        ip, community, oids, timeoutMs, values, port, cancelled);

    // Быстрая проверка для выключенного/недоступного ИБП: не перебираем
    // все OID поштучно, иначе карточка ждёт десятки секунд. Если агент
    // ответил хотя бы на групповой GET - добираем недостающее.
    if (!bulkAnswered || values->isEmpty()) {
        QHash<QString, QString> probe;
        if (!NetworkScanner::snmpGet(ip, community, { kBatteryStatusOid },
                                     timeoutMs, &probe, port, cancelled))
            return false;
        values->insert(probe);
    }

    // Некоторые агенты отвечают только на один varbind в запросе.
    // Недостающие OID добираем поштучно, как в PrinterSnmp.
    for (const QString &oid : oids) {
        if (values->contains(oid) && !values->value(oid).trimmed().isEmpty())
            continue;
        QHash<QString, QString> one;
        if (NetworkScanner::snmpGet(ip, community, { oid }, timeoutMs, &one,
                                    port, cancelled))
            values->insert(one);
    }
    return !values->isEmpty();
}

} // namespace

UpsSnapshot UpsSnmp::poll(const QString &ip, const QString &community,
                          int timeoutMs, quint16 port,
                          const std::atomic_bool *cancelled)
{
    UpsSnapshot result;
    result.target = ip.trimmed();
    if (result.target.isEmpty()) {
        result.error = QStringLiteral("Не задан IP-адрес устройства.");
        return result;
    }
    if (cancelled && cancelled->load()) {
        result.error = QStringLiteral("Опрос отменён.");
        return result;
    }

    const QString comm = community.trimmed().isEmpty()
        ? QStringLiteral("public") : community.trimmed();

    const QStringList oids = {
        kMfrOid, kModelOid, kNameOid,
        kBatteryStatusOid, kSecondsOnBatteryOid, kRuntimeOid, kChargeOid,
        kBatteryVoltageOid, kBatteryTemperatureOid,
        kInputLineBadsOid, kInputFrequencyOid, kInputVoltageOid,
        kOutputSourceOid, kOutputFrequencyOid, kOutputVoltageOid,
        kOutputLoadOid, kAlarmsOid
    };

    QHash<QString, QString> values;
    if (!fetchValues(ip, comm, timeoutMs, port, cancelled, oids, &values)
        || (cancelled && cancelled->load())) {
        result.error = cancelled && cancelled->load()
            ? QStringLiteral("Опрос отменён.")
            : QStringLiteral(
                  "SNMP не отвечает (проверьте IP, community и доступность).");
        return result;
    }

    // Ключевые OID UPS MIB. Если устройство ответило только на
    // идентификацию, диагностика не имеет смысла - сообщаем об этом.
    const QStringList coreOids = {
        kBatteryStatusOid, kRuntimeOid, kChargeOid, kInputVoltageOid,
        kOutputSourceOid
    };
    bool coreAnswered = false;
    for (const QString &oid : coreOids) {
        if (!textValue(values, oid).isEmpty()) {
            coreAnswered = true;
            break;
        }
    }
    if (!coreAnswered) {
        result.error = QStringLiteral(
            "Устройство отвечает по SNMP, но стандартный UPS MIB (RFC 1628) "
            "не найден. Проверьте поддержку MIB или community.");
        return result;
    }

    result.manufacturer = textValue(values, kMfrOid);
    result.model = textValue(values, kModelOid);
    result.name = textValue(values, kNameOid);

    qint64 number = 0;

    if (intValue(values, kBatteryStatusOid, &number))
        result.batteryStatus = static_cast<int>(number);
    if (intValue(values, kSecondsOnBatteryOid, &number) && number >= 0)
        result.secondsOnBattery = static_cast<int>(number);
    if (intValue(values, kRuntimeOid, &number) && number >= 0)
        result.runtimeMinutes = static_cast<int>(number);
    if (intValue(values, kChargeOid, &number) && number >= 0)
        result.chargePercent = static_cast<int>(qBound<qint64>(0LL, number, 100LL));

    double real = 0.0;
    if (doubleValue(values, kBatteryVoltageOid, &real) && real >= 0.0)
        result.batteryVoltage = real / 10.0;
    if (doubleValue(values, kBatteryTemperatureOid, &real))
        result.batteryTemperature = real;

    if (intValue(values, kInputLineBadsOid, &number) && number >= 0)
        result.inputLineBads = static_cast<int>(number);
    if (doubleValue(values, kInputFrequencyOid, &real) && real >= 0.0)
        result.inputFrequency = real / 10.0;
    if (doubleValue(values, kInputVoltageOid, &real) && real >= 0.0)
        result.inputVoltage = real;

    if (intValue(values, kOutputSourceOid, &number))
        result.outputSource = static_cast<int>(number);
    if (doubleValue(values, kOutputFrequencyOid, &real) && real >= 0.0)
        result.outputFrequency = real / 10.0;
    if (doubleValue(values, kOutputVoltageOid, &real) && real >= 0.0)
        result.outputVoltage = real;
    if (intValue(values, kOutputLoadOid, &number) && number >= 0)
        result.outputLoadPercent = static_cast<int>(number);
    if (intValue(values, kAlarmsOid, &number) && number >= 0)
        result.alarms = static_cast<int>(number);

    switch (result.outputSource) {
    case 3: // normal
    case 4: // bypass
    case 6: // booster
    case 7: // reducer
        result.inputPresent = 1;
        break;
    case 2: // none
    case 5: // battery
        result.inputPresent = 0;
        break;
    default:
        if (result.inputVoltage > 0.0)
            result.inputPresent = 1;
        break;
    }

    result.ok = true;
    return result;
}

UpsSnapshot UpsSnmp::poll(const QStringList &ips, const QString &community,
                          int timeoutMs, quint16 port,
                          const std::atomic_bool *cancelled)
{
    QStringList targets;
    for (const QString &raw : ips) {
        const QString ip = raw.trimmed();
        if (!ip.isEmpty() && !targets.contains(ip))
            targets << ip;
    }

    UpsSnapshot last;
    if (targets.isEmpty()) {
        last.error = QStringLiteral("Не задан IP-адрес устройства.");
        return last;
    }

    QStringList details;
    for (const QString &target : targets) {
        if (cancelled && cancelled->load()) {
            last.error = QStringLiteral("Опрос отменён.");
            return last;
        }
        UpsSnapshot one = poll(target, community, timeoutMs, port, cancelled);
        one.target = target;
        if (one.ok)
            return one;
        last = one;
        details << QStringLiteral("%1 — %2").arg(
            target, one.error.isEmpty()
                        ? QStringLiteral("нет ответа") : one.error);
    }

    last.target = targets.last();
    last.error = QStringLiteral(
        "SNMP не отвечает ни по одному адресу (%1).\n%2")
        .arg(targets.join(QStringLiteral(", ")),
             details.join(QLatin1Char('\n')));
    return last;
}

QString UpsSnmp::batteryStatusText(int status)
{
    switch (status) {
    case 1: return QStringLiteral("Неизвестно");
    case 2: return QStringLiteral("Норма");
    case 3: return QStringLiteral("Низкий заряд");
    case 4: return QStringLiteral("Разряжена");
    default: return QStringLiteral("Нет данных");
    }
}

QString UpsSnmp::sourceText(int source)
{
    switch (source) {
    case 1: return QStringLiteral("Другое");
    case 2: return QStringLiteral("Нет питания");
    case 3: return QStringLiteral("Сеть");
    case 4: return QStringLiteral("Байпас");
    case 5: return QStringLiteral("Батарея");
    case 6: return QStringLiteral("Повышение");
    case 7: return QStringLiteral("Понижение");
    default: return QStringLiteral("Нет данных");
    }
}

QString UpsSnmp::presenceText(int present)
{
    if (present == 1)
        return QStringLiteral("Есть");
    if (present == 0)
        return QStringLiteral("Нет");
    return QStringLiteral("Нет данных");
}
