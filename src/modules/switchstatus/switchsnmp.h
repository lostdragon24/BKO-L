#ifndef SWITCHSNMP_H
#define SWITCHSNMP_H

// SNMP-опрос управляемых коммутаторов/маршрутизаторов:
// IF-MIB (порты, статусы, скорости), BRIDGE-MIB/Q-BRIDGE-MIB
// (MAC-таблица коммутатора) и сопоставление MAC с network_interfaces.
// База данных здесь не изменяется: результаты показываются в карточке.

#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>

struct SwitchPortInfo {
    enum State {
        Unknown = 0,
        Up,
        Down,
        Blocked
    };

    int ifIndex = 0;
    QString name;           // ifName, иначе ifDescr (например, Gi0/1)
    QString description;    // ifAlias, иначе ifDescr
    int type = 0;           // ifType
    int adminStatus = 0;    // ifAdminStatus
    int operStatus = 0;     // ifOperStatus
    int stpState = 0;       // dot1dStpPortState (0 - нет данных)
    qint64 speedMbps = 0;

    QStringList macs;       // все MAC, найденные на порту (AA:BB:...)
    QString displayMac;     // MAC сопоставленного устройства или первый MAC
    QString deviceId;       // equipment.id сопоставленной карточки
    QString deviceTitle;    // карточка техники из БД
    QString deviceInterface;// network_interfaces.name
    QString deviceIp;       // network_interfaces.ip_address
    QStringList matchedDevices;
    int matchedDeviceCount = 0;

    State state = Unknown;
    QString stateText;
};

struct SwitchPollResult {
    bool ok = false;
    QString error;
    QString target;            // IP, по которому получен ответ
    QString sysName;
    QString sysDescr;
    int fdbEntries = 0;
    int portsWithMac = 0;
    bool fdbTruncated = false;
    QVector<SwitchPortInfo> ports;
};

class SwitchSnmp
{
public:
    /** Опрос устройства. Выполняется в фоновом потоке, БД не использует. */
    static SwitchPollResult poll(const QString &ip, const QString &community,
                                 int timeoutMs = 900, quint16 port = 161,
                                 const std::atomic_bool *cancelled = nullptr);

    /** Перебрать IP-адреса устройства (VLAN-интерфейсы коммутатора)
     *  до первого, ответившего по SNMP. */
    static SwitchPollResult poll(const QStringList &ips,
                                 const QString &community,
                                 int timeoutMs = 900, quint16 port = 161,
                                 const std::atomic_bool *cancelled = nullptr);

    /** Привести MAC к виду AABBCCDDEEFF (без разделителей, верхний регистр). */
    static QString normalizeMac(const QString &mac);

    /** Показать MAC в виде AA:BB:CC:DD:EE:FF. */
    static QString formatMac(const QString &mac);

    /** Сопоставить MAC портов с network_interfaces/equipment.
     *  Вызывать в главном потоке (использует БД). */
    static void matchDevices(QVector<SwitchPortInfo> *ports);

    static QString adminStatusText(int status);
    static QString operStatusText(int status);
    static QString stpStateText(int state);
    static SwitchPortInfo::State portState(int adminStatus, int operStatus,
                                           int stpState);
    static QString portStateText(int adminStatus, int operStatus, int stpState);
};

#endif // SWITCHSNMP_H
