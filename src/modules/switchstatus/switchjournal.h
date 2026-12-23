#ifndef SWITCHJOURNAL_H
#define SWITCHJOURNAL_H

// Формирование линий кабельного журнала по результатам SNMP-опроса
// коммутатора/маршрутизатора.
//
// Правила:
//  - линия создаётся только для включённого порта (Up);
//  - выключенные (Down) и заблокированные STP (Blocked) порты
//    пропускаются;
//  - если MAC на порту сопоставлен ровно с одной карточкой техники,
//    линия получает equipment_id, а порт СВТ - только при реальном
//    совпадении network_interfaces/network_ports;
//  - если MAC нет или он не найден в БД, линия создаётся без СВТ;
//  - если порт уже есть в cable_journal у этого коммутатора, повторная
//    линия не создаётся (повторный опрос идемпотентен).

#include "switchsnmp.h"

#include <QString>
#include <QVector>

struct SwitchJournalEntry {
    QString commutatorPort;   // порт коммутатора (Gi0/1)
    QString equipmentId;      // equipment.id подключённой техники (может быть пустым)
    QString equipmentPort;    // network_interfaces.name (порт на стороне СВТ)
    QString mac;              // MAC, по которому определено устройство
    QString note;             // примечание auto-линии
};

struct SwitchJournalPlan {
    QString switchId;
    QVector<SwitchJournalEntry> entries; // только новые линии
    int upPorts = 0;
    int downPorts = 0;
    int blockedPorts = 0;
    int unknownPorts = 0;
    int existingPorts = 0;   // включённые порты, уже заведённые в журнал
    int matchedEntries = 0;  // новые линии с СВТ
    int emptyEntries = 0;    // новые линии без СВТ
    int multiDevicePorts = 0; // порты с несколькими найденными СВТ
    QString error;
};

struct SwitchJournalSaveResult {
    bool ok = false;
    int inserted = 0;
    int skipped = 0; // уже появились в журнале между plan и save
    QString error;
};

class SwitchJournal
{
public:
    /** Построить план новых линий по результатам опроса. Вызывать в
     *  главном потоке: используются БД и network_interfaces. */
    static SwitchJournalPlan buildPlan(const QString &switchId,
                                       const QVector<SwitchPortInfo> &ports);

    /** Сохранить план в cable_journal одной транзакцией. Повторно
     *  проверяет занятость портов, поэтому безопасен при повторном
     *  вызове и параллельном редактировании журнала. */
    static SwitchJournalSaveResult savePlan(const QString &switchId,
                                            const SwitchJournalPlan &plan);

    /** Ключ сравнения портов: без пробелов, в нижнем регистре,
     *  длинные имена интерфейсов сведены к коротким (GigabitEthernet ->
     *  Gi), чтобы Gi0/1 и GigabitEthernet0/1 считались одним портом. */
    static QString normalizePort(const QString &port);
};

#endif // SWITCHJOURNAL_H
