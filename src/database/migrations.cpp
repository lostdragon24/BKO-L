#include "migrations.h"
#include "databasemanager.h"
#include "baseschema.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QDebug>
#include <QDate>
#include <QSet>
#include <QFile>
#include <QTextStream>
#include <QStringList>
#include "database/dbquery.h"

namespace {

/** Есть ли колонка в таблице (SQLite: PRAGMA table_info). */
bool hasColumn(DatabaseManager& db, const QString& table, const QString& column)
{
    DbQuery q = db.exec(QString("PRAGMA table_info(%1)").arg(table));
    while (q.next()) {
        if (q.value(1).toString().compare(column, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

/** Существует ли таблица (этап 20Г: миграции 2..16 трогают легаси-таблицы
 *  старого склада/картриджей, которые миграция 17 удаляет - на свежих БД
 *  этих таблиц нет вовсе). */
bool tableExists(DatabaseManager& db, const QString& table)
{
    DbQuery q = db.exec(QStringLiteral(
        "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name = ?"),
        { table });
    return q.next() && q.value(0).toInt() > 0;
}

/** Добавить колонку, если её ещё нет. */
bool addColumn(DatabaseManager& db, const QString& table, const QString& column,
               const QString& definition)
{
    if (hasColumn(db, table, column))
        return true;
    // Этап 20Г: таблицы нет (легаси удалены миграцией 17) - добавлять некуда.
    if (!tableExists(db, table))
        return true;

    DbQuery q = db.exec(
        QString("ALTER TABLE %1 ADD COLUMN %2 %3").arg(table, column, definition));
    if (q.lastError().isValid()) {
        qCritical() << "Migration: cannot add column" << table << column
                    << ":" << q.lastError().text();
        return false;
    }
    qInfo() << "Migration: added column" << table << "." << column;
    return true;
}

/** Идемпотентно выполнить набор DDL/DML-инструкций. */
bool runStatements(DatabaseManager& db, const QStringList& statements)
{
    for (const QString& sql : statements) {
        DbQuery q = db.exec(sql);
        if (q.lastError().isValid()) {
            qCritical() << "Migration statement failed:" << q.lastError().text()
                        << "\n" << sql.left(200);
            return false;
        }
    }
    return true;
}

/** Выполнить одиночную инструкцию; true - если ошибок нет. */
bool execSql(DatabaseManager& db, const QString& sql, const QVariantList& bindings = {})
{
    DbQuery q = db.exec(sql, bindings);
    if (q.lastError().isValid()) {
        qCritical() << "Migration SQL failed:" << q.lastError().text()
                    << "\n" << sql.left(200);
        return false;
    }
    return true;
}

/** Скалярный COUNT(*) запроса; ошибка/пусто -> -1. */
int scalarCount(DatabaseManager& db, const QString& sql)
{
    DbQuery q = db.exec(sql);
    if (q.lastError().isValid() || !q.next())
        return -1;
    return q.value(0).toInt();
}

/** Убедиться, что журнал миграций существует и содержит нужные колонки. */
bool ensureMigrationJournal(DatabaseManager& db)
{
    if (!execSql(db, "CREATE TABLE IF NOT EXISTS schema_migrations("
                     " version INTEGER PRIMARY KEY,"
                     " applied_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP)"))
        return false;

    // На случай нестандартных/старых журналов - досоздать обязательные колонки.
    return addColumn(db, "schema_migrations", "applied_at", "TIMESTAMP");
}

/** Авторитетная версия схемы - максимальная применённая версия в журнале. */
int currentVersion(DatabaseManager& db)
{
    DbQuery q = db.exec("SELECT COALESCE(MAX(version), 0) FROM schema_migrations");
    if (q.next()) {
        const int v = q.value(0).toInt();
        if (v > 0)
            return v;
    }
    // Совместимость со старыми базами, где версия хранилась только в app_config.
    // Используется лишь как подсказка: миграции идемпотентны и будут повторены.
    const QString raw = db.configValue("db_version", "0").trimmed();
    bool ok = false;
    int version = raw.toInt(&ok);
    if (!ok)
        version = static_cast<int>(raw.toDouble(&ok));
    return ok ? version : 0;
}

/**
 * Применить одну миграцию в транзакции.
 * При ошибке - ROLLBACK и остановка; версия в журнал не пишется.
 */
bool runMigration(DatabaseManager& db, int version, const QString& name,
                  bool (*fn)(DatabaseManager&))
{
    if (!execSql(db, "BEGIN IMMEDIATE")) {
        qCritical() << "Migration" << version << name << ": cannot begin transaction";
        return false;
    }

    if (!fn(db)) {
        execSql(db, "ROLLBACK");
        qCritical() << "Migration" << version << name
                    << "failed - rolled back, schema version not raised";
        return false;
    }

    // Журнал и обратная совместимость обновляются в той же транзакции.
    const bool recorded =
        db.setConfigValue("db_version", QString::number(version)) &&
        execSql(db, "INSERT OR REPLACE INTO schema_migrations(version, applied_at) "
                    "VALUES(?, CURRENT_TIMESTAMP)", {version});

    if (!recorded || !execSql(db, "COMMIT")) {
        execSql(db, "ROLLBACK");
        qCritical() << "Migration" << version << name
                    << "failed while recording version - rolled back";
        return false;
    }

    qInfo() << "Migration applied:" << version << name;
    return true;
}

// ---------------------------------------------------------------------
// Миграция 2: поля и таблицы для паритета с BKO
// ---------------------------------------------------------------------
bool migrateTo2(DatabaseManager& db)
{
    bool ok = true;

    // --- equipment -----------------------------------------------------
    ok &= addColumn(db, "equipment", "part_number", "TEXT");
    ok &= addColumn(db, "equipment", "purpose", "TEXT");
    ok &= addColumn(db, "equipment", "condition", "TEXT");
    ok &= addColumn(db, "equipment", "last_inventory_date", "DATE");
    ok &= addColumn(db, "equipment", "photo_path", "TEXT");
    ok &= addColumn(db, "equipment", "page_counter", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment", "pages_printed", "INTEGER DEFAULT 0");

    // --- equipment_components -----------------------------------------
    ok &= addColumn(db, "equipment_components", "inventory_number", "TEXT");
    ok &= addColumn(db, "equipment_components", "purchase_date", "DATE");
    ok &= addColumn(db, "equipment_components", "price", "REAL DEFAULT 0");
    ok &= addColumn(db, "equipment_components", "warranty_until", "DATE");
    ok &= addColumn(db, "equipment_components", "supplier_id", "TEXT");
    ok &= addColumn(db, "equipment_components", "status", "TEXT DEFAULT 'installed'");

    // --- cartridges ----------------------------------------------------
    ok &= addColumn(db, "cartridges", "invoice_number", "TEXT");
    ok &= addColumn(db, "cartridges", "supplier_id", "TEXT");
    ok &= addColumn(db, "cartridges", "receipt_date", "DATE");
    ok &= addColumn(db, "cartridges", "pages_printed", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "cartridges", "refill_count", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "cartridges", "is_refillable", "BOOLEAN DEFAULT 1");
    ok &= addColumn(db, "cartridges", "is_worn", "BOOLEAN DEFAULT 0");

    // --- cable_journal -------------------------------------------------
    ok &= addColumn(db, "cable_journal", "socket", "TEXT");
    ok &= addColumn(db, "cable_journal", "workplace", "TEXT");
    ok &= addColumn(db, "cable_journal", "cable_category", "TEXT");
    ok &= addColumn(db, "cable_journal", "is_active", "BOOLEAN DEFAULT 1");

    // --- repairs -------------------------------------------------------
    ok &= addColumn(db, "repairs", "warranty", "BOOLEAN DEFAULT 0");
    ok &= addColumn(db, "repairs", "closed_by", "TEXT");

    // --- warehouse_items ----------------------------------------------
    ok &= addColumn(db, "warehouse_items", "unit", "TEXT DEFAULT 'шт'");
    ok &= addColumn(db, "warehouse_items", "min_quantity", "REAL DEFAULT 0");
    ok &= addColumn(db, "warehouse_items", "supplier_id", "TEXT");

    // --- acts ----------------------------------------------------------
    ok &= addColumn(db, "acts", "status", "TEXT DEFAULT 'draft'");
    ok &= addColumn(db, "acts", "created_by", "TEXT");
    ok &= addColumn(db, "acts", "file_path", "TEXT");

    // --- users ---------------------------------------------------------
    ok &= addColumn(db, "users", "email", "TEXT");
    ok &= addColumn(db, "users", "phone", "TEXT");
    ok &= addColumn(db, "users", "last_login", "TIMESTAMP");

    // --- locations -----------------------------------------------------
    ok &= addColumn(db, "locations", "code", "TEXT");
    ok &= addColumn(db, "locations", "email", "TEXT");

    // --- dictionaries --------------------------------------------------
    ok &= addColumn(db, "dictionaries", "code", "TEXT");
    ok &= addColumn(db, "dictionaries", "sort_order", "INTEGER DEFAULT 0");

    // Новые таблицы создаёт schema_sqlite.sql; на случай вызова миграции
    // отдельно от него - повторяем самые важные.
    ok &= runStatements(db, {
        "CREATE INDEX IF NOT EXISTS idx_equipment_barcode ON equipment(barcode)",
        "CREATE INDEX IF NOT EXISTS idx_components_type ON equipment_components(component_type)",
        "CREATE INDEX IF NOT EXISTS idx_repair_events_repair ON repair_events(repair_id)",
        "CREATE INDEX IF NOT EXISTS idx_inventory_lines_session ON inventory_lines(session_id)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_users_equipment ON equipment_users(equipment_id)"
    });

    return ok;
}

// ---------------------------------------------------------------------
// Миграция 3: расширенные типы справочников и шаблоны документов
// Идемпотентна (INSERT OR IGNORE) и вызывается при каждом запуске,
// чтобы досеять данные и для баз, где версия уже выставлена.
// ---------------------------------------------------------------------
bool migrateTo3(DatabaseManager& db)
{
    // Базовые типы справочников (id фиксированные, чтобы seed был идемпотентным).
    QStringList dictionaries = {
        "41000000-0000-0000-0000-000000000001|tip|Системный блок",
        "41000000-0000-0000-0000-000000000002|tip|Ноутбук",
        "41000000-0000-0000-0000-000000000003|tip|Сервер",
        "41000000-0000-0000-0000-000000000004|tip|Принтер",
        "41000000-0000-0000-0000-000000000005|tip|МФУ",
        "41000000-0000-0000-0000-000000000006|tip|Копир",
        "41000000-0000-0000-0000-000000000007|tip|Сканер",
        "41000000-0000-0000-0000-000000000008|tip|Монитор",
        "41000000-0000-0000-0000-000000000009|tip|Сетевое оборудование",
        "41000000-0000-0000-0000-00000000000a|tip|ИБП",
        "41000000-0000-0000-0000-00000000000b|tip|Телефон",
        "41000000-0000-0000-0000-00000000000c|tip|Факс",
        "41000000-0000-0000-0000-00000000000d|tip|Фототехника",
        "41000000-0000-0000-0000-00000000000e|tip|Периферия",
        "41000000-0000-0000-0000-00000000000f|tip|Прочее",
        "41000000-0000-0000-0000-000000000020|os|Windows 10 Pro",
        "41000000-0000-0000-0000-000000000021|os|Windows 11 Pro",
        "41000000-0000-0000-0000-000000000022|os|Astra Linux SE",
        "41000000-0000-0000-0000-000000000023|os|Debian GNU/Linux",
        "41000000-0000-0000-0000-000000000024|os|Ubuntu",
        "41000000-0000-0000-0000-000000000030|master|Сервисный инженер",
        "41000000-0000-0000-0000-000000000031|uroven|Низкий",
        "41000000-0000-0000-0000-000000000032|uroven|Средний",
        "41000000-0000-0000-0000-000000000033|uroven|Высокий",
        "41000000-0000-0000-0000-000000000034|uroven|Критический",
        "41000000-0000-0000-0000-000000000040|cartridge_color|Чёрный",
        "41000000-0000-0000-0000-000000000041|cartridge_color|Голубой",
        "41000000-0000-0000-0000-000000000042|cartridge_color|Пурпурный",
        "41000000-0000-0000-0000-000000000043|cartridge_color|Жёлтый",
        "41000000-0000-0000-0000-000000000044|cartridge_type|Лазерный",
        "41000000-0000-0000-0000-000000000045|cartridge_type|Струйный",
        "41000000-0000-0000-0000-000000000046|cartridge_type|Матричный",
        "41000000-0000-0000-0000-000000000050|tip_to|Регламентное ТО",
        "41000000-0000-0000-0000-000000000051|tip_to|Чистка от пыли",
        "41000000-0000-0000-0000-000000000052|tip_to|Замена комплектующих",
        "41000000-0000-0000-0000-000000000060|software_type|Офисный пакет",
        "41000000-0000-0000-0000-000000000061|software_type|Антивирус",
        "41000000-0000-0000-0000-000000000062|software_type|Операционная система",
        "41000000-0000-0000-0000-000000000063|software_type|Средство разработки",
        "41000000-0000-0000-0000-000000000070|license_type|Бессрочная",
        "41000000-0000-0000-0000-000000000071|license_type|Подписка",
        "41000000-0000-0000-0000-000000000072|license_type|OEM",
        "41000000-0000-0000-0000-000000000073|license_type|Freeware",
        "41000000-0000-0000-0000-000000000080|repair_source|Телефон",
        "41000000-0000-0000-0000-000000000081|repair_source|E-mail",
        "41000000-0000-0000-0000-000000000082|repair_source|Лично",
        "41000000-0000-0000-0000-000000000083|repair_source|Система заявок"
    };

    // Обратная связь: на свежесозданной базе сид уже заносит базовые
    // записи (id 30000000-…), а INSERT OR IGNORE защищает только от
    // коллизии id - миграция 3 вставляла те же имена с id 41000000-…
    // повторно (11 дублей: tip ×3, os ×4, uroven ×4). Гвардим каждую
    // вставку NOT EXISTS по (группа алиасов dict_type, name NOCASE):
    // алиасные пары (software_type↔tip_po, tip_to↔maintenance_type,
    // license_type↔lic) - одна сущность в редакторе/модулях.
    const auto aliasGroup = [](const QString& code) {
        if (code == QStringLiteral("software_type"))
            return QStringList{ QStringLiteral("software_type"),
                                QStringLiteral("tip_po") };
        if (code == QStringLiteral("tip_to"))
            return QStringList{ QStringLiteral("tip_to"),
                                QStringLiteral("maintenance_type") };
        if (code == QStringLiteral("maintenance_type"))
            return QStringList{ QStringLiteral("tip_to"),
                                QStringLiteral("maintenance_type") };
        if (code == QStringLiteral("license_type"))
            return QStringList{ QStringLiteral("license_type"),
                                QStringLiteral("lic") };
        return QStringList{ code };
    };

    for (const QString& row : dictionaries) {
        const QStringList p = row.split('|');
        if (p.size() != 3)
            continue;
        const QStringList group = aliasGroup(p[1]);
        QStringList groupPh;
        QVariantList binds { p[0], p[1], p[2] };
        for (const QString& code : group) {
            groupPh << QStringLiteral("?");
            binds << code;
        }
        binds << p[2];   // имя для NOT EXISTS (name = ?)
        DbQuery q = db.exec(
            QStringLiteral("INSERT INTO dictionaries(id,dict_type,name) "
                           "SELECT ?,?,? WHERE NOT EXISTS (SELECT 1 FROM dictionaries "
                           "WHERE dict_type IN (%1) AND name = ? COLLATE NOCASE)")
                .arg(groupPh.join(QStringLiteral(", "))),
            binds);
        if (q.lastError().isValid())
            return false;
    }

    // Шаблоны документов: HTML-заготовки. Редактор шаблонов - в модуле documents.
    struct Tpl { const char* code; const char* name; const char* body; };
    const Tpl templates[] = {
        {"passport", "Паспорт компьютера", "<h1>Паспорт оборудования</h1><p>{{type}} {{model}}</p>"},
        {"act_commission", "Акт ввода в эксплуатацию", "<h1>Акт ввода в эксплуатацию № {{number}}</h1>"},
        {"act_writeoff", "Акт списания", "<h1>Акт списания № {{number}}</h1>"},
        {"requirement", "Требование-накладная", "<h1>Требование-накладная № {{number}}</h1>"},
        {"repair_request", "Акт-заявка на ремонт", "<h1>Акт-заявка № {{number}}</h1>"},
        {"repair_order", "Наряд на выполнение работ", "<h1>Наряд № {{number}}</h1>"},
        {"receipt", "Расписка", "<h1>Расписка</h1>"},
        {"pass", "Материальный пропуск", "<h1>Материальный пропуск № {{number}}</h1>"},
        {"inventory_act", "Инвентаризационная опись", "<h1>Инвентаризационная опись</h1>"},
        {"label", "Инвентарная этикетка", "<div class=\"label\"><b>{{inventory_number}}</b><br>{{model}}</div>"}
    };
    for (const Tpl& t : templates) {
        DbQuery q = db.exec(
            "INSERT OR IGNORE INTO document_templates(id,code,name,body_html) VALUES(?,?,?,?)",
            {DatabaseManager::generateUuid(), QString::fromUtf8(t.code),
             QString::fromUtf8(t.name), QString::fromUtf8(t.body)});
        if (q.lastError().isValid())
            return false;
    }

    // Настройки по умолчанию.
    const QList<QPair<QString, QString>> defaults = {
        {"organization_name", "Организация"},
        {"organization_address", ""},
        {"organization_phone", ""},
        {"organization_email", ""},
        {"inventory_prefix", "ИНВ-"},
        {"act_prefix", "АКТ-"},
        {"request_prefix", "ЗАЯВ-"},
        {"responsible_default", ""},
        {"report_page_size", "A4"},
        {"report_orientation", "portrait"},
        {"label_width_mm", "60"},
        {"label_height_mm", "40"},
        {"theme", "light"},
        {"language", "ru"}
    };
    for (const auto& kv : defaults) {
        DbQuery q = db.exec(
            "INSERT OR IGNORE INTO app_config(key,value) VALUES(?,?)",
            {kv.first, kv.second});
        if (q.lastError().isValid())
            return false;
    }

    return true;
}

// ---------------------------------------------------------------------
// Миграция 4: лицензии ПО и поля заявок
// ---------------------------------------------------------------------
bool migrateTo4(DatabaseManager& db)
{
    bool ok = true;

    ok &= addColumn(db, "software_catalog", "category", "TEXT");
    ok &= addColumn(db, "software_catalog", "total_seats", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "software_catalog", "license_key", "TEXT");
    ok &= addColumn(db, "software_catalog", "expire_date", "DATE");
    ok &= addColumn(db, "software_catalog", "vendor_url", "TEXT");

    ok &= addColumn(db, "software_installations", "seats", "INTEGER DEFAULT 1");
    ok &= addColumn(db, "software_installations", "is_license", "BOOLEAN DEFAULT 1");
    ok &= addColumn(db, "software_installations", "status", "TEXT DEFAULT 'installed'");
    ok &= addColumn(db, "software_installations", "uninstall_date", "DATE");

    ok &= addColumn(db, "repairs", "priority", "INTEGER DEFAULT 3");
    ok &= addColumn(db, "repairs", "closed_at", "TIMESTAMP");

    return ok;
}

// ---------------------------------------------------------------------
// Миграция 5: поля карточки техники (паритет с legacy kompy)
// ---------------------------------------------------------------------
bool migrateTo5(DatabaseManager& db)
{
    bool ok = true;

    ok &= addColumn(db, "equipment", "alias", "TEXT");
    ok &= addColumn(db, "equipment", "legacy_type_tag", "TEXT");
    ok &= addColumn(db, "equipment", "telephone", "TEXT");
    ok &= addColumn(db, "equipment", "socket", "TEXT");
    ok &= addColumn(db, "equipment", "system_model", "TEXT");
    ok &= addColumn(db, "equipment", "system_manufacturer", "TEXT");
    ok &= addColumn(db, "equipment", "invoice_date", "DATE");
    ok &= addColumn(db, "equipment", "request_ref", "TEXT");
    ok &= addColumn(db, "equipment", "nds_rate", "REAL DEFAULT 0");
    ok &= addColumn(db, "equipment", "is_off_balance", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment", "is_not_working", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment", "warranty_scope", "TEXT DEFAULT 'system'");
    ok &= addColumn(db, "equipment", "bios_version", "TEXT");
    ok &= addColumn(db, "equipment", "bios_date", "DATE");

    ok &= runStatements(db, {
        "CREATE INDEX IF NOT EXISTS idx_equipment_parent ON equipment(parent_equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_legacy_tag ON equipment(legacy_type_tag)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_status ON equipment(status)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_written_off ON equipment(is_written_off)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_purpose ON equipment(purpose)"
    });

    return ok;
}

// ---------------------------------------------------------------------
// Миграция 6: комплектующие, сеть, PCI, порты
// ---------------------------------------------------------------------
bool migrateTo6(DatabaseManager& db)
{
    bool ok = true;

    ok &= addColumn(db, "equipment_components", "port", "TEXT");
    ok &= addColumn(db, "equipment_components", "slot", "TEXT");
    ok &= addColumn(db, "equipment_components", "legacy_id", "TEXT");

    ok &= addColumn(db, "network_interfaces", "manufacturer_id", "TEXT");
    ok &= addColumn(db, "network_interfaces", "legacy_id", "TEXT");

    ok &= runStatements(db, {
        "CREATE TABLE IF NOT EXISTS network_ports("
        " id TEXT PRIMARY KEY,"
        " equipment_id TEXT NOT NULL,"
        " port TEXT,"
        " net_name TEXT,"
        " mac TEXT,"
        " notes TEXT,"
        " legacy_id TEXT,"
        " created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        " FOREIGN KEY(equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,"
        " UNIQUE(equipment_id, port))",

        "CREATE TABLE IF NOT EXISTS equipment_pci("
        " id TEXT PRIMARY KEY,"
        " equipment_id TEXT NOT NULL,"
        " name TEXT,"
        " serial_number TEXT,"
        " manufacturer_id TEXT,"
        " slot_number INTEGER,"
        " notes TEXT,"
        " legacy_id TEXT,"
        " created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        " FOREIGN KEY(equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,"
        " FOREIGN KEY(manufacturer_id) REFERENCES manufacturers(id) ON DELETE SET NULL)",

        "CREATE INDEX IF NOT EXISTS idx_components_equipment_type "
        "ON equipment_components(equipment_id, component_type)",
        "CREATE INDEX IF NOT EXISTS idx_network_ports_equipment "
        "ON network_ports(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_pci_equipment "
        "ON equipment_pci(equipment_id)"
    });

    return ok;
}

// ---------------------------------------------------------------------
// Миграция 7: поля связанных сущностей и индексы по equipment_id
// ---------------------------------------------------------------------
bool migrateTo7(DatabaseManager& db)
{
    bool ok = true;

    // --- notes (Zametki, ZAM_OTD) --------------------------------------
    ok &= addColumn(db, "notes", "number", "TEXT");
    ok &= addColumn(db, "notes", "author_role", "TEXT");
    ok &= addColumn(db, "notes", "department_id", "TEXT");
    ok &= addColumn(db, "notes", "level", "TEXT");
    ok &= addColumn(db, "notes", "vip", "TEXT");
    ok &= addColumn(db, "notes", "location_id", "TEXT");
    ok &= addColumn(db, "notes", "comp_name", "TEXT");
    ok &= addColumn(db, "notes", "place_text", "TEXT");
    ok &= addColumn(db, "notes", "legacy_id", "TEXT");

    // --- equipment_users (USER_COMP) -----------------------------------
    ok &= addColumn(db, "equipment_users", "login", "TEXT");
    ok &= addColumn(db, "equipment_users", "password_hash", "TEXT");
    ok &= addColumn(db, "equipment_users", "email_password", "TEXT");
    ok &= addColumn(db, "equipment_users", "icq", "TEXT");
    ok &= addColumn(db, "equipment_users", "jabber", "TEXT");
    ok &= addColumn(db, "equipment_users", "pdc", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment_users", "memo", "TEXT");
    ok &= addColumn(db, "equipment_users", "legacy_id", "TEXT");

    // --- software_installations (SOFT_INSTALL) -------------------------
    ok &= addColumn(db, "software_installations", "seat_number", "TEXT");
    ok &= addColumn(db, "software_installations", "software_type", "TEXT");
    ok &= addColumn(db, "software_installations", "license_type", "TEXT");
    ok &= addColumn(db, "software_installations", "license_key", "TEXT");
    ok &= addColumn(db, "software_installations", "license_end", "DATE");
    ok &= addColumn(db, "software_installations", "license_count", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "software_installations", "is_license_locked", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "software_installations", "is_manual", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "software_installations", "is_update", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "software_installations", "legacy_id", "TEXT");

    // --- repairs (Remont) ----------------------------------------------
    ok &= addColumn(db, "repairs", "comp_name", "TEXT");
    ok &= addColumn(db, "repairs", "place_text", "TEXT");
    ok &= addColumn(db, "repairs", "vip", "TEXT");
    ok &= addColumn(db, "repairs", "user_name", "TEXT");
    ok &= addColumn(db, "repairs", "garant_date", "DATE");
    ok &= addColumn(db, "repairs", "crit_rem", "TEXT");
    ok &= addColumn(db, "repairs", "prefix", "TEXT");
    ok &= addColumn(db, "repairs", "start_time", "TEXT");
    ok &= addColumn(db, "repairs", "stop_time", "TEXT");
    ok &= addColumn(db, "repairs", "request_time", "TEXT");
    ok &= addColumn(db, "repairs", "legacy_id", "TEXT");

    // --- guarantees (Garantia_sis / garant_comp) -----------------------
    ok &= addColumn(db, "guarantees", "component_type", "TEXT");
    ok &= addColumn(db, "guarantees", "legacy_id", "TEXT");

    // --- movements (dvig) ----------------------------------------------
    ok &= addColumn(db, "movements", "time", "TEXT");
    ok &= addColumn(db, "movements", "from_location_text", "TEXT");
    ok &= addColumn(db, "movements", "to_location_text", "TEXT");
    ok &= addColumn(db, "movements", "legacy_id", "TEXT");

    // --- cartridges (CARTRIDG) -----------------------------------------
    ok &= addColumn(db, "cartridges", "account_number", "TEXT");
    ok &= addColumn(db, "cartridges", "prefix", "INTEGER");
    ok &= addColumn(db, "cartridges", "need_refill", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "cartridges", "legacy_id", "TEXT");

    // --- maintenance_plan (TBL_PPR) ------------------------------------
    ok &= addColumn(db, "maintenance_plan", "tip_cab", "TEXT");
    ok &= addColumn(db, "maintenance_plan", "legacy_id", "TEXT");

    // --- cable_journal (TBL_NET_MAG) -----------------------------------
    ok &= addColumn(db, "cable_journal", "commutator_equipment_id", "TEXT");
    ok &= addColumn(db, "cable_journal", "svt_memo", "TEXT");
    ok &= addColumn(db, "cable_journal", "commutator_memo", "TEXT");
    ok &= addColumn(db, "cable_journal", "legacy_id", "TEXT");

    // --- locations (SES_Pass / OTD_O) ----------------------------------
    ok &= addColumn(db, "locations", "area", "REAL");
    ok &= addColumn(db, "locations", "height", "REAL");
    ok &= addColumn(db, "locations", "workplaces", "INTEGER");
    ok &= addColumn(db, "locations", "has_water_supply", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "locations", "has_sewer", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "locations", "finish_notes", "TEXT");
    ok &= addColumn(db, "locations", "furniture_notes", "TEXT");
    ok &= addColumn(db, "locations", "phone", "TEXT");
    ok &= addColumn(db, "locations", "responsible_id", "TEXT");
    ok &= addColumn(db, "locations", "legacy_id", "TEXT");

    ok &= runStatements(db, {
        "CREATE INDEX IF NOT EXISTS idx_notes_equipment ON notes(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_guarantees_equipment ON guarantees(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_software_equipment "
        "ON software_installations(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_repairs_equipment ON repairs(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_network_interfaces_equipment "
        "ON network_interfaces(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_maintenance_equipment ON maintenance(equipment_id)",
        "CREATE INDEX IF NOT EXISTS idx_equipment_users_equipment "
        "ON equipment_users(equipment_id)"
    });
    // Этап 20Г: индекс легаси-картриджей - только если таблица ещё жива.
    if (tableExists(db, "cartridges"))
        ok &= execSql(db, "CREATE INDEX IF NOT EXISTS idx_cartridges_equipment "
                          "ON cartridges(equipment_id)");

    return ok;
}

// ---------------------------------------------------------------------
// Полный набор представлений совместимости BKO (должен совпадать
// с набором CREATE VIEW в bko_compat_views.sql).
// `CREATE VIEW IF NOT EXISTS` не обновляет определение уже существующего
// представления, поэтому любое обновление вьюх - это DROP всех
// представлений и повторное выполнение скрипта bko_compat_views.sql.
// ---------------------------------------------------------------------
QStringList legacyCompatViewNames()
{
    return {
        "KOMPY", "SPR_PROIZV", "SPR_OTV", "SPR_USER", "SPR_KAB",
        "SPR_FILIAL", "SPR_OTD_FILIAL", "SPR_TIP", "SPR_OS", "SPR_PO",
        "SPR_TIP_PO", "SPR_Master", "SPR_Uroven", "SPR_MESTO", "SPR_POSTAV",
        "SPR_LIC", "SPR_OTHER", "SPR_CPU", "SPR_MB", "SPR_RAM",
        "SPR_HDD", "SPR_SVGA", "SPR_MONITOR", "SPR_PRINTER", "SPR_MFU",
        "SPR_SCANER", "SPR_NET", "SPR_NET_DEV", "SPR_IBP", "SPR_OPTICAL",
        "SPR_CASE", "SPR_BP", "SPR_KEYBOARD", "SPR_MOUSE", "SPR_SOUND",
        "SPR_CART", "dvig", "Remont", "CARTRIDG", "CARTRIDG_Z",
        "TBL_NET_MAG", "Sclad", "CONFIGURE", "T_User", "T_Log",
        // Этап 9А: USER_COMP / Zametki / гарантии / порты / СКС / ППР и др.
        "USER_COMP", "Zametki", "ZAM_OTD", "Garantia_sis", "garant_comp",
        "net_port", "remonty_plus", "CARTRIDG_D", "TBL_PPR", "SES_Pass",
        "OTD_O"
    };
}

/** DROP всех legacy-вьюх + пересоздание из bko_compat_views.sql. */
bool refreshCompatViews(DatabaseManager& db)
{
    const QStringList views = legacyCompatViewNames();

    QStringList drops;
    drops.reserve(views.size());
    for (const QString& v : views)
        drops << QStringLiteral("DROP VIEW IF EXISTS %1").arg(v);

    if (!runStatements(db, drops))
        return false;

    // Этап 18: представления совместимости лежат в коде (baseschema.h) -
    // SQL-файлы из ресурсов убраны.
    QString err;
    if (!db.executeScript(QString::fromUtf8(base_schema::compatViewsSql()), &err)) {
        qCritical() << "compat views: recreation failed:" << err;
        return false;
    }
    return true;
}

// Миграция 8: первичное пересоздание представлений совместимости.
bool migrateTo8(DatabaseManager& db)
{
    return refreshCompatViews(db);
}

// ---------------------------------------------------------------------
// Миграция 9: нормализация данных (идемпотентна)
// ---------------------------------------------------------------------
bool migrateTo9(DatabaseManager& db)
{
    QStringList statements;

    // Пустые строки в ключевых колонках equipment -> NULL.
    const QStringList textColumns = {
        "model", "inventory_number", "serial_number", "network_name", "alias",
        "os", "antivirus", "barcode", "purpose", "part_number"
    };
    for (const QString& col : textColumns) {
        statements << QStringLiteral(
            "UPDATE equipment SET %1 = NULLIF(TRIM(%1), '') "
            "WHERE %1 IS NOT NULL AND TRIM(%1) = ''").arg(col);
    }

    // Флаги: -1 / любое ненулевое -> 1, ноль -> 0.
    const QStringList boolColumns = {
        "is_written_off", "snmp_enabled", "is_off_balance", "is_not_working"
    };
    for (const QString& col : boolColumns) {
        statements << QStringLiteral(
            "UPDATE equipment SET %1 = CASE WHEN %1 <> 0 THEN 1 ELSE 0 END "
            "WHERE %1 IS NOT NULL").arg(col);
    }

    // Даты dd.MM.yyyy -> ISO (yyyy-mm-dd). GLOB намеренно строгий: если дата
    // хранится в ином/смешанном формате - не трогаем.
    auto isoDate = [](const QString& table, const QString& col) {
        return QStringLiteral(
            "UPDATE %1 SET %2 = substr(%2,7,4)||'-'||substr(%2,4,2)||'-'||substr(%2,1,2) "
            "WHERE %2 GLOB '[0-3][0-9].[0-1][0-9].[12][0-9][0-9][0-9]'")
            .arg(table, col);
    };

    const QList<QPair<QString, QStringList>> dateColumns = {
        {"equipment", {"invoice_date", "arrival_date", "purchase_date",
                       "write_off_date", "off_balance_date", "warranty_until",
                       "seal_date", "last_inventory_date", "bios_date"}},
        {"repairs", {"request_date", "close_date", "garant_date"}},
        {"movements", {"date"}},
        {"software_installations", {"install_date", "expire_date", "license_end"}},
        {"guarantees", {"start_date", "end_date"}}
    };
    for (const auto& entry : dateColumns) {
        for (const QString& col : entry.second)
            statements << isoDate(entry.first, col);
    }
    // Этап 20Г: нормализация дат картриджей - только если таблица ещё жива
    // (миграция 17 переносит receipt_date в zi_items.arrival_date).
    if (tableExists(db, "cartridges"))
        statements << isoDate("cartridges", "receipt_date");

    return runStatements(db, statements);
}

// ---------------------------------------------------------------------
// Миграция 10: реклассификация USB/PCI-комплектующих (спецификация §7.2).
// Ранние версии импорта писали USB (позиция 1) и PCI (позиция 2) как
// component_type='other'; теперь это собственные типы вкладок. Обновляются
// только строки импортированной техники ПК (category pc/server либо
// legacy_type_tag='PC') без характеристик (spec1..4 пусты).
// ---------------------------------------------------------------------
bool migrateTo10(DatabaseManager& db)
{
    const QStringList statements = {
        "UPDATE equipment_components SET component_type = 'usb' "
        " WHERE component_type = 'other' AND position = 1 "
        "   AND TRIM(COALESCE(spec1,'')) = '' "
        "   AND TRIM(COALESCE(spec2,'')) = '' "
        "   AND TRIM(COALESCE(spec3,'')) = '' "
        "   AND TRIM(COALESCE(spec4,'')) = '' "
        "   AND equipment_id IN "
        "     (SELECT id FROM equipment WHERE UPPER(COALESCE(category,'')) "
        "        IN ('PC','SERVER') OR UPPER(COALESCE(legacy_type_tag,'')) = 'PC')",

        "UPDATE equipment_components SET component_type = 'pci' "
        " WHERE component_type = 'other' AND position = 2 "
        "   AND TRIM(COALESCE(spec1,'')) = '' "
        "   AND TRIM(COALESCE(spec2,'')) = '' "
        "   AND TRIM(COALESCE(spec3,'')) = '' "
        "   AND TRIM(COALESCE(spec4,'')) = '' "
        "   AND equipment_id IN "
        "     (SELECT id FROM equipment WHERE UPPER(COALESCE(category,'')) "
        "        IN ('PC','SERVER') OR UPPER(COALESCE(legacy_type_tag,'')) = 'PC')"
    };

    return runStatements(db, statements);
}

// ---------------------------------------------------------------------
// Миграция 11 (этап 9А): обновление представлений совместимости BKO -
// дозаполнение вьюх bko_compat_views.sql (USER_COMP, Zametki, ZAM_OTD,
// Guarantia_sis, garant_comp, net_port, remonty_plus, CARTRIDG_D, TBL_PPR,
// SES_Pass, OTD_O) и обновление определений уже существующих вьюх
// (например, CARTRIDG_Z): DROP всех представлений + скрипт заново.
// ---------------------------------------------------------------------
bool migrateTo11(DatabaseManager& db)
{
    return refreshCompatViews(db);
}

// ---------------------------------------------------------------------
// Миграция 12 (этап 11Б): справочники СКС кабельного журнала.
// Диалог записи кабельного журнала (TBL_NET_MAG) загружает типы кабеля,
// категории и типы панелей из dictionaries(dict_type='cable' /
// 'cable_category' / 'cable_panel'). Для существующих баз сид идёт
// INSERT OR IGNORE - пользовательские записи не затрагиваются.
// ---------------------------------------------------------------------
bool migrateTo12(DatabaseManager& db)
{
    static const char* rows[] = {
        "30000000-0000-0000-0000-000000000011|cable|UTP",
        "30000000-0000-0000-0000-000000000012|cable|FTP",
        "30000000-0000-0000-0000-000000000013|cable|STP",
        "30000000-0000-0000-0000-000000000014|cable|оптика",
        "30000000-0000-0000-0000-000000000015|cable|витая пара",
        "30000000-0000-0000-0000-000000000016|cable|телефонный",
        "30000000-0000-0000-0000-000000000017|cable_category|Cat3",
        "30000000-0000-0000-0000-000000000018|cable_category|Cat5e",
        "30000000-0000-0000-0000-000000000019|cable_category|Cat6",
        "30000000-0000-0000-0000-00000000001a|cable_category|Cat6a",
        "30000000-0000-0000-0000-00000000001b|cable_category|оптика",
        "30000000-0000-0000-0000-00000000001c|cable_panel|патч-панель",
        "30000000-0000-0000-0000-00000000001d|cable_panel|кросс",
        "30000000-0000-0000-0000-00000000001e|cable_panel|розетка",
        "30000000-0000-0000-0000-00000000001f|cable_panel|магистраль"
    };

    for (const char* row : rows) {
        const QStringList p = QString::fromUtf8(row).split('|');
        if (p.size() != 3)
            continue;
        DbQuery q = db.exec(
            "INSERT OR IGNORE INTO dictionaries(id,dict_type,name) VALUES(?,?,?)",
            {p[0], p[1], p[2]});
        if (q.lastError().isValid())
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------
// Миграция 13 (этап 14Б): тип заявки (repairs.tip).
// Legacy frmService_add: поле cmbTip - справочник spr_tip_z (редактируемый,
// неизвестное значение добавляется в справочник автоматически). В VB тип
// заявки хранился в части строк сочетания крит_rem; в порту решено
// разделить: crit_rem - критичность (§17.2), tip - отдельное поле.
// Справочник значений - dictionaries(dict_type='tip'), сид уже заносится
// импортом (spr_tip_z), для новых значений - автодобавление в диалоге.
// ---------------------------------------------------------------------
bool migrateTo13(DatabaseManager& db)
{
    bool ok = true;
    ok &= addColumn(db, "repairs", "tip", "TEXT");
    if (ok)
        ok &= execSql(db, "CREATE INDEX IF NOT EXISTS idx_repairs_tip "
                          "ON repairs(tip)");
    return ok;
}

// Этап 20 (пп. 2): универсальный склад - ядро, портированное из программы
// ZIP (/home/alex/develop/ZIP/, SQLite). Таблицы с префиксом zi_ (в общей
// базе имена manufacturers/models уже заняты справочниками EA). Схема -
// байт-в-байт смысл оригинала: material_types / manufacturers / models /
// inventory(status) / write_off_history; отличие - zi_write_offs.equipment_id:
// выдача единицы склада может быть привязана к объекту учёта.
bool migrateTo14(DatabaseManager& db)
{
    bool ok = true;

    // Справочники: типы материалов и производители (как в ZIP).
    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_material_types ("
        "id   INTEGER PRIMARY KEY AUTOINCREMENT, "
        "name TEXT UNIQUE NOT NULL)");
    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_manufacturers ("
        "id   INTEGER PRIMARY KEY AUTOINCREMENT, "
        "name TEXT UNIQUE NOT NULL)");

    // Модели = тип + производитель + имя (UNIQUE-тройка, как в ZIP).
    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_models ("
        "id                INTEGER PRIMARY KEY AUTOINCREMENT, "
        "material_type_id  INTEGER NOT NULL, "
        "manufacturer_id   INTEGER NOT NULL, "
        "name              TEXT NOT NULL, "
        "UNIQUE(material_type_id, manufacturer_id, name), "
        "FOREIGN KEY (material_type_id) REFERENCES zi_material_types(id), "
        "FOREIGN KEY (manufacturer_id)  REFERENCES zi_manufacturers(id))");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_models_composite "
        "ON zi_models(material_type_id, manufacturer_id)");

    // Единицы склада (порт inventory; UNIQUE с serial снят, как в ZIP).
    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_items ("
        "id                INTEGER PRIMARY KEY AUTOINCREMENT, "
        "material_type_id  INTEGER NOT NULL, "
        "manufacturer_id   INTEGER NOT NULL, "
        "model_id          INTEGER NOT NULL, "
        "part_number       TEXT, "
        "serial_number     TEXT, "
        "capacity          TEXT, "
        "interface_type    TEXT, "
        "notes             TEXT, "
        "arrival_date      DATE NOT NULL, "
        "invoice_number    TEXT, "
        "created_at        TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
        "updated_at        TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
        "status            TEXT DEFAULT 'available', "
        "FOREIGN KEY (material_type_id) REFERENCES zi_material_types(id), "
        "FOREIGN KEY (manufacturer_id)  REFERENCES zi_manufacturers(id), "
        "FOREIGN KEY (model_id)         REFERENCES zi_models(id))");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_items_serial      ON zi_items(serial_number)");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_items_part_number ON zi_items(part_number)");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_items_arrival     ON zi_items(arrival_date)");

    // История выдач/списаний. equipment_id ≠ оригинала: ссылка на объект
    // учёта (вида 'выдать на технику'); при удалении техники ссылка
    // очищается, история выдачи остаётся.
    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_write_offs ("
        "id            INTEGER PRIMARY KEY AUTOINCREMENT, "
        "item_id       INTEGER NOT NULL, "
        "issued_to     TEXT NOT NULL, "
        "issue_date    DATE NOT NULL, "
        "comments      TEXT, "
        "equipment_id  TEXT, "
        "created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
        "FOREIGN KEY (item_id)      REFERENCES zi_items(id) ON DELETE CASCADE, "
        "FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE SET NULL)");

    // Сид: стандартные справочники ZIP - только в пустые таблицы.
    const int types = scalarCount(db, "SELECT COUNT(*) FROM zi_material_types");
    if (types == 0)
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_material_types(name) VALUES "
            "('Блок питания'), ('Жесткий диск'), ('SSD накопитель'), "
            "('Оперативная память'), ('Материнская плата'), ('Процессор'), "
            "('Видеокарта'), ('Кулер'), ('Корпус'), ('Монитор'), "
            "('Клавиатура'), ('Мышь'), ('Сетевая карта'), ('Звуковая карта'), "
            "('Источник бесперебойного питания'), ('Кабель'), ('Разветвитель'), "
            "('Контроллер'), ('Адаптер'), ('Оптический привод'), "
            "('Вентилятор'), ('Термопаста')");
    const int firms = scalarCount(db, "SELECT COUNT(*) FROM zi_manufacturers");
    if (firms == 0)
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_manufacturers(name) VALUES "
            "('Intel'), ('AMD'), ('ASUS'), ('Gigabyte'), ('MSI'), ('ASRock'), "
            "('Seagate'), ('Western Digital'), ('Toshiba'), ('Hitachi'), "
            "('Kingston'), ('Crucial'), ('Samsung'), ('Corsair'), ('ADATA'), "
            "('Thermaltake'), ('Cooler Master'), ('Deepcool'), ('Noctua'), "
            "('Acer'), ('Dell'), ('HP'), ('Lenovo'), ('BenQ'), "
            "('Logitech'), ('Microsoft'), ('Razer'), ('SteelSeries'), "
            "('D-Link'), ('TP-Link'), ('Cisco'), ('Synology'), ('QNAP')");

    return ok;
}

// Этап 20В (отправка устройств/комплектующих на склад): исходная
// карточка для позиции склада. equipment_id - id строки equipment
// (устройство) либо equipment_components (комплектующее), отправленного
// на склад; NULL для обычных приходов. FK не добавляется ALTER'ом -
// целостность контролируется приложением (см. zipstore::send…ToStore).
bool migrateTo16(DatabaseManager& db)
{
    bool ok = true;
    ok &= addColumn(db, "zi_items", "equipment_id", "TEXT");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_items_equipment "
        "ON zi_items(equipment_id)");
    return ok;
}

// Этап 20Б (пп. 2): учёт картриджей в складе (порт/развитие модуля
// 'учёт картриджей'):
//   • zi_cartridge_models - справочник моделей картриджей (цвет, ресурс,
//     заправляемость);
//   • zi_printer_cartridges - жёсткая привязка 'модель устройства печати
//     -> модели картриджей' (совместимость, задание пп. 2);
//   • zi_cartridge_ledger - движения по модели: приход / расход (только
//     на устройство учёта) / заправка; отчёты Приход\Расход\Заправка
//     за месяц / квартал / год строятся по журналу (пользователь пп. 2).
bool migrateTo15(DatabaseManager& db)
{
    bool ok = true;

    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_cartridge_models ("
        "id              INTEGER PRIMARY KEY AUTOINCREMENT, "
        "manufacturer    TEXT, "
        "name            TEXT UNIQUE NOT NULL, "
        "color           TEXT DEFAULT 'black', "
        "yield_pages     INTEGER DEFAULT 0, "
        "is_refillable   INTEGER DEFAULT 1, "
        "notes           TEXT, "
        "created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP)");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_cm_name "
        "ON zi_cartridge_models(name)");

    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_printer_cartridges ("
        "id                 INTEGER PRIMARY KEY AUTOINCREMENT, "
        "printer_model      TEXT NOT NULL, "
        "cartridge_model_id INTEGER NOT NULL, "
        "UNIQUE(printer_model, cartridge_model_id), "
        "FOREIGN KEY (cartridge_model_id) "
        "  REFERENCES zi_cartridge_models(id) ON DELETE CASCADE)");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_pc_printer "
        "ON zi_printer_cartridges(printer_model)");

    ok &= execSql(db,
        "CREATE TABLE IF NOT EXISTS zi_cartridge_ledger ("
        "id                 INTEGER PRIMARY KEY AUTOINCREMENT, "
        "cartridge_model_id INTEGER NOT NULL, "
        "operation          TEXT NOT NULL "
        "  CHECK (operation IN ('receipt','issue','refill')), "
        "qty                INTEGER NOT NULL DEFAULT 1, "
        "d_date             DATE NOT NULL, "
        "equipment_id       TEXT, "
        "comments           TEXT, "
        "created_at         TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
        "FOREIGN KEY (cartridge_model_id) "
        "  REFERENCES zi_cartridge_models(id) ON DELETE CASCADE, "
        "FOREIGN KEY (equipment_id) REFERENCES equipment(id) "
        "  ON DELETE SET NULL)");
    ok &= execSql(db,
        "CREATE INDEX IF NOT EXISTS idx_zi_cl_model_date "
        "ON zi_cartridge_ledger(cartridge_model_id, d_date)");

    return ok;
}

// Этап 20Г / 21 п.7: старый склад и учёт картриджей заменены универсальным
// складом ЗИП. Перенос данных:
//   • cartridges -> zi_cartridge_models (справочник моделей) + zi_items
//     (единицы с серийниками; расход -> zi_write_offs с equipment_id);
//   • cartridge_refills -> zi_cartridge_ledger (операция 'refill');
//   • warehouse_items -> zi_items (состав из категории; количество/
//     цена/мин. остаток сохраняются в notes);
//   • cartridge_movements (перемещения между кабинетами) в новую модель
//     не переносятся: склад ЗИП оперирует приходом/расходом/заправкой.
// Затем удаляются legacy-таблицы cartridges, cartridge_refills,
// cartridge_movements, warehouse_items, warehouse_requests,
// warehouse_request_lines, acts (акты-требования не востребованы) и
// легаси-представления CARTRIDG / CARTRIDG_Z / Sclad.
bool migrateTo17(DatabaseManager& db)
{
    bool ok = true;

    // Перенос выполняется только если легаси-таблица есть (на свежих БД
    // её нет - сносить нечего, справочники ЗИП уже сидированы).
    const bool hasCartridges = tableExists(db, "cartridges");
    const bool hasRefills    = tableExists(db, "cartridge_refills");
    const bool hasWarehouse  = tableExists(db, "warehouse_items");

    // ---- Тип материала 'Картридж' ---------------------------------------
    if (hasCartridges)
        ok &= execSql(db, "INSERT OR IGNORE INTO zi_material_types(name) "
                          "VALUES ('Картридж')");

    // ---- Производители из старых таблиц ------------------
    if (hasCartridges)
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_manufacturers(name) "
            "SELECT DISTINCT COALESCE(NULLIF(m.name, ''), 'Не указан') "
            "FROM cartridges c LEFT JOIN manufacturers m ON m.id = c.manufacturer_id");
    if (hasWarehouse)
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_manufacturers(name) "
            "SELECT DISTINCT COALESCE(NULLIF(m.name, ''), 'Не указан') "
            "FROM warehouse_items w LEFT JOIN manufacturers m ON m.id = w.manufacturer_id");
    ok &= execSql(db,
        "INSERT OR IGNORE INTO zi_manufacturers(name) VALUES ('Не указан')");

    // ---- Справочник моделей картриджей -----------------------------------
    if (hasCartridges)
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_cartridge_models"
            "(manufacturer, name, color, yield_pages, is_refillable, notes) "
            "SELECT DISTINCT COALESCE(m.name, ''), TRIM(c.model), "
            "       CASE WHEN COALESCE(c.color, '') = '' THEN 'black' "
            "            ELSE LOWER(c.color) END, "
            "       COALESCE(c.yield_pages, 0), "
            "       CASE WHEN COALESCE(c.is_refillable, 1) = 0 THEN 0 ELSE 1 END, "
            "       'импорт из BKO (миграция 17)' "
            "FROM cartridges c LEFT JOIN manufacturers m ON m.id = c.manufacturer_id "
            "WHERE COALESCE(TRIM(c.model), '') <> ''");

    // ---- Заправки -> журнал картриджей ------------------------------------
    if (hasRefills && hasCartridges)
        ok &= execSql(db,
            "INSERT INTO zi_cartridge_ledger"
            "(cartridge_model_id, operation, qty, d_date, equipment_id, comments) "
            "SELECT cm.id, 'refill', 1, COALESCE(r.date, CURRENT_DATE), "
            "       c.equipment_id, "
            "       TRIM(COALESCE(r.number, '') || ' ' || "
            "            COALESCE(r.act_number, '') || ' ' || "
            "            CASE WHEN COALESCE(r.cost, 0) > 0 "
            "                 THEN 'сумма ' || r.cost ELSE '' END || ' ' || "
            "            COALESCE(r.notes, '')) "
            "FROM cartridge_refills r "
            "JOIN cartridges c ON c.id = r.cartridge_id "
            "JOIN zi_cartridge_models cm ON cm.name = TRIM(c.model) "
            "WHERE COALESCE(TRIM(c.model), '') <> ''");

    // ---- Единицы картриджей -> zi_items ------------------------------------
    if (hasCartridges) {
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_models(material_type_id, manufacturer_id, name) "
            "SELECT mt.id, zm.id, "
            "       COALESCE(NULLIF(TRIM(c.model), ''), NULLIF(c.serial_number, ''), "
            "                '(без модели)') "
            "FROM cartridges c "
            "JOIN zi_material_types mt ON mt.name = 'Картридж' "
            "LEFT JOIN manufacturers m ON m.id = c.manufacturer_id "
            "LEFT JOIN zi_manufacturers zm "
            "       ON zm.name = COALESCE(NULLIF(m.name, ''), 'Не указан')");
        ok &= execSql(db,
            "INSERT INTO zi_items(material_type_id, manufacturer_id, model_id, "
            "        part_number, serial_number, capacity, interface_type, "
            "        notes, arrival_date, invoice_number, status) "
            "SELECT mt.id, zm.id, zm2.id, "
            "       NULL, c.serial_number, NULL, NULL, "
            "       'Импорт BKO, картридж #' || c.id "
            "         || CASE WHEN COALESCE(c.notes, '') <> '' "
            "                 THEN '; ' || c.notes ELSE '' END "
            "         || CASE WHEN COALESCE(c.pages_printed, 0) > 0 "
            "                 THEN '; напечатано ' || c.pages_printed ELSE '' END "
            "         || CASE WHEN COALESCE(c.refill_count, 0) > 0 "
            "                 THEN '; заправок ' || c.refill_count ELSE '' END "
            "         || CASE WHEN COALESCE(c.price, 0) > 0 "
            "                 THEN '; цена ' || c.price ELSE '' END "
            "         || CASE WHEN COALESCE(c.account_number, '') <> '' "
            "                 THEN '; счёт ' || c.account_number ELSE '' END, "
            "       COALESCE(c.receipt_date, CURRENT_DATE), c.invoice_number, "
            "       CASE WHEN c.status = 'written_off' THEN 'written_off' "
            "            WHEN COALESCE(c.equipment_id, '') <> '' THEN 'written_off' "
            "            ELSE 'available' END "
            "FROM cartridges c "
            "JOIN zi_material_types mt ON mt.name = 'Картридж' "
            "LEFT JOIN manufacturers m ON m.id = c.manufacturer_id "
            "LEFT JOIN zi_manufacturers zm "
            "       ON zm.name = COALESCE(NULLIF(m.name, ''), 'Не указан') "
            "LEFT JOIN zi_models zm2 ON zm2.material_type_id = mt.id "
            "       AND zm2.manufacturer_id = zm.id "
            "       AND zm2.name = COALESCE(NULLIF(TRIM(c.model), ''), "
            "                                NULLIF(c.serial_number, ''), "
            "                                '(без модели)')");

        // Расход установленных картриджей - история выдачи на технику.
        ok &= execSql(db,
            "INSERT INTO zi_write_offs(item_id, issued_to, issue_date, "
            "comments, equipment_id) "
            "SELECT i.id, 'импорт BKO', COALESCE(c.receipt_date, CURRENT_DATE), "
            "       'Картридж установлен в устройство (миграция 17)', c.equipment_id "
            "FROM cartridges c "
            "JOIN zi_items i ON i.notes LIKE 'Импорт BKO, картридж #' || c.id || '%' "
            "WHERE c.status <> 'written_off' "
            "  AND COALESCE(c.equipment_id, '') <> ''");
    }

