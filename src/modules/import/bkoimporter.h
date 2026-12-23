#ifndef BKOIMPORTER_H
#define BKOIMPORTER_H

// ---------------------------------------------------------------------
// Импорт данных из legacy-базы BKO.
//
// Поддерживаются:
//   * SQLite-файл, содержащий таблицы BKO (kompy, SPR_*, dvig, Remont...);
//   * SQL-дамп MySQL (struktura_bko.sql и аналогичные).
//
// Импорт идемпотентен: соответствие legacy-идентификаторов и UUID
// хранится в таблице legacy_id_map, повторный импорт не создаёт дубликаты.
// ---------------------------------------------------------------------

#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QList>
#include <QMap>
#include <QSet>
#include <functional>
#include <memory>

/** Таблица, прочитанная из legacy-источника. */
struct BkoTable
{
    QString name;
    QStringList columns;
    QList<QVariantList> rows;

    int columnIndex(const QString &column) const;
    bool isEmpty() const { return rows.isEmpty(); }
    QVariant cell(int row, const QString &column) const;

    QString text(int row, const QString &column) const;
    double number(int row, const QString &column) const;
    int integer(int row, const QString &column) const;
};

/** Абстрактный источник данных BKO. */
class BkoSource
{
public:
    virtual ~BkoSource() = default;

    /** Открыть файл. При ошибке возвращает false и заполняет error. */
    static std::unique_ptr<BkoSource> open(const QString &path, QString *error = nullptr);

    virtual QString kind() const = 0;
    virtual QString path() const = 0;
    virtual QStringList tableNames() const = 0;
    virtual bool hasTable(const QString &name) const = 0;
    virtual const BkoTable *table(const QString &name) const = 0;
    virtual int rowCount(const QString &name) const = 0;
};

/** Настройки импорта. */
struct BkoImportOptions
{
    bool directories = true;   // филиалы, кабинеты, МОЛ, производители, справочники
    bool equipment   = true;   // карточки KOMPY
    bool components  = true;   // комплектующие и сетевые интерфейсы
    bool movements   = true;   // dvig
    bool repairs     = true;   // Remont
    bool cartridges  = true;   // CARTRIDG / CARTRIDG_Z / CARTRIDG_D
    bool software    = true;   // SOFT_INSTALL
    bool warehouse   = true;   // Sclad
    bool pcUsers       = true; // USER_COMP -> equipment_users
    bool notes         = true; // Zametki / ZAM_OTD -> notes
    bool guarantees    = true; // Garantia_sis -> guarantees
    bool componentWarranties = true; // garant_comp -> guarantees
    bool netPorts      = true; // net_port -> network_ports
    bool repairEvents  = true; // remonty_plus -> repair_events
    bool cableJournal  = true; // TBL_NET_MAG -> cable_journal
    bool maintenancePlans = true; // TBL_PPR -> maintenance_plan

    bool repairEncoding = true; // исправлять CP1251-as-Latin1 в старых дампах
};

/** Результат импорта. */
struct BkoImportResult
{
    bool ok = true;
    int locations = 0;
    int responsible = 0;
    int manufacturers = 0;
    int dictionaries = 0;
    int equipment = 0;
    int components = 0;
    int interfaces = 0;
    int movements = 0;
    int repairs = 0;
    int cartridges = 0;
    int cartridgeRefills = 0;
    int software = 0;
    int warehouse = 0;
    int pcUsers = 0;            // equipment_users (USER_COMP)
    int notes = 0;              // notes (Zametki / ZAM_OTD)
    int warranties = 0;         // guarantees (Garantia_sis)
    int componentWarranties = 0; // guarantees с component_id (garant_comp)
    int netPorts = 0;           // network_ports (net_port)
    int repairEvents = 0;       // repair_events (remonty_plus)
    int cableLines = 0;         // cable_journal (TBL_NET_MAG)
    int maintenancePlans = 0;   // maintenance_plan (TBL_PPR)
    int skipped = 0;
    QStringList warnings;
    QStringList errors;

    QString summary() const;
};

/**
 * Импортёр BKO -> каноническая схема EquipmentAccounting.
 * Все операции выполняются в одной транзакции вызывающего потока.
 */
class BkoImporter
{
public:
    using ProgressFn = std::function<void(int current, int total, const QString &message)>;

    BkoImporter() = default;

    BkoImportResult import(BkoSource &source,
                           const BkoImportOptions &options,
                           const ProgressFn &progress = {});

    /** Исправление строк, прочитанных как Latin-1 из дампа Windows-1251. */
    static QString decodeLegacyText(const QString &text);

private:
    struct Context;
    void importDirectories(Context &ctx);
    void importEquipment(Context &ctx);
    void importMovements(Context &ctx);
    void importRepairs(Context &ctx);
    void importCartridges(Context &ctx);
    void importSoftware(Context &ctx);
    void importWarehouse(Context &ctx);
    void importObjectSurveys(Context &ctx);     // SES_Pass / OTD_O -> locations
    void importEquipmentUsers(Context &ctx);    // USER_COMP -> equipment_users
    void importLegacyNotes(Context &ctx);       // Zametki / ZAM_OTD -> notes
    void importGuarantees(Context &ctx);        // Garantia_sis -> guarantees
    void importComponentWarranties(Context &ctx); // garant_comp -> guarantees
    void importNetPorts(Context &ctx);          // net_port -> network_ports
    void importRepairEvents(Context &ctx);      // remonty_plus -> repair_events
    void importCableJournal(Context &ctx);      // TBL_NET_MAG -> cable_journal
    void importMaintenancePlans(Context &ctx);  // TBL_PPR -> maintenance_plan

    friend struct Context;
};

#endif // BKOIMPORTER_H
