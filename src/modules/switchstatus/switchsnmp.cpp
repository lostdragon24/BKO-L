#include "switchsnmp.h"

#include "database/db_utils.h"
#include "modules/netscan/networkscanner.h"

#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSqlQuery>
#include <QVariant>
#include "database/dbquery.h"

namespace {

// IF-MIB
const QString kSysDescrOid = QStringLiteral("1.3.6.1.2.1.1.1.0");
const QString kSysNameOid = QStringLiteral("1.3.6.1.2.1.1.5.0");
const QString kIfDescrRoot = QStringLiteral("1.3.6.1.2.1.2.2.1.2");
const QString kIfTypeRoot = QStringLiteral("1.3.6.1.2.1.2.2.1.3");
const QString kIfPhysAddressRoot = QStringLiteral("1.3.6.1.2.1.2.2.1.6");
const QString kIfAdminStatusRoot = QStringLiteral("1.3.6.1.2.1.2.2.1.7");
const QString kIfOperStatusRoot = QStringLiteral("1.3.6.1.2.1.2.2.1.8");
const QString kIfNameRoot = QStringLiteral("1.3.6.1.2.1.31.1.1.1.1");
const QString kIfHighSpeedRoot = QStringLiteral("1.3.6.1.2.1.31.1.1.1.15");
const QString kIfAliasRoot = QStringLiteral("1.3.6.1.2.1.31.1.1.1.18");

// BRIDGE-MIB / Q-BRIDGE-MIB
const QString kBasePortIfIndexRoot = QStringLiteral("1.3.6.1.2.1.17.1.4.1.2");
const QString kStpPortStateRoot = QStringLiteral("1.3.6.1.2.1.17.2.15.1.3");
const QString kQbridgeFdbAddressRoot = QStringLiteral("1.3.6.1.2.1.17.7.1.2.2.1.1");
const QString kQbridgeFdbPortRoot = QStringLiteral("1.3.6.1.2.1.17.7.1.2.2.1.2");
const QString kQbridgeFdbStatusRoot = QStringLiteral("1.3.6.1.2.1.17.7.1.2.2.1.3");
const QString kBridgeFdbAddressRoot = QStringLiteral("1.3.6.1.2.1.17.4.3.1.1");
const QString kBridgeFdbPortRoot = QStringLiteral("1.3.6.1.2.1.17.4.3.1.2");
const QString kBridgeFdbStatusRoot = QStringLiteral("1.3.6.1.2.1.17.4.3.1.3");

constexpr int kIfRows = 2048;
constexpr int kFdbRows = 4096;

QString oidSuffix(const QString &root, const QString &oid)
{
    if (!oid.startsWith(root + QLatin1Char('.')))
        return QString();
    return oid.mid(root.size() + 1);
}

int suffixIndex(const QString &root, const QString &oid)
{
    bool ok = false;
    const int index = oidSuffix(root, oid).toInt(&ok);
    return ok ? index : -1;
}

QHash<int, QString> textByIndex(const QHash<QString, QString> &values,
                                const QString &root)
{
    QHash<int, QString> out;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const int index = suffixIndex(root, it.key());
        if (index >= 0)
            out.insert(index, it.value());
    }
    return out;
}

QHash<int, QByteArray> rawByIndex(
    const QHash<QString, NetworkScanner::SnmpRawValue> &values,
    const QString &root)
{
    QHash<int, QByteArray> out;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const int index = suffixIndex(root, it.key());
        if (index >= 0)
            out.insert(index, it.value().value);
    }
    return out;
}

QString macFromBytes(const QByteArray &value)
{
    if (value.size() != 6)
        return QString();
    QString mac;
    mac.reserve(17);
    for (int i = 0; i < 6; ++i) {
        if (i > 0)
            mac += QLatin1Char(':');
        mac += QStringLiteral("%1").arg(
            static_cast<quint8>(value.at(i)), 2, 16, QLatin1Char('0')).toUpper();
    }
    return mac;
}