    // ---- Старый склад (warehouse_items) -> zi_items ------------------------
    if (hasWarehouse) {
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_material_types(name) "
            "SELECT DISTINCT COALESCE(NULLIF(TRIM(w.category), ''), 'Прочее') "
            "FROM warehouse_items w");
        ok &= execSql(db,
            "INSERT OR IGNORE INTO zi_models(material_type_id, manufacturer_id, name) "
            "SELECT mt.id, zm.id, "
            "       COALESCE(NULLIF(TRIM(w.model), ''), NULLIF(w.name, ''), "
            "                '(без названия)') "
            "FROM warehouse_items w "
            "JOIN zi_material_types mt "
            "     ON mt.name = COALESCE(NULLIF(TRIM(w.category), ''), 'Прочее') "
            "LEFT JOIN manufacturers m ON m.id = w.manufacturer_id "
            "LEFT JOIN zi_manufacturers zm "
            "       ON zm.name = COALESCE(NULLIF(m.name, ''), 'Не указан')");
        ok &= execSql(db,
            "INSERT INTO zi_items(material_type_id, manufacturer_id, model_id, "
            "        part_number, serial_number, capacity, interface_type, "
            "        notes, arrival_date, invoice_number, status) "
            "SELECT mt.id, zm.id, zm2.id, "
            "       NULL, w.serial_number, NULL, NULL, "
            "       'Импорт BKO, склад #' || w.id "
            "         || CASE WHEN COALESCE(w.name, '') <> '' "
            "                 THEN '; наименование ' || w.name ELSE '' END "
            "         || CASE WHEN COALESCE(w.quantity, 0) <> 1 "
            "                 THEN '; количество ' || w.quantity ELSE '' END "
            "         || CASE WHEN COALESCE(w.unit, '') <> '' AND w.unit <> 'шт' "
            "                 THEN '; ед. ' || w.unit ELSE '' END "
            "         || CASE WHEN COALESCE(w.min_quantity, 0) > 0 "
            "                 THEN '; мин. остаток ' || w.min_quantity ELSE '' END "
            "         || CASE WHEN COALESCE(w.price, 0) > 0 "
            "                 THEN '; цена ' || w.price ELSE '' END "
            "         || CASE WHEN COALESCE(w.notes, '') <> '' "
            "                 THEN '; ' || w.notes ELSE '' END, "
            "       COALESCE(w.receipt_date, CURRENT_DATE), w.invoice_number, "
            "       'available' "
            "FROM warehouse_items w "
            "JOIN zi_material_types mt "
            "     ON mt.name = COALESCE(NULLIF(TRIM(w.category), ''), 'Прочее') "
            "LEFT JOIN manufacturers m ON m.id = w.manufacturer_id "
            "LEFT JOIN zi_manufacturers zm "
            "       ON zm.name = COALESCE(NULLIF(m.name, ''), 'Не указан') "
            "LEFT JOIN zi_models zm2 ON zm2.material_type_id = mt.id "
            "       AND zm2.manufacturer_id = zm.id "
            "       AND zm2.name = COALESCE(NULLIF(TRIM(w.model), ''), "
            "                                NULLIF(w.name, ''), '(без названия)')");
    }

    // ---- Снос легаси-объектов ---------------------------------------------
    ok &= execSql(db, "DROP VIEW IF EXISTS CARTRIDG");
    ok &= execSql(db, "DROP VIEW IF EXISTS CARTRIDG_Z");
    ok &= execSql(db, "DROP VIEW IF EXISTS Sclad");
    ok &= execSql(db, "DROP TABLE IF EXISTS cartridge_movements");
    ok &= execSql(db, "DROP TABLE IF EXISTS cartridge_refills");
    ok &= execSql(db, "DROP TABLE IF EXISTS cartridges");
    ok &= execSql(db, "DROP TABLE IF EXISTS warehouse_requests");
    ok &= execSql(db, "DROP TABLE IF EXISTS warehouse_request_lines");
    ok &= execSql(db, "DROP TABLE IF EXISTS warehouse_items");
    ok &= execSql(db, "DROP TABLE IF EXISTS acts");

    return ok;
}

