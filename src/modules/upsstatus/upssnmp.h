#ifndef UPSSNMP_H
#define UPSSNMP_H

// Мониторинг ИБП по стандартному UPS MIB (RFC 1628).
// Опрос идёт теми же GET/GETNEXT из NetworkScanner, что у принтеров:
// SNMP v1/v2c, без root-прав и без фонового демона.

#include <QString>
#include <QStringList>

#include <atomic>

struct UpsSnapshot {
    bool ok = false;
    QString error;
    QString target;              // IP, по которому получен ответ

    QString manufacturer;
    QString model;
    QString name;

    int batteryStatus = 0;       // 1 unknown, 2 normal, 3 low, 4 depleted
    int chargePercent = -1;      // upsEstimatedChargeRemaining
    int runtimeMinutes = -1;     // upsEstimatedMinutesRemaining
    int secondsOnBattery = -1;   // upsSecondsOnBattery
    double batteryVoltage = -1.0;     // В
    double batteryTemperature = -1.0; // °C

    int inputLineBads = -1;
    double inputVoltage = -1.0;   // В
    double inputFrequency = -1.0; // Гц
    int inputPresent = -1;        // -1 нет данных, 0 нет, 1 есть

    int outputSource = 0;         // 1..7 (RFC 1628 upsOutputSource)
    double outputVoltage = -1.0;  // В
    double outputFrequency = -1.0; // Гц
    int outputLoadPercent = -1;   // %
    int alarms = -1;              // upsAlarmsPresent
};

class UpsSnmp
{
public:
    /** Опрос одного ИБП. Если устройство не отвечает ни на один ключевой
     *  OID UPS MIB, возвращает ok=false и текст ошибки. */
    static UpsSnapshot poll(const QString &ip, const QString &community,
                            int timeoutMs = 900, quint16 port = 161,
                            const std::atomic_bool *cancelled = nullptr);

    /** Перебрать IP-адреса устройства (например, VLAN-интерфейсы
     *  коммутатора) до первого, ответившего по SNMP. */
    static UpsSnapshot poll(const QStringList &ips, const QString &community,
                            int timeoutMs = 900, quint16 port = 161,
                            const std::atomic_bool *cancelled = nullptr);

    static QString batteryStatusText(int status);
    static QString sourceText(int source);
    static QString presenceText(int present);
};

#endif // UPSSNMP_H