QString macFromOidSuffix(const QString &suffix)
{
    const QStringList parts = suffix.split(QLatin1Char('.'));
    if (parts.size() < 6)
        return QString();
    QByteArray bytes;
    bytes.reserve(6);
    for (int i = parts.size() - 6; i < parts.size(); ++i) {
        bool ok = false;
        const int v = parts.at(i).toInt(&ok);
        if (!ok || v < 0 || v > 255)
            return QString();
        bytes.append(static_cast<char>(v));
    }
    return macFromBytes(bytes);
}

bool looksPhysicalPort(const QString &name)
{
    const QString n = name.trimmed();
    if (n.isEmpty())
        return false;
    const QString lower = n.toLower();
    if (lower.contains(QStringLiteral("vlan"))
        || lower.contains(QStringLiteral("loopback"))
        || lower.contains(QStringLiteral("null"))
        || lower.contains(QStringLiteral("tunnel"))
        || lower.contains(QStringLiteral("vti"))
        || lower.contains(QStringLiteral("dialer"))
        || lower.contains(QStringLiteral("port-channel"))
        || lower.contains(QStringLiteral("bundle"))
        || lower.contains(QStringLiteral("lag")))
        return false;

    static const QRegularExpression re(QStringLiteral(
        "^(\\d+|eth|et|gi|fa|te|fo|ge|xe|ae|be|hu|sfp|port|mgmt|"
        "GigabitEthernet|FastEthernet|Ethernet|TenGigabitEthernet|"
        "FortyGigabitEthernet|HundredGigabitEthernet)"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(n).hasMatch();
}

QString deviceTitleExpr()
{
    return QStringLiteral(
        "COALESCE(NULLIF(TRIM(e.alias), ''), "
        "NULLIF(TRIM(e.network_name), ''), "
        "NULLIF(TRIM(COALESCE(e.inventory_number, '') || ' ' "
        "|| COALESCE(e.model, '')), ''), "
        "NULLIF(TRIM(e.model), ''), e.id)");
}

} // namespace

QString SwitchSnmp::normalizeMac(const QString &mac)
{
    QString hex;
    hex.reserve(12);
    for (const QChar c : mac) {
        if (c.isDigit() || (c.toUpper() >= QLatin1Char('A')
                            && c.toUpper() <= QLatin1Char('F')))
            hex += c.toUpper();
    }
    return hex.size() == 12 ? hex : QString();
}

QString SwitchSnmp::formatMac(const QString &mac)
{
    const QString normalized = normalizeMac(mac);
    if (normalized.isEmpty())
        return mac.trimmed().toUpper();
    QString out;
    out.reserve(17);
    for (int i = 0; i < 12; i += 2) {
        if (i > 0)
            out += QLatin1Char(':');
        out += normalized.mid(i, 2);
    }
    return out;
}

SwitchPollResult SwitchSnmp::poll(const QString &ip, const QString &community,
                                  int timeoutMs, quint16 port,
                                  const std::atomic_bool *cancelled)
{
    SwitchPollResult result;
    const QString target = ip.trimmed();
    result.target = target;
    if (target.isEmpty()) {
        result.error = QStringLiteral("Не задан IP-адрес устройства.");
        return result;
    }
    if (cancelled && cancelled->load()) {
        result.error = QStringLiteral("Опрос отменён.");
        return result;
    }

    const QString comm = community.trimmed().isEmpty()
        ? QStringLiteral("public") : community.trimmed();

    // Быстрая проверка доступности: не запускаем десятки walk-запросов,
    // если устройство выключено или не отвечает по SNMP.
    QHash<QString, QString> probe;
    bool answered = NetworkScanner::snmpGet(
        target, comm, { kSysDescrOid, kSysNameOid }, timeoutMs, &probe,
        port, cancelled);
    if (!answered) {
        answered = NetworkScanner::snmpGet(
            target, comm, { kSysDescrOid }, timeoutMs, &probe, port, cancelled);
    }
    if (!answered) {
        result.error = QStringLiteral(
            "SNMP не отвечает (проверьте IP, community и доступность).");
        return result;
    }
    result.sysDescr = probe.value(kSysDescrOid).trimmed();
    result.sysName = probe.value(kSysNameOid).trimmed();
    // Некоторые агенты/прокси отвечают только на первый varbind
    // мульти-GET - имя запрашиваем отдельно, если его не оказалось.
    if (result.sysName.isEmpty()) {
        QHash<QString, QString> name;
        if (NetworkScanner::snmpGet(target, comm, { kSysNameOid }, timeoutMs,
                                    &name, port, cancelled))
            result.sysName = name.value(kSysNameOid).trimmed();
    }

    const auto checkCancelled = [&]() {
        return cancelled && cancelled->load();
    };
    const auto textWalk = [&](const QString &root, int maxRows) {
        QHash<QString, QString> values;
        NetworkScanner::snmpWalk(target, comm, root, timeoutMs, &values,
                                 port, cancelled, maxRows);
        return values;
    };
    const auto rawWalk = [&](const QString &root, int maxRows) {
        QHash<QString, NetworkScanner::SnmpRawValue> values;
        NetworkScanner::snmpWalkRaw(target, comm, root, timeoutMs, &values,
                                    port, cancelled, maxRows);
        return values;
    };

    const QHash<QString, QString> names = textWalk(kIfNameRoot, kIfRows);
    if (checkCancelled()) {
        result.error = QStringLiteral("Опрос отменён.");
        return result;
    }
    const QHash<QString, QString> descrs = textWalk(kIfDescrRoot, kIfRows);
    const QHash<QString, QString> types = textWalk(kIfTypeRoot, kIfRows);
    const QHash<QString, QString> admin = textWalk(kIfAdminStatusRoot, kIfRows);
    const QHash<QString, QString> oper = textWalk(kIfOperStatusRoot, kIfRows);
    const QHash<QString, QString> aliases = textWalk(kIfAliasRoot, kIfRows);
    const QHash<QString, QString> highSpeed = textWalk(kIfHighSpeedRoot, kIfRows);
    const QHash<QString, NetworkScanner::SnmpRawValue> physRaw =
        rawWalk(kIfPhysAddressRoot, kIfRows);

    if (names.isEmpty() && descrs.isEmpty() && types.isEmpty()) {
        result.error = QStringLiteral(
            "Устройство отвечает по SNMP, но IF-MIB не найден. "
            "Проверьте поддержку MIB или community.");
        return result;
    }
    if (checkCancelled()) {
        result.error = QStringLiteral("Опрос отменён.");
        return result;
    }

    const QHash<int, QString> nameByIdx = textByIndex(names, kIfNameRoot);
    const QHash<int, QString> descrByIdx = textByIndex(descrs, kIfDescrRoot);
    const QHash<int, QString> typeByIdx = textByIndex(types, kIfTypeRoot);
    const QHash<int, QString> adminByIdx = textByIndex(admin, kIfAdminStatusRoot);
    const QHash<int, QString> operByIdx = textByIndex(oper, kIfOperStatusRoot);
    const QHash<int, QString> aliasByIdx = textByIndex(aliases, kIfAliasRoot);
    const QHash<int, QString> speedByIdx =
        textByIndex(highSpeed, kIfHighSpeedRoot);
    const QHash<int, QByteArray> physByIdx =
        rawByIndex(physRaw, kIfPhysAddressRoot);

    bool anyPhysicalType = false;
    for (auto it = typeByIdx.cbegin(); it != typeByIdx.cend(); ++it) {
        const int type = it.value().toInt();
        if (type == 6 || type == 117) {
            anyPhysicalType = true;
            break;
        }
    }

    QSet<int> indexes;
    for (const auto &map : { nameByIdx, descrByIdx, typeByIdx, adminByIdx,
                             operByIdx }) {
        for (auto it = map.cbegin(); it != map.cend(); ++it)
            indexes.insert(it.key());
    }
    for (auto it = physByIdx.cbegin(); it != physByIdx.cend(); ++it)
        indexes.insert(it.key());

    QMap<int, SwitchPortInfo> byIndex;
    for (const int index : indexes) {
        QString name = nameByIdx.value(index).trimmed();
        if (name.isEmpty())
            name = descrByIdx.value(index).trimmed();
        if (name.isEmpty())
            name = QStringLiteral("if%1").arg(index);

        const int type = typeByIdx.value(index).toInt();
        const bool physical = type == 6 || type == 117;
        if (!physical) {
            if (anyPhysicalType || !looksPhysicalPort(name))
                continue;
        }

        SwitchPortInfo info;
        info.ifIndex = index;
        info.name = name;
        info.type = type;
        info.adminStatus = adminByIdx.value(index).toInt();
        info.operStatus = operByIdx.value(index).toInt();
        info.speedMbps = speedByIdx.value(index).toLongLong();
        info.description = aliasByIdx.value(index).trimmed();
        if (info.description.isEmpty()) {
            const QString descr = descrByIdx.value(index).trimmed();
            if (descr != name)
                info.description = descr;
        }
        byIndex.insert(index, info);
    }

    if (byIndex.isEmpty()) {
        result.error = QStringLiteral(
            "SNMP отвечает, но физические порты (IF-MIB) не найдены.");
        return result;
    }

    // BRIDGE-MIB: bridge port -> ifIndex и состояние STP.
    const QHash<QString, QString> basePorts =
        textWalk(kBasePortIfIndexRoot, kIfRows);
    const QHash<QString, QString> stpStates =
        textWalk(kStpPortStateRoot, kIfRows);
    QHash<int, int> bridgeToIfIndex;
    for (auto it = basePorts.cbegin(); it != basePorts.cend(); ++it) {
        const int bridgePort = suffixIndex(kBasePortIfIndexRoot, it.key());
        bool ok = false;
        const int ifIndex = it.value().toInt(&ok);
        if (bridgePort >= 0 && ok && ifIndex > 0)
            bridgeToIfIndex.insert(bridgePort, ifIndex);
    }
    QHash<int, int> bridgeToStp;
    for (auto it = stpStates.cbegin(); it != stpStates.cend(); ++it) {
        const int bridgePort = suffixIndex(kStpPortStateRoot, it.key());
        bool ok = false;
        const int state = it.value().toInt(&ok);
        if (bridgePort >= 0 && ok)
            bridgeToStp.insert(bridgePort, state);
    }

    // MAC-таблица: сначала Q-BRIDGE-MIB (VLAN-aware), затем BRIDGE-MIB.
    QHash<QString, NetworkScanner::SnmpRawValue> fdbAddress;
    QHash<QString, QString> fdbPort;
    QHash<QString, QString> fdbStatus;
    QString fdbRoot;
    QString fdbPortRoot;
    QString fdbStatusRoot;

    const QHash<QString, NetworkScanner::SnmpRawValue> qAddress =
        rawWalk(kQbridgeFdbAddressRoot, kFdbRows);
    const QHash<QString, QString> qPort =
        textWalk(kQbridgeFdbPortRoot, kFdbRows);
    if (!qAddress.isEmpty() && !qPort.isEmpty()) {
        fdbAddress = qAddress;
        fdbPort = qPort;
        fdbStatus = textWalk(kQbridgeFdbStatusRoot, kFdbRows);
        fdbRoot = kQbridgeFdbAddressRoot;
        fdbPortRoot = kQbridgeFdbPortRoot;
        fdbStatusRoot = kQbridgeFdbStatusRoot;
        result.fdbTruncated = qAddress.size() >= kFdbRows;
    } else {
        const QHash<QString, NetworkScanner::SnmpRawValue> dAddress =
            rawWalk(kBridgeFdbAddressRoot, kFdbRows);
        const QHash<QString, QString> dPort =
            textWalk(kBridgeFdbPortRoot, kFdbRows);
        if (!dAddress.isEmpty() && !dPort.isEmpty()) {
            fdbAddress = dAddress;
            fdbPort = dPort;
            fdbStatus = textWalk(kBridgeFdbStatusRoot, kFdbRows);
            fdbRoot = kBridgeFdbAddressRoot;
            fdbPortRoot = kBridgeFdbPortRoot;
            fdbStatusRoot = kBridgeFdbStatusRoot;
            result.fdbTruncated = dAddress.size() >= kFdbRows;
        }
    }

    QHash<int, QStringList> macsByBridgePort;
    int fdbCount = 0;
    for (auto it = fdbAddress.cbegin(); it != fdbAddress.cend(); ++it) {
        // Колонки таблицы FDB имеют разные корневые OID, а совпадает у них
        // только индекс (MAC, а в Q-BRIDGE - VLAN + MAC). Ищем по суффиксу.
        const QString suffix = oidSuffix(fdbRoot, it.key());
        QString mac = macFromBytes(it.value().value);
        if (mac.isEmpty())
            mac = macFromOidSuffix(suffix);
        if (mac.isEmpty())
            continue;

        const QString portText =
            fdbPort.value(fdbPortRoot + QLatin1Char('.') + suffix);
        bool ok = false;
        const int bridgePort = portText.toInt(&ok);
        if (!ok || bridgePort < 0)
            continue;

        const QString statusText =
            fdbStatus.value(fdbStatusRoot + QLatin1Char('.') + suffix);
        if (!statusText.isEmpty()) {
            bool statusOk = false;
            const int status = statusText.toInt(&statusOk);
            // dot1dTpFdbStatus: 2 = invalid.
            if (statusOk && status == 2)
                continue;
        }

        const QString formatted = formatMac(mac);
        if (!macsByBridgePort[bridgePort].contains(formatted))
            macsByBridgePort[bridgePort].append(formatted);
        ++fdbCount;
    }
    result.fdbEntries = fdbCount;

    QVector<SwitchPortInfo> ports;
    ports.reserve(byIndex.size());
    QHash<int, int> positionByIfIndex;
    for (auto it = byIndex.cbegin(); it != byIndex.cend(); ++it) {
        positionByIfIndex.insert(it.key(), ports.size());
        ports.append(it.value());
    }

    // Заполняем STP для портов, даже если на них нет MAC.
    QHash<int, int> ifIndexToBridge;
    for (auto it = bridgeToIfIndex.cbegin(); it != bridgeToIfIndex.cend(); ++it)
        ifIndexToBridge.insert(it.value(), it.key());
    for (int i = 0; i < ports.size(); ++i) {
        const int bridgePort = ifIndexToBridge.value(ports.at(i).ifIndex, -1);
        if (bridgePort >= 0)
            ports[i].stpState = bridgeToStp.value(bridgePort, 0);
    }

    for (auto it = macsByBridgePort.cbegin(); it != macsByBridgePort.cend();
         ++it) {
        int ifIndex = bridgeToIfIndex.value(it.key(), -1);
        if (ifIndex < 0 && positionByIfIndex.contains(it.key()))
            ifIndex = it.key(); // распространённое совпадение bridge port/ifIndex
        const int position = positionByIfIndex.value(ifIndex, -1);
        if (position < 0)
            continue;

        SwitchPortInfo &port = ports[position];
        for (const QString &mac : it.value()) {
            if (!port.macs.contains(mac))
                port.macs.append(mac);
        }
        if (port.macs.size() > 1)
            port.macs.sort();
        if (port.stpState == 0)
            port.stpState = bridgeToStp.value(it.key(), 0);
    }

    for (SwitchPortInfo &port : ports) {
        port.state = portState(port.adminStatus, port.operStatus,
                               port.stpState);
        port.stateText = portStateText(port.adminStatus, port.operStatus,
                                       port.stpState);
        if (!port.macs.isEmpty()) {
            port.displayMac = port.macs.first();
            ++result.portsWithMac;
        }
    }

    result.ports = ports;
    result.ok = true;
    return result;
}

SwitchPollResult SwitchSnmp::poll(const QStringList &ips,
                                  const QString &community,
                                  int timeoutMs, quint16 port,
                                  const std::atomic_bool *cancelled)
{
    QStringList targets;
    for (const QString &raw : ips) {
        const QString ip = raw.trimmed();
        if (!ip.isEmpty() && !targets.contains(ip))
            targets << ip;
    }

    SwitchPollResult last;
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
        SwitchPollResult one = poll(target, community, timeoutMs, port,
                                    cancelled);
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

void SwitchSnmp::matchDevices(QVector<SwitchPortInfo> *ports)
{
    if (!ports)
        return;

    struct DeviceMatch {
        QString id;
        QString title;
        QString interfaceName;
        QString ip;
    };
    QHash<QString, DeviceMatch> index;

    const QString titleExpr = deviceTitleExpr();
    DbQuery interfaces = dbu::select(QStringLiteral(
        "SELECT COALESCE(ni.mac_address, ''), COALESCE(ni.name, ''), "
        "       COALESCE(ni.ip_address, ''), e.id, %1 "
        "FROM network_interfaces ni "
        "JOIN equipment e ON e.id = ni.equipment_id "
        "WHERE TRIM(COALESCE(ni.mac_address, '')) <> ''").arg(titleExpr));
    while (interfaces.next()) {
        const QString key = normalizeMac(interfaces.value(0).toString());
        if (key.isEmpty() || index.contains(key))
            continue;
        DeviceMatch match;
        match.interfaceName = interfaces.value(1).toString().trimmed();
        match.ip = interfaces.value(2).toString().trimmed();
        match.id = interfaces.value(3).toString();
        match.title = interfaces.value(4).toString().trimmed();
        index.insert(key, match);
    }

    // Порты устройства (network_ports): если MAC есть там, но нет в
    // network_interfaces, порт на стороне СВТ всё равно известен.
    DbQuery devicePorts = dbu::select(QStringLiteral(
        "SELECT COALESCE(np.mac, ''), COALESCE(np.port, ''), e.id, %1 "
        "FROM network_ports np "
        "JOIN equipment e ON e.id = np.equipment_id "
        "WHERE TRIM(COALESCE(np.mac, '')) <> ''").arg(titleExpr));
    while (devicePorts.next()) {
        const QString key = normalizeMac(devicePorts.value(0).toString());
        if (key.isEmpty() || index.contains(key))
            continue;
        DeviceMatch match;
        match.id = devicePorts.value(2).toString();
        match.interfaceName = devicePorts.value(1).toString().trimmed();
        match.title = devicePorts.value(3).toString().trimmed();
        index.insert(key, match);
    }

    // MAC, указанный прямо в карточке техники (принтеры, ИБП и т.п.).
    DbQuery devices = dbu::select(QStringLiteral(
        "SELECT COALESCE(e.mac_address, ''), e.id, %1 "
        "FROM equipment e "
        "WHERE TRIM(COALESCE(e.mac_address, '')) <> ''").arg(titleExpr));
    while (devices.next()) {
        const QString key = normalizeMac(devices.value(0).toString());
        if (key.isEmpty() || index.contains(key))
            continue;
        DeviceMatch match;
        match.id = devices.value(1).toString();
        match.title = devices.value(2).toString().trimmed();
        index.insert(key, match);
    }

    for (SwitchPortInfo &port : *ports) {
        port.deviceId.clear();
        port.deviceTitle.clear();
        port.deviceInterface.clear();
        port.deviceIp.clear();
        port.matchedDevices.clear();
        port.matchedDeviceCount = 0;
        QString matchedMac;
        QSet<QString> matchedIds;

        for (const QString &mac : port.macs) {
            const QString key = normalizeMac(mac);
            const auto it = index.constFind(key);
            if (it == index.cend())
                continue;
            if (port.deviceTitle.isEmpty()) {
                port.deviceId = it.value().id;
                port.deviceTitle = it.value().title;
                port.deviceInterface = it.value().interfaceName;
                port.deviceIp = it.value().ip;
                matchedMac = formatMac(mac);
            }
            if (!matchedIds.contains(it.value().id)) {
                matchedIds.insert(it.value().id);
                if (!it.value().title.isEmpty())
                    port.matchedDevices.append(it.value().title);
            }
        }

        // Считаем именно карточки, а не названия: две разные СВТ с
        // одинаковым alias не должны выглядеть как одно совпадение.
        port.matchedDeviceCount = matchedIds.size();
        if (!matchedMac.isEmpty())
            port.displayMac = matchedMac;
        else if (port.displayMac.isEmpty() && !port.macs.isEmpty())
            port.displayMac = port.macs.first();
    }
}

QString SwitchSnmp::adminStatusText(int status)
{
    switch (status) {
    case 1: return QStringLiteral("административно включён");
    case 2: return QStringLiteral("административно отключён");
    case 3: return QStringLiteral("тестирование");
    default: return QStringLiteral("нет данных");
    }
}

QString SwitchSnmp::operStatusText(int status)
{
    switch (status) {
    case 1: return QStringLiteral("работает");
    case 2: return QStringLiteral("не работает");
    case 3: return QStringLiteral("тестирование");
    case 4: return QStringLiteral("неизвестно");
    case 5: return QStringLiteral("спящий");
    case 6: return QStringLiteral("отсутствует");
    case 7: return QStringLiteral("нижний уровень недоступен");
    default: return QStringLiteral("нет данных");
    }
}

QString SwitchSnmp::stpStateText(int state)
{
    switch (state) {
    case 1: return QStringLiteral("disabled");
    case 2: return QStringLiteral("blocking");
    case 3: return QStringLiteral("listening");
    case 4: return QStringLiteral("learning");
    case 5: return QStringLiteral("forwarding");
    case 6: return QStringLiteral("broken");
    default: return QStringLiteral("нет данных");
    }
}

SwitchPortInfo::State SwitchSnmp::portState(int adminStatus, int operStatus,
                                            int stpState)
{
    // ifAdminStatus: 1 - up, 2 - down. Административно отключённый порт -
    // это выключен (серый), а не STP-блокировка (бледно-серый).
    if (adminStatus == 2)
        return SwitchPortInfo::Down;
    if (adminStatus == 1) {
        if (stpState == 2)
            return SwitchPortInfo::Blocked;
        if (stpState == 6)
            return SwitchPortInfo::Down;
        if (operStatus == 1)
            return SwitchPortInfo::Up;
        if (operStatus == 2 || operStatus == 6 || operStatus == 7)
            return SwitchPortInfo::Down;
        return SwitchPortInfo::Unknown;
    }
    if (operStatus == 1)
        return stpState == 2 ? SwitchPortInfo::Blocked
                             : SwitchPortInfo::Up;
    if (operStatus == 2)
        return SwitchPortInfo::Down;
    return SwitchPortInfo::Unknown;
}

QString SwitchSnmp::portStateText(int adminStatus, int operStatus,
                                  int stpState)
{
    Q_UNUSED(adminStatus);
    Q_UNUSED(operStatus);
    Q_UNUSED(stpState);
    switch (portState(adminStatus, operStatus, stpState)) {
    case SwitchPortInfo::Up:
        return QStringLiteral("Включён");
    case SwitchPortInfo::Down:
        return QStringLiteral("Выключен");
    case SwitchPortInfo::Blocked:
        return QStringLiteral("Заблокирован (STP)");
    default:
        return QStringLiteral("Неизвестно");
    }
}