// ---------------------------------------------------------------------
// Миграция 18 (этап 21, доработки): дата планового ТО в плане ППР и
// тип картриджа в справочнике моделей.
//  - maintenance_plan.plan_date - конкретная дата ТО (п.3: в отчёте
//    должны быть даты, а не кварталы; kvartal/year остаются для
//    группировки и легаси-отчётов);
//  - zi_cartridge_models.cartridge_type - тип картриджа (лазерный/
//    струйный/…) из формы редактирования модели.
// Обратная заливка plan_date из notes ('Дата ТО: dd.MM.yyyy', этап 21 п.8
// писал дату только туда).
bool migrateTo18(DatabaseManager& db)
{
    bool ok = true;
    ok &= addColumn(db, "maintenance_plan", "plan_date", "DATE");
    ok &= addColumn(db, "zi_cartridge_models", "cartridge_type", "TEXT");

    // Восстановление дат из notes для планов, добавленных в п.8.
    DbQuery q = db.exec(QStringLiteral(
        "SELECT id, notes FROM maintenance_plan "
        "WHERE COALESCE(plan_date, '') = '' "
        "  AND COALESCE(notes, '') LIKE 'Дата ТО: %'"));
    while (ok && q.next()) {
        const QString notes = q.value(1).toString();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QDate d = QDate::fromString(
            notes.mid(QStringLiteral("Дата ТО: ").size()).trimmed(),
            QStringLiteral("dd.MM.yyyy"));
#else
        const QDate d = QDate::fromString(
            notes.mid(QString::fromUtf8("Дата ТО: ").size()).trimmed(),
            QStringLiteral("dd.MM.yyyy"));
#endif
        if (d.isValid())
            ok &= execSql(db, QStringLiteral(
                "UPDATE maintenance_plan SET plan_date = '%1' WHERE id = '%2'")
                .arg(d.toString(Qt::ISODate), q.value(0).toString()));
    }

    return ok;
}

/**
 * v19: правка данных журнала картриджей - избавление от 'возвратов
 * сверх установленного' (остаток старой ошибки: возврат не был
 * ограничен числом установленных, накопились приходы-возвраты
 * с устройством, которых физически не было).
 *
 * Хронологический проход по каждой паре (модель картриджа,
 * устройство): расход растит счётчик установки, приход с устройством
 * (возврат) снижает не более счётчика; лишняя часть возврата
 * вырезается полностью. Идемпотентно: повторный прогон ничего
 * не меняет.
 */
bool migrateTo19(DatabaseManager& db)
{
    bool ok = true;

    DbQuery pairs = db.exec(QStringLiteral(
        "SELECT DISTINCT cartridge_model_id, equipment_id "
        "FROM zi_cartridge_ledger "
        "WHERE equipment_id IS NOT NULL AND equipment_id <> ''"));
    while (ok && pairs.next()) {
        const int modelId = pairs.value(0).toInt();
        const QString equipId = pairs.value(1).toString();

        DbQuery rows = db.exec(QStringLiteral(
            "SELECT id, operation, qty "
            "FROM zi_cartridge_ledger "
            "WHERE cartridge_model_id = ? AND equipment_id = ? "
            "ORDER BY id"), { QVariant(modelId), QVariant(equipId) });
        int running = 0;
        while (ok && rows.next()) {
            const int    id   = rows.value(0).toInt();
            const QString op  = rows.value(1).toString();
            const int    qty  = rows.value(2).toInt();
            if (op == QLatin1String("issue")) {
                running += qty;
                continue;
            }
            if (op != QLatin1String("receipt"))
                continue;   // заправка установку не меняет
            const int allowed = qBound(0, running, qty);
            running -= allowed;
            if (allowed == qty)
                continue;
            // Возврата такого объёма не было: сначала на складе
            // возвращаемого не было, потом ушли лишние единицы.
            if (allowed == 0)
                ok &= execSql(db, QStringLiteral(
                    "DELETE FROM zi_cartridge_ledger WHERE id = %1")
                    .arg(id));
            else
                ok &= execSql(db, QStringLiteral(
                    "UPDATE zi_cartridge_ledger SET qty = %1 "
                    "WHERE id = %2").arg(allowed).arg(id));
        }
    }

    return ok;
}

/** Этап 22 (багрепорт №10 п.1): сканер - НЕ печатающее устройство.
 *  В живых БД строки типов 'Сканер'/'SCANER' несли category='printer'
 *  (эпоха старого сида), из-за чего карточка сканера открывалась как
 *  принтер (картриджи, счётчики страниц). Эталонный сид baseschema при
 *  этом даёт 'scaner' - выравниваем живые данные. */
bool migrateTo20(DatabaseManager& db)
{
    bool ok = true;

    // Именованные типы (русская карточка) + легаси-тип SCANER. Только
    // взаимно согласованное исправление: printer -> scaner у сканеров.
    ok = execSql(db, QStringLiteral(
        "UPDATE equipment_types "
        "SET category = 'scaner' "
        "WHERE name IN ('Сканер', 'SCANER') "
        "  AND LOWER(COALESCE(category, '')) = 'printer'"));

    return ok;
}

/** Этап 18: класс-справочники моделей
 *  техники - printer/mfu/kopir/scaner/monitor/ibp/…/mb/cpu/….
 *  Базы, созданные до появления этих сидов (например basekomp.db),
 *  не получали каталог из справочников (свежий сид заливается только
 *  на пустом файле). Заливаем 'затравку' из легаси-импорта BKO:
 *  каждая строка защищена NOT EXISTS по (dict_type, name) - дубликаты
 *  исключены, записи пользователя не тронуты.
 *
 *  Батч из ~850 инструкций через DbQuery::exec целиком не проходит
 *  ('No query Unable to fetch row') - режем по инструкциям через
 *  executeScript (кавычки/комментарии, как у сидов). */
bool migrateTo21(DatabaseManager& db)
{
    QString err;
    if (!db.executeScript(base_schema::classDictSql(), &err)) {
        qCritical() << "Migration 21: classDictSql error:" << err;
        return false;
    }
    return true;
}

/** Обратная связь пользователя: в редакторе справочников должен остаться
 *  один раздел 'Универсальные справочники' (группа 'Комплектующие'
 *  убрана как дублирующая). Чтобы модели комплектующих были видны и
 *  редактируемы в универсальных справочниках, переносим (копируем)
 *  их из component_models в dictionaries по соответствию кода
 *  компонента и dict_type (storage->hdd, gpu->svga, motherboard->mb,
 *  network->net, ups->ibp, scanner->scaner, network_device->dev_net;
 *  psu/case/cardreader/pci - собственные коды; FDD удалён как устаревший). Каждая строка
 *  защищена NOT EXISTS по (dict_type, name) - идемпотентно, записи
 *  пользователя не дублируются. component_models остаётся
 *  структурированным хранилищем характеристик для диалога компонентов. */
bool migrateTo22(DatabaseManager& db)
{
    static const QPair<QString, QString> map[] = {
        {"cpu", "cpu"},           {"ram", "ram"},
        {"storage", "hdd"},       {"gpu", "svga"},
        {"motherboard", "mb"},    {"psu", "psu"},
        {"case", "case"},         {"optical", "optical"},
        {"sound", "sound"},       {"network", "net"},
        {"cardreader", "cardreader"},
        {"modem", "modem"},       {"usb", "usb"},
        {"pci", "pci"},           {"monitor", "monitor"},
        {"keyboard", "keyboard"}, {"mouse", "mouse"},
        {"printer", "printer"},   {"scanner", "scaner"},
        {"ups", "ibp"},           {"other", "other"},
        {"network_device", "dev_net"}
    };

    bool ok = true;
    for (const QPair<QString, QString>& pair : map) {
        const QString& componentType = pair.first;
        const QString& dictType = pair.second;
        DbQuery q = db.exec(QStringLiteral(
            "SELECT cm.name, COALESCE(m.name, ''), COALESCE(cm.notes, '') "
            "FROM component_models cm "
            "LEFT JOIN manufacturers m ON m.id = cm.manufacturer_id "
            "WHERE cm.component_type = ? "
            "  AND COALESCE(TRIM(cm.name), '') <> '' "
            "  AND NOT EXISTS (SELECT 1 FROM dictionaries d "
            "                  WHERE d.dict_type = ? "
            "                    AND d.name = cm.name COLLATE NOCASE)"),
            { componentType, dictType });
        if (q.lastError().isValid()) {
            qCritical() << "Migration 22: select component_models error:"
                        << q.lastError().text();
            return false;
        }
        while (ok && q.next()) {
            ok &= execSql(db, QStringLiteral(
                "INSERT INTO dictionaries "
                "(id, dict_type, name, proizv, prim, is_archived) "
                "VALUES (?, ?, ?, ?, ?, 0)"),
                { DatabaseManager::generateUuid(), dictType,
                  q.value(0).toString().trimmed(),
                  q.value(1).toString(), q.value(2).toString() });
        }
    }
    return ok;
}

/** Обратная связь: миграция 3 на свежесозданных базах дублировала
 *  базовые записи универсальных справочников (INSERT OR IGNORE
 *  защищал только от коллизии id, а сид заносит те же имена с другими
 *  id - 11 дублей: tip ×3, os ×4, uroven ×4). Вставка в m3 теперь
 *  гвардится NOT EXISTS, здесь же чистим уже созданные базы:
 *  1) дубли внутри одного dict_type (оставляем самую старую строку);
 *  2) tip_po-дубли software_type и lic-дубли license_type (алиасные
 *     пары - одна сущность; canonical остаётся);
 *  3) maintenance_type переносится в читаемый модулями tip_to
 *     (читателей maintenance_type нет), совпадающие по имени строки
 *     с tip_to удаляются. Идемпотентно. */
bool migrateTo23(DatabaseManager& db)
{
    bool ok = true;

    // 1) дубли (dict_type, name) - оставляем строку с меньшим rowid.
    ok &= execSql(db, QStringLiteral(
        "DELETE FROM dictionaries WHERE EXISTS ("
        "  SELECT 1 FROM dictionaries d2"
        "  WHERE d2.dict_type = dictionaries.dict_type"
        "    AND d2.name = dictionaries.name COLLATE NOCASE"
        "    AND d2.rowid < dictionaries.rowid)"));

    // 2) алиасные пары: canonical уже содержит имя - алиасный дубль лишний.
    ok &= execSql(db, QStringLiteral(
        "DELETE FROM dictionaries WHERE dict_type = 'tip_po' AND EXISTS ("
        "  SELECT 1 FROM dictionaries d2 WHERE d2.dict_type = 'software_type'"
        "    AND d2.name = dictionaries.name COLLATE NOCASE)"));
    ok &= execSql(db, QStringLiteral(
        "DELETE FROM dictionaries WHERE dict_type = 'lic' AND EXISTS ("
        "  SELECT 1 FROM dictionaries d2 WHERE d2.dict_type = 'license_type'"
        "    AND d2.name = dictionaries.name COLLATE NOCASE)"));

    // 3) maintenance_type -> tip_to: неповторяющиеся имена переносятся,
    //    дубли tip_to удаляются.
    ok &= execSql(db, QStringLiteral(
        "UPDATE dictionaries SET dict_type = 'tip_to' "
        "WHERE dict_type = 'maintenance_type' AND NOT EXISTS ("
        "  SELECT 1 FROM dictionaries d2 WHERE d2.dict_type = 'tip_to'"
        "    AND d2.name = dictionaries.name COLLATE NOCASE)"));
    ok &= execSql(db, QStringLiteral(
        "DELETE FROM dictionaries WHERE dict_type = 'maintenance_type'"));

    return ok;
}

/**
 * v24: 'stage 26: retype detached peripherals'.
 *
 * Операция 'Отделить периферию' (Re_PRN, этап 4/21) подбирала тип
 * техники ребёнку по legacy-тегу (KEYB/MOUSE/…) с откатом на категорию:
 * имени 'KEYB' в справочнике equipment_types нет, а первым типом
 * категории peripheral по sort_order является 'Телефон' - отсоединённые
 * клавиатуры/мыши/звуковые карты получали тип 'Телефон'.
 *
 * Новая парадигма: канонический словарь equipment_types
 * (KEYB -> 'Клавиатура', MOUSE -> 'Мышь', SOUND -> 'Прочее оборудование'),
 * legacy-тег сохраняется в legacy_type_tag. Ремонт касается только
 * записей-детей, созданных split (у них проставлен legacy_type_tag),
 * чей тип - 'Телефон' либо не задан; тип, исправленный вручную,
 * не перетирается.
 */
bool migrateTo24(DatabaseManager& db)
{
    bool ok = true;

    struct Retype {
        const char* tag;       // legacy_type_tag, проставленный split
        const char* typeName;  // каноническое имя типа в equipment_types
        const char* category;  // категория канонического типа
    };
    const Retype fixes[] = {
        { "KEYB",  "Клавиатура",          "peripheral" },
        { "MOUSE", "Мышь",                "peripheral" },
        { "SOUND", "Прочее оборудование", "other"       },
    };

    for (const Retype& fix : fixes) {
        ok &= execSql(db, QStringLiteral(
            "UPDATE equipment SET "
            "  type_id = (SELECT t.id FROM equipment_types t "
            "             WHERE t.name = '%1' COLLATE NOCASE "
            "             ORDER BY t.sort_order LIMIT 1), "
            "  category = '%2', updated_at = CURRENT_TIMESTAMP "
            "WHERE legacy_type_tag = '%3' COLLATE NOCASE "
            "  AND (type_id IS NULL OR type_id = ("
            "        SELECT t.id FROM equipment_types t "
            "        WHERE t.name = 'Телефон' COLLATE NOCASE "
            "        ORDER BY t.sort_order LIMIT 1)) "
            "  AND EXISTS (SELECT 1 FROM equipment_types t "
            "              WHERE t.name = '%1' COLLATE NOCASE)")
            .arg(QString::fromUtf8(fix.typeName),
                 QString::fromUtf8(fix.category),
                 QString::fromUtf8(fix.tag)));
    }

    return ok;
}

/**
 * v25: 'stage 27: seed "Прочее оборудование" dictionary'.
 *
 * Справочные строки доставляются в СУЩЕСТВУЮЩИЕ базы только миграциями
 * (seedSql() выполняется только на свежесозданной БД - данные не должны
 * возвращаться после удаления пользователем). Сид эталона уже содержит
 * примеры (baseschema.cpp); здесь - те же строки с гвардой
 * (dict_type, name) для живых баз. Тип 'Прочее оборудование' (…0010)
 * обслуживается справочником 'other' через dictmodels::codeForTypeName.
 */
bool migrateTo25(DatabaseManager& db)
{
    struct SeedRow {
        const char* name;  // название модели/класса устройства
    };
    const SeedRow rows[] = {
        { "Ленточная библиотека" },
        { "Преобразователь интерфейсов" },
        { "Контроллер" },
    };

    bool ok = true;
    for (const SeedRow& row : rows) {
        ok &= execSql(db, QStringLiteral(
            "INSERT INTO dictionaries(id, dict_type, name, is_archived) "
            "SELECT '%1', 'other', '%2', 0 "
            "WHERE NOT EXISTS (SELECT 1 FROM dictionaries "
            "                  WHERE dict_type = 'other' "
            "                    AND name = '%2' COLLATE NOCASE)")
            .arg(DatabaseManager::generateUuid(),
                 QString::fromUtf8(row.name)));
    }
    return ok;
}

/**
 * v26: 'обратная связь: IP сетевого адаптера - в spec2, не в notes'.
 *
 * В редакторе компонентов поле 'Скорость' сетевого адаптера заменено
 * на 'IP-адрес' (spec2), а импорт AIDA записывает IP туда же.
 * Переносим ранее импортированные адреса из авторских заметок
 * 'IP: x.x.x.x' в spec2; заметка после переноса очищается.
 */
bool migrateTo26(DatabaseManager& db)
{
    return execSql(db, QStringLiteral(
        "UPDATE equipment_components "
        "SET spec2 = TRIM(SUBSTR(notes, 5)), notes = NULL "
        "WHERE component_type = 'network' "
        "  AND notes LIKE 'IP: %' "
        "  AND (spec2 IS NULL OR spec2 = '')"));
}

/**
 * v27: 'обратная связь: защита иерархии локаций от петель'.
 *
 * После конвертации БКО встречались локации, ссылающиеся сами на себя -
 * рекурсивные отчёты зацикливались. Индексы ускоряют проход по дереву,
 * триггеры отсекают петли и некорректную иерархию. Правила согласованы
 * с редактором локаций и импортом BKO (отдел может быть в корне -
 * legacy FILIAL; кабинет может быть под отделом).
 */
bool migrateTo27(DatabaseManager& db)
{
    bool ok = execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_locations_parent_id "
        "ON locations(parent_id)"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_locations_type ON locations(type)"));

    const char* kTriggerBody =
        "BEGIN "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: локация не может ссылаться сама на себя') "
        "WHERE NEW.parent_id IS NOT NULL AND NEW.parent_id = NEW.id; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Здание не может иметь родителя') "
        "WHERE NEW.type = 'building' AND NEW.parent_id IS NOT NULL; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Этаж должен находиться в Здании или в корне') "
        "WHERE NEW.type = 'floor' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Отдел должен находиться в Здании или в корне') "
        "WHERE NEW.type = 'department' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Склад должен находиться в Здании или в корне') "
        "WHERE NEW.type = 'warehouse' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Кабинет может находиться в Здании, Этаже, Отделе или в корне') "
        "WHERE NEW.type = 'room' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') "
        "NOT IN ('building', 'floor', 'department'); "
        "END";
    ok &= execSql(db, QStringLiteral(
        "CREATE TRIGGER IF NOT EXISTS trg_locations_hierarchy_check "
        "BEFORE INSERT ON locations %1").arg(QString::fromUtf8(kTriggerBody)));
    ok &= execSql(db, QStringLiteral(
        "CREATE TRIGGER IF NOT EXISTS trg_locations_hierarchy_check_upd "
        "BEFORE UPDATE OF parent_id, type ON locations %1")
            .arg(QString::fromUtf8(kTriggerBody)));
    return ok;
}

/** Миграция 28: обратная связь - тип по умолчанию для AIDA-импорта.
 *  Отчёт AIDA собирается только с компьютера, поэтому карточка без
 *  типа получает 'АРМ (Рабочая станция)'. Задеваются только карточки
 *  без типа (type_id IS NULL) категории 'pc' с legacy-тегом 'PC'
 *  (компьютеры AIDA- и BKO-импорта); заданный тип не затирается.
 *  Разрешение типа: сид-UUID, затем имя (переименование типа). */
bool migrateTo28(DatabaseManager& db)
{
    return execSql(db, QStringLiteral(
        "UPDATE equipment SET type_id = ("
        "  SELECT id FROM equipment_types "
        "  WHERE id = '00000000-0000-0000-0000-000000000001' "
        "     OR name = 'АРМ (Рабочая станция)' "
        "  ORDER BY (name = 'АРМ (Рабочая станция)') DESC LIMIT 1) "
        "WHERE type_id IS NULL AND category = 'pc' "
        "  AND legacy_type_tag = 'PC'"));
}

/** Миграция 29: обратная связь - единый стандарт IP. У сетевых
 *  устройств (и любых карточек) IP-адреса вводились на вкладке
 *  'Сеть', а equipment.ip_address оставался пустым - разные отчёты
 *  показывали разное. Заполняем ТОЛЬКО пустые ip_address адресом
 *  первого введённого интерфейса (created_at, rowid; интерфейсы без
 *  адреса пропускаются). Заданные значения (поле принтера, AIDA-
 *  импорт) не затираются. */
bool migrateTo29(DatabaseManager& db)
{
    return execSql(db, QStringLiteral(
        "UPDATE equipment SET ip_address = ("
        "  SELECT ni.ip_address FROM network_interfaces ni "
        "  WHERE ni.equipment_id = equipment.id "
        "    AND COALESCE(TRIM(ni.ip_address), '') <> '' "
        "  ORDER BY ni.created_at, ni.rowid LIMIT 1) "
        "WHERE COALESCE(TRIM(equipment.ip_address), '') = '' "
        "  AND EXISTS (SELECT 1 FROM network_interfaces ni2 "
        "              WHERE ni2.equipment_id = equipment.id "
        "                AND COALESCE(TRIM(ni2.ip_address), '') <> '')"));
}

/** Миграция 30: обратная связь - разделение складских позиций на
 *  устройства и комплектующие. Отдельное устройство нельзя 'выдать
 *  в другой компьютер': у него есть собственная карточка учёта, а
 *  складская позиция лишь отражает состояние 'На складе'. Для этого
 *  в zi_items вводится item_kind ('device'/'component') и запомненный
 *  return_status (состояние карточки до отправки на склад). Старые
 *  позиции устройств определяются по комментарию, который формировал
 *  dispatchDefaults; остальные позиции считаются комплектующими. */
bool migrateTo30(DatabaseManager& db)
{
    bool ok = addColumn(db, "zi_items", "item_kind",
                        "TEXT NOT NULL DEFAULT 'component'");
    ok &= addColumn(db, "zi_items", "return_status", "TEXT");
    ok &= execSql(db, QStringLiteral(
        "UPDATE zi_items SET item_kind = 'device' "
        "WHERE COALESCE(notes, '') LIKE 'Отправлено на склад из карточки%'"));
    ok &= execSql(db, QStringLiteral(
        "UPDATE zi_items SET return_status = 'working' "
        "WHERE item_kind = 'device' "
        "  AND (return_status IS NULL OR TRIM(return_status) = '')"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_zi_items_kind "
        "ON zi_items(item_kind, status)"));
    return ok;
}

/** Миграция 31: одна складская позиция на устройство.
 *  До исправления возврат оставлял позицию со статусом 'returned', а
 *  повторная отправка того же устройства создавала новую позицию.
 *  Чистим накопившиеся дубли: если у устройства есть активная позиция
 *  (available), удаляем все возвращённые; иначе оставляем самую новую
 *  возвращённую. Свободные (без equipment_id) устройства не трогаем. */
bool migrateTo31(DatabaseManager& db)
{
    bool ok = execSql(db, QStringLiteral(
        "DELETE FROM zi_items "
        "WHERE COALESCE(item_kind, 'component') = 'device' "
        "  AND status = 'returned' "
        "  AND COALESCE(equipment_id, '') <> '' "
        "  AND EXISTS (SELECT 1 FROM zi_items a "
        "              WHERE COALESCE(a.item_kind, 'component') = 'device' "
        "                AND a.status = 'available' "
        "                AND a.equipment_id = zi_items.equipment_id)"));
    ok &= execSql(db, QStringLiteral(
        "DELETE FROM zi_items "
        "WHERE COALESCE(item_kind, 'component') = 'device' "
        "  AND status = 'returned' "
        "  AND COALESCE(equipment_id, '') <> '' "
        "  AND id NOT IN (SELECT MAX(id) FROM zi_items "
        "                 WHERE COALESCE(item_kind, 'component') = 'device' "
        "                   AND status = 'returned' "
        "                   AND COALESCE(equipment_id, '') <> '' "
        "                 GROUP BY equipment_id)"));
    return ok;
}

/** Миграция 32: история устройств на складе.
 *  Отдельная таблица, чтобы история не терялась при удалении складской
 *  позиции (item_id хранится как обычное число, без FK ON DELETE CASCADE).
 *  Для уже существующих устройств добавляется одна начальная запись с
 *  текущим состоянием: детальная история до обновления не сохранялась. */
bool migrateTo32(DatabaseManager& db)
{
    bool ok = execSql(db, QStringLiteral(
        "CREATE TABLE IF NOT EXISTS zi_device_history("
        "  id           INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  item_id      INTEGER,"
        "  equipment_id TEXT,"
        "  event        TEXT NOT NULL,"
        "  status       TEXT,"
        "  user_login   TEXT,"
        "  comment      TEXT,"
        "  created_at   TIMESTAMP DEFAULT CURRENT_TIMESTAMP)"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_zi_device_history_item "
        "ON zi_device_history(item_id, created_at)"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_zi_device_history_equipment "
        "ON zi_device_history(equipment_id, created_at)"));
    ok &= execSql(db, QStringLiteral(
        "INSERT INTO zi_device_history(item_id, equipment_id, event, status, "
        "  user_login, comment, created_at) "
        "SELECT i.id, NULLIF(TRIM(COALESCE(i.equipment_id, '')), ''), "
        "  'imported', "
        "  CASE WHEN i.status = 'available' THEN 'storage' "
        "       WHEN i.status = 'returned' THEN "
        "            CASE WHEN COALESCE(i.return_status, '') "
        "                      IN ('working', 'repair', 'broken') "
        "                 THEN i.return_status ELSE 'working' END "
        "       WHEN i.status = 'written_off' THEN 'written_off' "
        "       ELSE COALESCE(i.status, '') END, "
        "  '', 'Позиция существовала до включения истории устройств', "
        "  COALESCE(i.created_at, CURRENT_TIMESTAMP) "
        "FROM zi_items i "
        "WHERE COALESCE(i.item_kind, 'component') = 'device' "
        "  AND NOT EXISTS (SELECT 1 FROM zi_device_history h "
        "                  WHERE h.item_id = i.id)"));
    return ok;
}

/** Миграция 33: состояние расходников печатающих устройств по SNMP.
 *  Отдельная операционная таблица, чтобы не смешивать телеметрию с
 *  складским учётом картриджей (zi_cartridge_models/zi_cartridge_ledger).
 *  В equipment добавляются отметки последнего опроса и ошибки связи. */
bool migrateTo33(DatabaseManager& db)
{
    bool ok = addColumn(db, "equipment", "snmp_last_poll", "TIMESTAMP");
    ok &= addColumn(db, "equipment", "snmp_last_success", "TIMESTAMP");
    ok &= addColumn(db, "equipment", "snmp_last_error", "TEXT");
    ok &= execSql(db, QStringLiteral(
        "CREATE TABLE IF NOT EXISTS printer_supplies ("
        "  id              TEXT PRIMARY KEY,"
        "  equipment_id    TEXT NOT NULL,"
        "  index_suffix    TEXT NOT NULL,"
        "  marker_index    INTEGER DEFAULT 0,"
        "  colorant_index  INTEGER DEFAULT 0,"
        "  supply_class    INTEGER DEFAULT 0,"
        "  supply_type     INTEGER DEFAULT 0,"
        "  description     TEXT,"
        "  unit            INTEGER DEFAULT 0,"
        "  max_capacity    INTEGER DEFAULT 0,"
        "  level           INTEGER DEFAULT 0,"
        "  percent         REAL,"
        "  status          TEXT DEFAULT 'unknown',"
        "  last_polled_at  TIMESTAMP,"
        "  created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        "  FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,"
        "  UNIQUE(equipment_id, index_suffix))"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_printer_supplies_equipment "
        "ON printer_supplies(equipment_id)"));
    return ok;
}

/** Миграция 34: пользовательские OID-правила устройства.
 *  Нужны для принтеров/МФУ, которые не отдают стандартный Printer MIB
 *  или отдают его неполно. Правило сопоставляет OID с названием и типом
 *  расходника; отдельная роль page_counter задаёт счётчик страниц.
 *  Хранится отдельно от телеметрии printer_supplies и складского учёта. */
bool migrateTo34(DatabaseManager& db)
{
    bool ok = execSql(db, QStringLiteral(
        "CREATE TABLE IF NOT EXISTS printer_oid_rules ("
        "  id            TEXT PRIMARY KEY,"
        "  equipment_id  TEXT NOT NULL,"
        "  sort_order    INTEGER NOT NULL DEFAULT 0,"
        "  role          TEXT NOT NULL DEFAULT 'supply' "
        "                CHECK (role IN ('supply', 'page_counter')),"
        "  label         TEXT NOT NULL DEFAULT '',"
        "  oid           TEXT NOT NULL,"
        "  supply_type   INTEGER NOT NULL DEFAULT 21,"
        "  supply_class  INTEGER NOT NULL DEFAULT 3,"
        "  unit          TEXT NOT NULL DEFAULT 'percent' "
        "                CHECK (unit IN ('percent', 'absolute')),"
        "  max_oid       TEXT,"
        "  invert        INTEGER NOT NULL DEFAULT 0,"
        "  enabled       INTEGER NOT NULL DEFAULT 1,"
        "  created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        "  updated_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        "  FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,"
        "  UNIQUE(equipment_id, oid))"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_printer_oid_rules_equipment "
        "ON printer_oid_rules(equipment_id, sort_order)"));
    return ok;
}

/** Миграция 35: телеметрия ИБП по стандартному UPS MIB (RFC 1628).
 *  Одна строка на устройство: заряд/состояние АКБ, питание от сети или
 *  батареи, напряжение/частота входа и выхода, нагрузка, тревоги.
 *  Отметки последнего опроса - общие equipment.snmp_last_* (миграция 33).
 *  Таблица операционная и не связана со складским учётом. */
bool migrateTo35(DatabaseManager& db)
{
    return execSql(db, QStringLiteral(
        "CREATE TABLE IF NOT EXISTS ups_status ("
        "  equipment_id        TEXT PRIMARY KEY,"
        "  manufacturer        TEXT,"
        "  model               TEXT,"
        "  name                TEXT,"
        "  battery_status      INTEGER,"
        "  charge_percent      INTEGER,"
        "  runtime_minutes     INTEGER,"
        "  seconds_on_battery  INTEGER,"
        "  battery_voltage     REAL,"
        "  battery_temperature REAL,"
        "  input_line_bads     INTEGER,"
        "  input_voltage       REAL,"
        "  input_frequency     REAL,"
        "  input_present       INTEGER,"
        "  output_source       INTEGER,"
        "  output_voltage      REAL,"
        "  output_frequency    REAL,"
        "  output_load_percent INTEGER,"
        "  alarms              INTEGER,"
        "  last_polled_at      TIMESTAMP,"
        "  FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE)"));
}

// ---------------------------------------------------------------------
// Миграция 36: физические габариты и тип монтажа техники
// (нестандартное оборудование: DIN-рейка, малые размеры, полки).
// Колонки также включены в эталонную схему baseline 35, поэтому для
// свежей БД миграция не требуется; здесь она идемпотентно досоздаёт
// колонки в существующих базах.
// ---------------------------------------------------------------------
bool migrateTo36(DatabaseManager& db)
{
    bool ok = true;
    ok &= addColumn(db, "equipment", "width_mm", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment", "height_mm", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment", "depth_mm", "INTEGER DEFAULT 0");
    ok &= addColumn(db, "equipment", "mount_type", "TEXT DEFAULT ''");
    return ok;
}

// ---------------------------------------------------------------------
// Миграция 37: вышестоящая сущность над зданием - Территория
// (промплощадка, город и т.п.). Добавляет тип 'territory' в CHECK
// таблицы locations и разрешает зданию/складу родителя-территорию.
// SQLite не умеет менять CHECK через ALTER TABLE, поэтому таблица
// пересоздаётся с сохранением всех колонок и данных. На время этой
// миграции dbmigrations::apply() отключает foreign_keys, иначе
// DROP TABLE locations выполнил бы ON DELETE SET NULL/CASCADE для
// техники и контейнеров.
// ---------------------------------------------------------------------
bool migrateTo37(DatabaseManager& db)
{
    QString tableSql;
    {
        DbQuery q = db.exec(QStringLiteral(
            "SELECT sql FROM sqlite_master WHERE type='table' AND name='locations'"));
        if (!q.isActive() || !q.next()) {
            qCritical() << "Migration 37: table locations not found";
            return false;
        }
        tableSql = q.value(0).toString();
    }

    bool ok = true;
    if (!tableSql.contains(QLatin1String("'territory'"))) {
        struct ColumnInfo {
            QString name;
            QString type;
            bool notNull = false;
            QString defaultValue;
            int primaryKey = 0;
        };
        QList<ColumnInfo> columns;
        {
            DbQuery info = db.exec(QStringLiteral("PRAGMA table_info(locations)"));
            while (info.next()) {
                ColumnInfo col;
                col.name = info.value(1).toString();
                col.type = info.value(2).toString();
                col.notNull = info.value(3).toInt() != 0;
                col.defaultValue = info.value(4).toString();
                col.primaryKey = info.value(5).toInt();
                columns.append(col);
            }
        }
        if (columns.isEmpty()) {
            qCritical() << "Migration 37: cannot read locations columns";
            return false;
        }

        const QList<QPair<QString, QString>> target = {
            { QStringLiteral("id"), QStringLiteral("TEXT PRIMARY KEY") },
            { QStringLiteral("parent_id"), QStringLiteral("TEXT") },
            { QStringLiteral("name"), QStringLiteral("TEXT NOT NULL") },
            { QStringLiteral("type"), QStringLiteral("TEXT NOT NULL CHECK (type IN ('territory','building','floor','room','department','warehouse'))") },
            { QStringLiteral("address"), QStringLiteral("TEXT") },
            { QStringLiteral("phone"), QStringLiteral("TEXT") },
            { QStringLiteral("responsible_id"), QStringLiteral("TEXT") },
            { QStringLiteral("inventory_number"), QStringLiteral("TEXT") },
            { QStringLiteral("fire_hazard_class"), QStringLiteral("TEXT") },
            { QStringLiteral("has_fire_suppression"), QStringLiteral("BOOLEAN DEFAULT 0") },
            { QStringLiteral("has_ventilation"), QStringLiteral("BOOLEAN DEFAULT 0") },
            { QStringLiteral("has_air_conditioning"), QStringLiteral("BOOLEAN DEFAULT 0") },
            { QStringLiteral("has_power_protection"), QStringLiteral("BOOLEAN DEFAULT 0") },
            { QStringLiteral("notes"), QStringLiteral("TEXT") },
            { QStringLiteral("is_archived"), QStringLiteral("BOOLEAN DEFAULT 0") },
            { QStringLiteral("sort_order"), QStringLiteral("INTEGER DEFAULT 0") },
            { QStringLiteral("area"), QStringLiteral("REAL") },
            { QStringLiteral("height"), QStringLiteral("REAL") },
            { QStringLiteral("workplaces"), QStringLiteral("INTEGER") },
            { QStringLiteral("has_water_supply"), QStringLiteral("INTEGER DEFAULT 0") },
            { QStringLiteral("has_sewer"), QStringLiteral("INTEGER DEFAULT 0") },
            { QStringLiteral("finish_notes"), QStringLiteral("TEXT") },
            { QStringLiteral("furniture_notes"), QStringLiteral("TEXT") },
            { QStringLiteral("legacy_id"), QStringLiteral("TEXT") },
            { QStringLiteral("created_at"), QStringLiteral("TIMESTAMP DEFAULT CURRENT_TIMESTAMP") },
            { QStringLiteral("updated_at"), QStringLiteral("TIMESTAMP DEFAULT CURRENT_TIMESTAMP") },
            { QStringLiteral("code"), QStringLiteral("TEXT") },
            { QStringLiteral("email"), QStringLiteral("TEXT") }
        };
        QSet<QString> targetNames;
        for (const auto& col : target)
            targetNames.insert(col.first);

        auto quoteIdent = [](const QString& name) {
            QString escaped = name;
            escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QLatin1Char('"') + escaped + QLatin1Char('"');
        };

        QStringList definitions;
        for (const auto& col : target) {
            definitions << QStringLiteral("    %1 %2")
                               .arg(quoteIdent(col.first), col.second);
        }
        // Сохраняем неожиданные дополнительные колонки, если они есть.
        for (const ColumnInfo& col : columns) {
            if (targetNames.contains(col.name))
                continue;
            QString def = col.type;
            if (!def.isEmpty())
                def += QLatin1Char(' ');
            if (col.notNull)
                def += QStringLiteral("NOT NULL ");
            if (!col.defaultValue.isEmpty())
                def += QStringLiteral("DEFAULT ") + col.defaultValue + QLatin1Char(' ');
            if (col.primaryKey)
                def += QStringLiteral("PRIMARY KEY ");
            definitions << QStringLiteral("    %1 %2").arg(
                quoteIdent(col.name), def.trimmed());
        }
        definitions << QStringLiteral("    FOREIGN KEY (parent_id) REFERENCES locations(id) ON DELETE SET NULL");

        const QString createSql =
            QStringLiteral("CREATE TABLE locations_new (\n%1\n)")
                .arg(definitions.join(QStringLiteral(",\n")));
        QStringList quotedCols;
        for (const ColumnInfo& col : columns)
            quotedCols << quoteIdent(col.name);
        const QString insertSql =
            QStringLiteral("INSERT INTO locations_new (%1) SELECT %1 FROM locations")
                .arg(quotedCols.join(QStringLiteral(", ")));

        ok &= execSql(db, QStringLiteral("DROP TABLE IF EXISTS locations_new"));
        ok &= execSql(db, createSql);
        ok &= execSql(db, insertSql);
        if (ok)
            ok &= execSql(db, QStringLiteral("DROP TABLE locations"));
        if (ok)
            ok &= execSql(db, QStringLiteral(
                "ALTER TABLE locations_new RENAME TO locations"));
    }

    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_locations_parent_id ON locations(parent_id)"));
    ok &= execSql(db, QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_locations_type ON locations(type)"));

    ok &= execSql(db, QStringLiteral("DROP TRIGGER IF EXISTS trg_locations_hierarchy_check"));
    ok &= execSql(db, QStringLiteral("DROP TRIGGER IF EXISTS trg_locations_hierarchy_check_upd"));

    const char* kTriggerBody =
        "BEGIN "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: локация не может ссылаться сама на себя') "
        "WHERE NEW.parent_id IS NOT NULL AND NEW.parent_id = NEW.id; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Территория не может иметь родителя') "
        "WHERE NEW.type = 'territory' AND NEW.parent_id IS NOT NULL; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Здание должно находиться на Территории или в корне') "
        "WHERE NEW.type = 'building' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'territory'; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Этаж должен находиться в Здании или в корне') "
        "WHERE NEW.type = 'floor' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Отдел должен находиться в Здании или в корне') "
        "WHERE NEW.type = 'department' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Склад должен находиться в Здании, на Территории или в корне') "
        "WHERE NEW.type = 'warehouse' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') "
        "NOT IN ('building', 'territory'); "
        "SELECT RAISE(ABORT, 'Ошибка иерархии: Кабинет может находиться в Здании, Этаже, Отделе или в корне') "
        "WHERE NEW.type = 'room' AND NEW.parent_id IS NOT NULL "
        "AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') "
        "NOT IN ('building', 'floor', 'department'); "
        "END";
    ok &= execSql(db, QStringLiteral(
        "CREATE TRIGGER trg_locations_hierarchy_check "
        "BEFORE INSERT ON locations %1").arg(QString::fromUtf8(kTriggerBody)));
    ok &= execSql(db, QStringLiteral(
        "CREATE TRIGGER trg_locations_hierarchy_check_upd "
        "BEFORE UPDATE OF parent_id, type ON locations %1")
            .arg(QString::fromUtf8(kTriggerBody)));
    return ok;
}

} // namespace

namespace dbmigrations {

bool apply(DatabaseManager& db)
{
    if (!db.isConnected()) {
        qWarning() << "Migrations: database is not connected";
        return false;
    }

    if (!ensureMigrationJournal(db)) {
        qCritical() << "Migrations: cannot prepare schema_migrations journal";
        return false;
    }

    int version = currentVersion(db);
    qInfo() << "Database schema version:" << version;

    struct Step {
        int version;
        const char* name;
        bool (*fn)(DatabaseManager&);
    };

    // Каждая миграция идемпотентна и выполняется в отдельной транзакции
    // (см. runMigration). При ошибке - rollback и остановка без повышения версии.
    const Step steps[] = {
        {2, "bko parity: equipment and component fields", migrateTo2},
        {3, "dictionaries and document templates",        migrateTo3},
        {4, "software licenses and request fields",       migrateTo4},
        {5, "equipment card fields (legacy kompy)",       migrateTo5},
        {6, "components / network / PCI / ports",         migrateTo6},
        {7, "related entity fields and indexes",          migrateTo7},
        {8, "recreate BKO compatibility views",           migrateTo8},
        {9, "data normalization",                         migrateTo9},
        {10, "reclassify USB/PCI legacy components",      migrateTo10},
        {11, "stage 9A: refresh BKO compatibility views", migrateTo11},
        {12, "stage 11B: cable SKS dictionaries",         migrateTo12},
        {13, "stage 14B: repair request type (tip)",      migrateTo13},
        {14, "stage 20A: universal warehouse core (ZIP)", migrateTo14},
        {15, "stage 20B: cartridge models, compat, ledger", migrateTo15},
        {16, "stage 20V: source card link for store items", migrateTo16},
        {17, "stage 20G: legacy warehouse/cartridges to zi_*, drop old", migrateTo17},
        {18, "stage 21: PPR plan_date and cartridge type",             migrateTo18},
        {19, "cartridge ledger: trim impossible returns",              migrateTo19},
        {20, "stage 22: scanner is not a printing device",             migrateTo20},
        {21, "stage 23: class-model dictionaries (printer/mfu/…)",     migrateTo21},
        {22, "stage 24: component models -> universal dictionaries",    migrateTo22},
        {23, "stage 25: dedupe base dictionaries (migration 3 fix)",   migrateTo23},
        {24, "stage 26: retype detached peripherals (KEYB/MOUSE)",     migrateTo24},
        {25, "stage 27: seed 'Прочее оборудование' dictionary",        migrateTo25},
        {26, "feedback: network adapter IP to spec2 (was notes)",      migrateTo26},
        {27, "feedback: locations hierarchy loop guard (indexes+trigger)", migrateTo27},
        {28, "feedback: aida import default type АРМ",                migrateTo28},
        {29, "feedback: equipment ip from first network interface",   migrateTo29},
        {30, "feedback: warehouse device/component split",            migrateTo30},
        {31, "feedback: one warehouse item per device",               migrateTo31},
        {32, "feedback: device warehouse history",                    migrateTo32},
        {33, "printer SNMP supplies and poll state",                  migrateTo33},
        {34, "printer custom OID rules",                              migrateTo34},
        {35, "UPS SNMP telemetry",                                    migrateTo35},
        {36, "equipment dimensions and mount type",                   migrateTo36},
        {37, "locations: territory above buildings",                  migrateTo37}
    };

    for (const Step& step : steps) {
        if (step.version <= version)
            continue;

        // Миграция 37 пересоздаёт таблицу locations. PRAGMA foreign_keys
        // нельзя переключить внутри транзакции runMigration(), поэтому
        // отключаем проверку FK до BEGIN и включаем обратно после COMMIT:
        // иначе DROP TABLE locations применил бы ON DELETE к дочерним
        // таблицам (техника потеряла бы место, контейнеры удалились бы).
        bool fkWasOn = false;
        bool legacyAlterWasOn = false;
        if (step.version == 37) {
            DbQuery fk = db.exec(QStringLiteral("PRAGMA foreign_keys"));
            if (fk.next())
                fkWasOn = fk.value(0).toInt() != 0;
            if (fkWasOn && !execSql(db, QStringLiteral("PRAGMA foreign_keys = OFF"))) {
                qCritical() << "Migration 37: cannot disable foreign_keys";
                return false;
            }
            // RENAME TABLE... В SQLite при включённом legacy_alter_table
            // переименование не пытается переписать ссылки в представлениях
            // совместимости (KOMPY и др.), которые временно теряют locations
            // после DROP TABLE. Переключаем до BEGIN и восстанавливаем после.
            DbQuery legacy = db.exec(QStringLiteral("PRAGMA legacy_alter_table"));
            if (legacy.next())
                legacyAlterWasOn = legacy.value(0).toInt() != 0;
            if (!legacyAlterWasOn
                && !execSql(db, QStringLiteral("PRAGMA legacy_alter_table = ON"))) {
                if (fkWasOn)
                    execSql(db, QStringLiteral("PRAGMA foreign_keys = ON"));
                qCritical() << "Migration 37: cannot enable legacy_alter_table";
                return false;
            }
        }

        const bool applied = runMigration(db, step.version,
                                          QString::fromUtf8(step.name), step.fn);
        if (step.version == 37) {
            if (!legacyAlterWasOn
                && !execSql(db, QStringLiteral("PRAGMA legacy_alter_table = OFF"))) {
                qCritical() << "Migration 37: cannot restore legacy_alter_table";
                return false;
            }
            if (fkWasOn) {
                if (!execSql(db, QStringLiteral("PRAGMA foreign_keys = ON"))) {
                    qCritical() << "Migration 37: cannot restore foreign_keys";
                    return false;
                }
            }
        }
        if (!applied) {
            qCritical() << "Migration" << step.version
                        << "failed - aborting initialization";
            return false;
        }
        version = step.version;
    }

    qInfo() << "Database schema is up to date, version:" << version;
    return true;
}

} // namespace dbmigrations
