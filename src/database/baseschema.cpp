/**
 * Этап 18: схема, сиды и представления совместимости BKO - прямо в коде.
 * Источник текста: database/schema_sqlite.sql / seed_sqlite.sql /
 * bko_compat_views.sql (эталон-справочники, программой не читаются).
 */
#include "baseschema.h"

// NOTE: raw-литералы с делиметром BASESCHEMA - тексты не содержат
// последовательность ")BASESCHEMA" (проверено при переносе).
namespace base_schema {

QByteArray schemaSql()
{
    // Этап 18: содержимое database/schema_sqlite.sql (эталон) в коде программы.
    // Первый/финальный проход запускается из
    // DatabaseManager::initializeDatabase() до и после миграций.
    const char* sql = R"BASESCHEMA(-- =====================================================================
--  ЭТАЛОН-СПРАВОЧНИК (этап 18). База данных создаётся непосредственно
--  в коде программы: живой источник - database/baseschema.cpp.
--  Этот SQL-файл в ресурсы не включается и программой не читается;
--  при изменении схемы править baseschema.cpp (и синхронно файл).
-- =====================================================================

-- =====================================================================
--  EquipmentAccounting - каноническая схема SQLite
--  Гибридная модель: современная нормализованная схема (UUID)
--  + совместимость с legacy-схемой BKO (KOMPY/SPR_*) через представления.
--  Все скрипты идемпотентны: CREATE ... IF NOT EXISTS.
-- =====================================================================

PRAGMA foreign_keys = ON;

-- ---------------------------------------------------------------------
-- Пользователи, права, конфигурация, журнал действий
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS users (
    id            TEXT PRIMARY KEY,
    login         TEXT UNIQUE NOT NULL,
    password_hash TEXT NOT NULL,
    full_name     TEXT,
    is_admin      BOOLEAN DEFAULT 0,
    is_active     BOOLEAN DEFAULT 1,
    created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS user_permissions (
    user_id        TEXT NOT NULL,
    permission_key TEXT NOT NULL,
    PRIMARY KEY (user_id, permission_key),
    FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
);

-- Настройки приложения (аналог CONFIGURE)
CREATE TABLE IF NOT EXISTS app_config (
    key   TEXT PRIMARY KEY,
    value TEXT
);

-- Соответствие идентификаторов legacy-БД BKO и новой схемы.
-- Используется импортёром для идемпотентности и связей (например, PCL).
CREATE TABLE IF NOT EXISTS legacy_id_map (
    entity    TEXT NOT NULL,   -- kompy, cartridge, repair, ...
    legacy_id TEXT NOT NULL,
    new_id    TEXT NOT NULL,
    PRIMARY KEY (entity, legacy_id)
);
CREATE INDEX IF NOT EXISTS idx_legacy_map_new ON legacy_id_map(entity, new_id);

-- Журнал действий пользователей (аналог T_Log)
CREATE TABLE IF NOT EXISTS action_log (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    ts          TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    user_id     TEXT,
    user_login  TEXT,
    action      TEXT,
    entity_type TEXT,
    entity_id   TEXT,
    details     TEXT
);

-- ---------------------------------------------------------------------
-- Локации и контейнеры
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS locations (
    id                 TEXT PRIMARY KEY,
    parent_id          TEXT,
    name               TEXT NOT NULL,
    type               TEXT NOT NULL CHECK (type IN ('territory','building','floor','room','department','warehouse')),
    address            TEXT,
    phone              TEXT,
    responsible_id     TEXT,
    inventory_number   TEXT,
    fire_hazard_class  TEXT,
    has_fire_suppression BOOLEAN DEFAULT 0,
    has_ventilation    BOOLEAN DEFAULT 0,
    has_air_conditioning BOOLEAN DEFAULT 0,
    has_power_protection BOOLEAN DEFAULT 0,
    notes              TEXT,
    is_archived        BOOLEAN DEFAULT 0,
    sort_order         INTEGER DEFAULT 0,
    area               REAL,
    height             REAL,
    workplaces         INTEGER,
    has_water_supply   INTEGER DEFAULT 0,
    has_sewer          INTEGER DEFAULT 0,
    finish_notes       TEXT,
    furniture_notes    TEXT,
    legacy_id          TEXT,
    created_at         TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at         TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (parent_id) REFERENCES locations(id) ON DELETE SET NULL
);

-- Для быстрого прохода по дереву локаций в рекурсии
CREATE INDEX IF NOT EXISTS idx_locations_parent_id ON locations(parent_id);
CREATE INDEX IF NOT EXISTS idx_locations_type ON locations(type);

-- Защита иерархии локаций от петель (обратная связь: самоссылающиеся
-- отделы после импорта BKO подвешивали рекурсивные отчёты) доставляется
-- МИГРАЦИЕЙ 27: seed-скрипт не понимает BEGIN..END триггеров, а миграции
-- доезжают и до существующих баз.
CREATE TABLE IF NOT EXISTS containers (
    id                  TEXT PRIMARY KEY,
    name                TEXT NOT NULL,
    type                TEXT NOT NULL,           -- server_rack, cabinet, ups, patch_panel, case
    location_id         TEXT NOT NULL,
    parent_container_id TEXT,
    model               TEXT,
    manufacturer_id     TEXT,
    serial_number       TEXT,
    inventory_number    TEXT,
    height              INTEGER,
    width               INTEGER,
    depth               INTEGER,
    max_weight          INTEGER,
    description         TEXT,
    created_at          TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at          TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (location_id) REFERENCES locations(id) ON DELETE CASCADE,
    FOREIGN KEY (parent_container_id) REFERENCES containers(id) ON DELETE SET NULL
);

-- ---------------------------------------------------------------------
-- Типы техники и справочники производителей/ответственных/поставщиков
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS equipment_types (
    id         TEXT PRIMARY KEY,
    name       TEXT NOT NULL UNIQUE,
    icon_emoji TEXT,
    category   TEXT DEFAULT 'other',   -- pc, server, printer, network, ups, monitor, peripheral, other
    sort_order INTEGER DEFAULT 0
);

CREATE TABLE IF NOT EXISTS manufacturers (
    id         TEXT PRIMARY KEY,
    name       TEXT NOT NULL UNIQUE,
    country    TEXT,
    website    TEXT,
    notes      TEXT,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS responsible_persons (
    id         TEXT PRIMARY KEY,
    name       TEXT NOT NULL,
    phone      TEXT,
    department TEXT,
    position   TEXT,
    email      TEXT,
    notes      TEXT,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS suppliers (
    id             TEXT PRIMARY KEY,
    name           TEXT NOT NULL,
    contact_person TEXT,
    phone          TEXT,
    email          TEXT,
    address        TEXT,
    notes          TEXT,
    created_at     TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- ---------------------------------------------------------------------
-- Универсальный справочник (покрывает большинство legacy SPR_*)
-- dict_type: tip, os, po, tip_po, otv, master, uroven, mesto, kab,
--            filial, otd_filial, postav, lic, complect, svt, printer,
--            mfu, kopir, scaner, fax, phone, photo, other, ...
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS dictionaries (
    id         TEXT PRIMARY KEY,
    dict_type  TEXT NOT NULL,
    name       TEXT NOT NULL,
    proizv     TEXT,
    prim       TEXT,
    a          TEXT,
    b          TEXT,
    c          TEXT,
    is_archived BOOLEAN DEFAULT 0,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_dictionaries_type ON dictionaries(dict_type);

-- ---------------------------------------------------------------------
-- Техника (главная карточка, аналог KOMPY)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS equipment (
    id                   TEXT PRIMARY KEY,
    type_id              TEXT,
    category             TEXT DEFAULT 'other',
    model                TEXT,
    manufacturer_id      TEXT,
    location_id          TEXT,
    container_id         TEXT,
    parent_equipment_id  TEXT,
    responsible_id       TEXT,
    mat_responsible_id   TEXT,
    network_name         TEXT,
    ip_address           TEXT,
    mac_address          TEXT,
    serial_number        TEXT,
    inventory_number     TEXT,
    nomenclature_number  TEXT,
    seal_number          TEXT,
    seal_date            DATE,
    arrival_date         DATE,
    invoice_number       TEXT,
    purchase_date        DATE,
    supplier_id          TEXT,
    price                REAL DEFAULT 0,
    book_value           REAL DEFAULT 0,
    os                   TEXT,
    antivirus            TEXT,
    warranty_until       DATE,
    status               TEXT DEFAULT 'working' CHECK (status IN ('working','repair','storage','broken')),
    barcode              TEXT,
    snmp_community       TEXT,
    snmp_enabled         BOOLEAN DEFAULT 0,
    snmp_last_poll       TIMESTAMP,
    snmp_last_success    TIMESTAMP,
    snmp_last_error      TEXT,
    is_written_off       BOOLEAN DEFAULT 0,
    write_off_date       DATE,
    off_balance_date     DATE,
    notes                TEXT,
    part_number          TEXT,
    purpose              TEXT,
    condition            TEXT,
    last_inventory_date  DATE,
    photo_path           TEXT,
    page_counter         INTEGER DEFAULT 0,
    pages_printed        INTEGER DEFAULT 0,
    -- Паритет с legacy-карточкой BKO (kompy): см. миграцию 5.
    alias                TEXT,                                  -- PSEVDONIM
    legacy_type_tag      TEXT,                                  -- TipTehn (PC/Printer/...)
    telephone            TEXT,                                  -- TELEPHONE
    socket               TEXT,                                  -- CPUSocket1 (основной)
    system_model         TEXT,                                  -- PATH (модель системного блока)
    system_manufacturer  TEXT,                                  -- SYS_PR
    invoice_date         DATE,                                  -- dataSF
    request_ref          TEXT,                                  -- Zaiavk
    nds_rate             REAL DEFAULT 0,                        -- BNDS/Desiat/Vosemn/Dvadcat
    is_off_balance       INTEGER DEFAULT 0,                     -- Balans: 1 = не на балансе
    is_not_working       INTEGER DEFAULT 0,                     -- notwork
    warranty_scope       TEXT DEFAULT 'system',                 -- Garantia_Sist: system/components
    bios_version         TEXT,                                  -- tbl_bios.BIOS
    bios_date            DATE,                                  -- tbl_bios.DATA
    created_at           TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at           TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (type_id) REFERENCES equipment_types(id) ON DELETE SET NULL,
    FOREIGN KEY (location_id) REFERENCES locations(id) ON DELETE SET NULL,
    FOREIGN KEY (container_id) REFERENCES containers(id) ON DELETE SET NULL,
    FOREIGN KEY (parent_equipment_id) REFERENCES equipment(id) ON DELETE SET NULL
);
CREATE INDEX IF NOT EXISTS idx_equipment_location ON equipment(location_id);
CREATE INDEX IF NOT EXISTS idx_equipment_container ON equipment(container_id);
CREATE INDEX IF NOT EXISTS idx_equipment_type ON equipment(type_id);
CREATE INDEX IF NOT EXISTS idx_equipment_parent ON equipment(parent_equipment_id);
CREATE INDEX IF NOT EXISTS idx_equipment_legacy_tag ON equipment(legacy_type_tag);
CREATE INDEX IF NOT EXISTS idx_equipment_status ON equipment(status);
CREATE INDEX IF NOT EXISTS idx_equipment_written_off ON equipment(is_written_off);
CREATE INDEX IF NOT EXISTS idx_equipment_purpose ON equipment(purpose);


-- Установленные компоненты (аналог полей KOMPY CPU1/HDD_1/RAM_1/...)
CREATE TABLE IF NOT EXISTS equipment_components (
    id              TEXT PRIMARY KEY,
    equipment_id    TEXT NOT NULL,
    component_type  TEXT NOT NULL,   -- cpu, ram, storage, gpu, motherboard, psu, case,
                                     -- optical, network, monitor, keyboard, mouse, sound,
                                     -- printer, scanner, ups, other
    model           TEXT,
    manufacturer_id TEXT,
    serial_number   TEXT,
    position        INTEGER DEFAULT 1,
    spec1           TEXT,   -- частота / объём / сокет / интерфейс ...
    spec2           TEXT,
    spec3           TEXT,
    spec4           TEXT,
    num1            REAL,
    notes           TEXT,
    inventory_number TEXT,
    purchase_date   DATE,
    price           REAL DEFAULT 0,
    warranty_until  DATE,
    supplier_id     TEXT,
    status          TEXT DEFAULT 'installed',
    port            TEXT,                                 -- PORT_1..4 (legacy)
    slot            TEXT,                                 -- слот/позиция как в legacy
    legacy_id       TEXT,                                 -- числовой Id_Comp/slot legacy
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_components_equipment ON equipment_components(equipment_id);
CREATE INDEX IF NOT EXISTS idx_components_type ON equipment_components(component_type);
CREATE INDEX IF NOT EXISTS idx_components_equipment_type ON equipment_components(equipment_id, component_type);

-- Сетевые интерфейсы
CREATE TABLE IF NOT EXISTS network_interfaces (
    id            TEXT PRIMARY KEY,
    equipment_id  TEXT NOT NULL,
    name          TEXT,
    ip_address    TEXT,
    mac_address   TEXT,
    subnet_mask   TEXT,
    gateway       TEXT,
    speed         INTEGER,
    vlan          TEXT,
    is_dhcp       BOOLEAN DEFAULT 0,
    notes         TEXT,
    manufacturer_id TEXT,
    legacy_id     TEXT,
    created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_network_interfaces_equipment ON network_interfaces(equipment_id);

-- ---------------------------------------------------------------------
-- Состояние расходников печатающих устройств по SNMP (Printer MIB)
-- ---------------------------------------------------------------------
-- Не путать с zi_cartridge_models/zi_cartridge_ledger: это складской
-- учёт, а здесь - телеметрия конкретного устройства (тонер, барабан,
-- бункер отработки). Строки обновляются после успешного SNMP-опроса.
CREATE TABLE IF NOT EXISTS printer_supplies (
    id              TEXT PRIMARY KEY,
    equipment_id    TEXT NOT NULL,
    index_suffix    TEXT NOT NULL,       -- точный суффикс индекса Printer MIB
    marker_index    INTEGER DEFAULT 0,
    colorant_index  INTEGER DEFAULT 0,
    supply_class    INTEGER DEFAULT 0,   -- prtMarkerSuppliesClass
    supply_type     INTEGER DEFAULT 0,   -- prtMarkerSuppliesType
    description     TEXT,
    unit            INTEGER DEFAULT 0,   -- prtMarkerSuppliesUnit
    max_capacity    INTEGER DEFAULT 0,
    level           INTEGER DEFAULT 0,
    percent         REAL,                -- NULL, если рассчитать нельзя
    status          TEXT DEFAULT 'unknown', -- ok/low/empty/full/near_full/unknown
    last_polled_at  TIMESTAMP,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,
    UNIQUE(equipment_id, index_suffix)
);
CREATE INDEX IF NOT EXISTS idx_printer_supplies_equipment
ON printer_supplies(equipment_id);

-- ---------------------------------------------------------------------
-- Пользовательские OID-правила устройства (vendor-specific SNMP)
-- ---------------------------------------------------------------------
-- Для принтеров/МФУ, которые не отдают стандартный Printer MIB или
-- отдают его неполно. Правило сопоставляет OID с названием и типом
-- расходника; role='page_counter' задаёт счётчик страниц.
CREATE TABLE IF NOT EXISTS printer_oid_rules (
    id            TEXT PRIMARY KEY,
    equipment_id  TEXT NOT NULL,
    sort_order    INTEGER NOT NULL DEFAULT 0,
    role          TEXT NOT NULL DEFAULT 'supply'
                  CHECK (role IN ('supply', 'page_counter')),
    label         TEXT NOT NULL DEFAULT '',
    oid           TEXT NOT NULL,
    supply_type   INTEGER NOT NULL DEFAULT 21,
    supply_class  INTEGER NOT NULL DEFAULT 3,
    unit          TEXT NOT NULL DEFAULT 'percent'
                  CHECK (unit IN ('percent', 'absolute')),
    max_oid       TEXT,
    invert        INTEGER NOT NULL DEFAULT 0,
    enabled       INTEGER NOT NULL DEFAULT 1,
    created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,
    UNIQUE(equipment_id, oid)
);
CREATE INDEX IF NOT EXISTS idx_printer_oid_rules_equipment
ON printer_oid_rules(equipment_id, sort_order);

-- ---------------------------------------------------------------------
-- Телеметрия ИБП по стандартному UPS MIB (RFC 1628)
-- ---------------------------------------------------------------------
-- Одна строка на устройство; обновляется после успешного SNMP-опроса.
-- Не путать со складским учётом: это только показания конкретного ИБП.
CREATE TABLE IF NOT EXISTS ups_status (
    equipment_id        TEXT PRIMARY KEY,
    manufacturer        TEXT,
    model               TEXT,
    name                TEXT,
    battery_status      INTEGER,        -- upsBatteryStatus
    charge_percent      INTEGER,        -- upsEstimatedChargeRemaining, %
    runtime_minutes     INTEGER,        -- upsEstimatedMinutesRemaining
    seconds_on_battery  INTEGER,        -- upsSecondsOnBattery
    battery_voltage     REAL,           -- В
    battery_temperature REAL,           -- °C
    input_line_bads     INTEGER,        -- upsInputLineBads
    input_voltage       REAL,           -- В
    input_frequency     REAL,           -- Гц
    input_present       INTEGER,        -- 1 сеть есть, 0 нет, NULL неизвестно
    output_source       INTEGER,        -- upsOutputSource (RFC 1628)
    output_voltage      REAL,           -- В
    output_frequency    REAL,           -- Гц
    output_load_percent INTEGER,        -- %
    alarms              INTEGER,        -- upsAlarmsPresent
    last_polled_at      TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);

-- Порты сетевого оборудования (аналог net_port)
CREATE TABLE IF NOT EXISTS network_ports (
    id           TEXT PRIMARY KEY,
    equipment_id TEXT NOT NULL,
    port         TEXT,
    net_name     TEXT,
    mac          TEXT,
    notes        TEXT,
    legacy_id    TEXT,
    created_at   TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,
    UNIQUE (equipment_id, port)
);
CREATE INDEX IF NOT EXISTS idx_network_ports_equipment ON network_ports(equipment_id);

-- PCI-устройства (аналог PCI)
CREATE TABLE IF NOT EXISTS equipment_pci (
    id              TEXT PRIMARY KEY,
    equipment_id    TEXT NOT NULL,
    name            TEXT,
    serial_number   TEXT,
    manufacturer_id TEXT,
    slot_number     INTEGER,
    notes           TEXT,
    legacy_id       TEXT,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,
    FOREIGN KEY (manufacturer_id) REFERENCES manufacturers(id) ON DELETE SET NULL
);
CREATE INDEX IF NOT EXISTS idx_equipment_pci_equipment ON equipment_pci(equipment_id);

-- ---------------------------------------------------------------------
-- Каталог компонентов / моделей (для редакторов справочников)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS component_models (
    id              TEXT PRIMARY KEY,
    component_type  TEXT NOT NULL,
    name            TEXT NOT NULL,
    manufacturer_id TEXT,
    spec1           TEXT,
    spec2           TEXT,
    spec3           TEXT,
    spec4           TEXT,
    num1            REAL,
    notes           TEXT,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (manufacturer_id) REFERENCES manufacturers(id) ON DELETE SET NULL
);

-- ---------------------------------------------------------------------
-- Техническое обслуживание (ТО) и планы ППР, напоминания
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS maintenance (
    id               TEXT PRIMARY KEY,
    equipment_id     TEXT NOT NULL,
    date             DATE NOT NULL,
    type             TEXT,
    work_description TEXT,
    responsible_id   TEXT,
    completion_date  DATE,
    cost             REAL DEFAULT 0,
    is_completed     BOOLEAN DEFAULT 0,
    notes            TEXT,
    created_at       TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_maintenance_equipment ON maintenance(equipment_id);

CREATE TABLE IF NOT EXISTS maintenance_plan (
    id           TEXT PRIMARY KEY,
    equipment_id TEXT,
    tip_to       TEXT,
    kvartal      TEXT,
    year         TEXT,
    notes        TEXT,
    tip_cab      TEXT,
    legacy_id    TEXT,
    created_at   TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS reminders (
    id             TEXT PRIMARY KEY,
    title          TEXT NOT NULL,
    due_date       DATE,
    equipment_id   TEXT,
    responsible_id TEXT,
    is_done        BOOLEAN DEFAULT 0,
    notes          TEXT,
    created_at     TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- Гарантия (Garantia_sis / garant_comp)
CREATE TABLE IF NOT EXISTS guarantees (
    id             TEXT PRIMARY KEY,
    equipment_id   TEXT,
    component_id   TEXT,
    supplier_id    TEXT,
    start_date     DATE,
    end_date       DATE,
    component_type TEXT,
    legacy_id      TEXT,
    notes          TEXT,
    created_at     TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_guarantees_equipment ON guarantees(equipment_id);

-- ---------------------------------------------------------------------
-- Перемещения (dvig) и заметки (zametki)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS movements (
    id                TEXT PRIMARY KEY,
    equipment_id      TEXT NOT NULL,
    from_location_id  TEXT,
    to_location_id    TEXT,
    from_container_id TEXT,
    to_container_id   TEXT,
    reason            TEXT,
    date              DATE NOT NULL,
    user_id           TEXT,
    user_login        TEXT,
    time              TEXT,
    from_location_text TEXT,
    to_location_text  TEXT,
    legacy_id         TEXT,
    created_at        TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_movements_equipment ON movements(equipment_id);

CREATE TABLE IF NOT EXISTS notes (
    id           TEXT PRIMARY KEY,
    equipment_id TEXT,
    date         DATE,
    author       TEXT,
    text         TEXT,
    number       TEXT,
    author_role  TEXT,
    department_id TEXT,
    level        TEXT,
    vip          TEXT,
    location_id  TEXT,
    comp_name    TEXT,
    place_text   TEXT,
    legacy_id    TEXT,
    created_at   TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_notes_equipment ON notes(equipment_id);

-- ---------------------------------------------------------------------
-- Ремонты и заявки (remont / remonty_plus)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS repairs (
    id              TEXT PRIMARY KEY,
    equipment_id    TEXT,
    number          TEXT,
    request_date    DATE,
    description     TEXT,
    level           TEXT,
    master          TEXT,
    reason          TEXT,
    status          TEXT DEFAULT 'open' CHECK (status IN ('open','in_progress','done','rejected')),
    responsible_id  TEXT,
    source          TEXT,
    phone           TEXT,
    deadline        DATE,
    close_date      DATE,
    cost            REAL DEFAULT 0,
    is_closed       BOOLEAN DEFAULT 0,
    answer          TEXT,
    warranty        BOOLEAN DEFAULT 0,
    closed_by       TEXT,
    priority        INTEGER DEFAULT 3,
    closed_at       TIMESTAMP,
    notes           TEXT,
    comp_name       TEXT,
    place_text      TEXT,
    vip             TEXT,
    user_name       TEXT,
    garant_date     DATE,
    crit_rem        TEXT,
    tip             TEXT,
    prefix          TEXT,
    start_time      TEXT,
    stop_time       TEXT,
    request_time    TEXT,
    legacy_id       TEXT,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_repairs_equipment ON repairs(equipment_id);

CREATE TABLE IF NOT EXISTS repair_parts (
    id        TEXT PRIMARY KEY,
    repair_id TEXT NOT NULL,
    part      TEXT,
    quantity  REAL DEFAULT 1,
    price     REAL DEFAULT 0,
    notes     TEXT,
    FOREIGN KEY (repair_id) REFERENCES repairs(id) ON DELETE CASCADE
);

-- ---------------------------------------------------------------------
-- Программное обеспечение (soft_install / SPR_PO)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS software_catalog (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    publisher       TEXT,
    version         TEXT,
    license_type    TEXT,
    notes           TEXT,
    category        TEXT,
    total_seats     INTEGER DEFAULT 0,
    license_key     TEXT,
    expire_date     DATE,
    vendor_url      TEXT,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS software_installations (
    id             TEXT PRIMARY KEY,
    equipment_id   TEXT,
    software_id    TEXT,
    software_name  TEXT,
    license_key    TEXT,
    license_type   TEXT,
    install_date   DATE,
    expire_date    DATE,
    publisher      TEXT,
    seats          INTEGER DEFAULT 1,
    is_license     BOOLEAN DEFAULT 1,
    status         TEXT DEFAULT 'installed',
    uninstall_date DATE,
    notes          TEXT,
    seat_number    TEXT,
    software_type  TEXT,
    license_end    DATE,
    license_count  INTEGER DEFAULT 0,
    is_license_locked INTEGER DEFAULT 0,
    is_manual      INTEGER DEFAULT 0,
    is_update      INTEGER DEFAULT 0,
    legacy_id      TEXT,
    created_at     TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_software_equipment ON software_installations(equipment_id);

-- ---------------------------------------------------------------------


-- ---------------------------------------------------------------------
-- Кабельный журнал (TBL_NET_MAG)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS cable_journal (
    id               TEXT PRIMARY KEY,
    line_id          TEXT,          -- id_line
    cable_type       TEXT,          -- tip_cab
    cable_length     INTEGER DEFAULT 0,
    panel_type       TEXT,          -- tip_cab_line
    equipment_id     TEXT,          -- svt (СВТ)
    port             TEXT,          -- net_port_svt
    phone            TEXT,
    equipment_note   TEXT,          -- svt_memo
    commutator_id    TEXT,
    commutator_port  TEXT,          -- net_port_commutator
    commutator_note  TEXT,
    pref             TEXT,
    sks_id           INTEGER,
    socket           TEXT,
    workplace        TEXT,
    cable_category   TEXT,
    is_active        BOOLEAN DEFAULT 1,
    notes            TEXT,
    commutator_equipment_id TEXT,
    svt_memo         TEXT,
    commutator_memo  TEXT,
    legacy_id        TEXT,
    created_at       TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at       TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- ---------------------------------------------------------------------


-- ---------------------------------------------------------------------
-- Индексы поиска
-- ---------------------------------------------------------------------
CREATE INDEX IF NOT EXISTS idx_equipment_inventory ON equipment(inventory_number);
CREATE INDEX IF NOT EXISTS idx_equipment_serial ON equipment(serial_number);
CREATE INDEX IF NOT EXISTS idx_equipment_network_name ON equipment(network_name);
CREATE INDEX IF NOT EXISTS idx_equipment_barcode ON equipment(barcode);

-- ---------------------------------------------------------------------
-- Пользователи техники (аналог USER_COMP)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS equipment_users (
    id            TEXT PRIMARY KEY,
    equipment_id  TEXT NOT NULL,
    name          TEXT NOT NULL,
    position      TEXT,
    department    TEXT,
    phone         TEXT,
    email         TEXT,
    assigned_at   DATE,
    returned_at   DATE,
    is_active     BOOLEAN DEFAULT 1,
    notes         TEXT,
    login         TEXT,
    password_hash TEXT,
    email_password TEXT,
    icq           TEXT,
    jabber        TEXT,
    pdc           INTEGER DEFAULT 0,
    memo          TEXT,
    legacy_id     TEXT,
    created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_equipment_users_equipment ON equipment_users(equipment_id);

-- ---------------------------------------------------------------------
-- Вложения (фото, сканы документов)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS equipment_attachments (
    id           TEXT PRIMARY KEY,
    entity_type  TEXT NOT NULL DEFAULT 'equipment',
    entity_id    TEXT NOT NULL,
    file_name    TEXT NOT NULL,
    mime_type    TEXT,
    file_size    INTEGER DEFAULT 0,
    data         BLOB,
    created_at   TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_attachments_entity ON equipment_attachments(entity_type, entity_id);

-- ---------------------------------------------------------------------
-- Инвентаризация
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS inventory_sessions (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    start_date      DATE,
    end_date        DATE,
    location_id     TEXT,
    responsible_id  TEXT,
    status          TEXT DEFAULT 'open' CHECK (status IN ('open','closed','cancelled')),
    notes           TEXT,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS inventory_lines (
    id                    TEXT PRIMARY KEY,
    session_id            TEXT NOT NULL,
    equipment_id          TEXT,
    expected_location_id  TEXT,
    actual_location_id    TEXT,
    expected_container_id TEXT,
    actual_container_id   TEXT,
    presence              TEXT DEFAULT 'unknown',  -- present, absent, unknown
    condition             TEXT,
    notes                 TEXT,
    checked_at            TIMESTAMP,
    FOREIGN KEY (session_id) REFERENCES inventory_sessions(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_inventory_lines_session ON inventory_lines(session_id);

-- ---------------------------------------------------------------------
-- События заявок/ремонтов (аналог remonty_plus)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS repair_events (
    id          TEXT PRIMARY KEY,
    repair_id   TEXT NOT NULL,
    date        TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    author      TEXT,
    text        TEXT,
    status      TEXT,
    is_public   BOOLEAN DEFAULT 1,
    created_at  TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (repair_id) REFERENCES repairs(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_repair_events_repair ON repair_events(repair_id);

-- ---------------------------------------------------------------------
-- SNMP-профили устройств (аналог TBL_DEV_OID)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS device_oids (
    id                  TEXT PRIMARY KEY,
    device              TEXT,
    developer           TEXT,
    model               TEXT,
    location_oid        TEXT,
    netname_oid         TEXT,
    contact_oid         TEXT,
    model_oid           TEXT,
    serial_oid          TEXT,
    battery_time_oid    TEXT,
    battery_charge_oid  TEXT,
    battery_state_oid   TEXT,
    battery_replace_oid TEXT,
    uptime_oid          TEXT,
    mac_oid             TEXT,
    in_current_oid      TEXT,
    out_current_oid     TEXT,
    out_freq_oid        TEXT,
    output_load_oid     TEXT,
    output_status_oid   TEXT,
    selftest_oid        TEXT,
    selftest_day_oid    TEXT,
    temperature_oid     TEXT,
    temperature2_oid    TEXT,
    notes               TEXT,
    created_at          TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    UNIQUE(device, model)
);

-- ---------------------------------------------------------------------
-- Шаблоны документов
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS document_templates (
    id          TEXT PRIMARY KEY,
    code        TEXT UNIQUE NOT NULL,
    name        TEXT NOT NULL,
    body_html   TEXT,
    is_active   BOOLEAN DEFAULT 1,
    updated_at  TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- ---------------------------------------------------------------------
-- Версии схемы
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS schema_migrations (
    version    INTEGER PRIMARY KEY,
    applied_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
)BASESCHEMA";
    return QByteArray(sql);   // strlen по ' ' (sql - const char*)
}


// ---------------------------------------------------------------------
// Этап 18: класс-справочники моделей
// техники - 'затравка' из легаси-импорта BKO (SPR_* -> dictionaries).
// Новая база (basekomp.db) получает каталог сразу при первом старте,
// существующая - миграцией v21. Каждая строка защищена NOT EXISTS
// по (dict_type, name) - дубликаты исключены, пользовательские записи
// не тронуты (INSERT только при отсутствии совпадения).
// ---------------------------------------------------------------------
QByteArray classDictSql()
{
    const char* sql = R"CLASSDICT(

-- === printer ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3eb9565f-ce48-45c8-9992-3273f5d0bc34', 'printer', 'Canon LaserBase MF3228', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Canon LaserBase MF3228' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fb0c3015-7322-4469-9c61-5dc7dc58153a', 'printer', 'Canon LBP-810', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Canon LBP-810' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '78d0db93-2269-483d-90a3-12c8a5405c7b', 'printer', 'Epson FX-1000', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Epson FX-1000' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cab893df-017b-4473-af33-318a2c15c590', 'printer', 'Epson FX-1050', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Epson FX-1050' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd88e78ee-6a10-4780-83fd-cecf90adc870', 'printer', 'Epson FX-1050+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Epson FX-1050+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4802c619-b52d-48f2-af92-fe2d78755866', 'printer', 'EPSON LQ-2180 ESC/P 2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'EPSON LQ-2180 ESC/P 2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8ec72a06-7c96-455a-b24c-cc02be38405d', 'printer', 'Epson LX-300', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Epson LX-300' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1fa1ce33-9a9c-4ff4-8319-2253215a7806', 'printer', 'Epson Stylus 460', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Epson Stylus 460' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c4520283-1a6e-46a9-a9e3-8554c09fc2e8', 'printer', 'HP Color LaserJet 3500s', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP Color LaserJet 3500s' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'da5da1b6-bbc2-47e3-bcc2-42c50216d00c', 'printer', 'hp deskjet 3600 series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'hp deskjet 3600 series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '58b1ed7d-437c-4b97-befa-73a2b8607a58', 'printer', 'HP DeskJet 640 C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP DeskJet 640 C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c3331983-2e71-489f-95f8-796a4c41145a', 'printer', 'hp LaserJet 1010 Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'hp LaserJet 1010 Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '63b54220-4135-4ca6-aedf-2075b2377d81', 'printer', 'HP LaserJet 1018', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 1018' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '42f6c5e1-39d6-4375-832a-e85887245043', 'printer', 'HP LaserJet 1020', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 1020' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4670f426-adba-479c-a158-f92e7546c1b8', 'printer', 'HP LaserJet 1200 Series PCL', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 1200 Series PCL' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3f9b5344-0b8c-4c0f-88de-6fb693dd57f8', 'printer', 'HP LaserJet 1300', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 1300' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3ead3bbc-1ef8-4edb-8746-27735819aa59', 'printer', 'HP LaserJet 1320', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 1320' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f3a64eb3-c9c2-4b8c-918d-31de0c7bee94', 'printer', 'HP LaserJet 2420', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 2420' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1c58d648-34e0-4338-9168-c100c85a4591', 'printer', 'HP LaserJet 3500s', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet 3500s' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f213e295-8c3a-4ffb-bcf8-e00b5900344c', 'printer', 'HP LaserJet P3005DN', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'HP LaserJet P3005DN' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30b1b120-1038-4463-b362-27fd871f2ef9', 'printer', 'LaserJet 1200', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'LaserJet 1200' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '98a4a03d-3733-4a5b-af42-df0625197d1f', 'printer', 'LaserJet 2100', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'LaserJet 2100' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9dec3e73-d33d-430b-aad5-27f3601c7e58', 'printer', 'Minolta PageWorks/Pro 1100L', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Minolta PageWorks/Pro 1100L' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3d791685-c43a-452a-82dd-ca942bb9c141', 'printer', 'Oki ML 182 Elite (IBM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Oki ML 182 Elite (IBM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6f4f1fd0-3c3d-40c6-b39f-cf84c1b78954', 'printer', 'SCX-4100 SAMSUNG', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'SCX-4100 SAMSUNG' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e69d077b-df76-4d52-baa4-c54845fa3f1b', 'printer', 'Xerox DocuPrint P8ex PCL 5e', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'printer' AND name = 'Xerox DocuPrint P8ex PCL 5e' COLLATE NOCASE);

-- === mfu ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3cfe8d8e-27fe-4bd3-8517-fc64b6736133', 'mfu', 'HP LaserJet 3055', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mfu' AND name = 'HP LaserJet 3055' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '853a02de-d9f6-4c69-9f64-0eca81776150', 'mfu', 'SCX-4100 SAMSUNG', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mfu' AND name = 'SCX-4100 SAMSUNG' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e31f9795-6c14-4491-98eb-80e6fa9166c5', 'mfu', 'SCX-4200 SAMSUNG', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mfu' AND name = 'SCX-4200 SAMSUNG' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '205c6304-01d8-48e3-8e7a-478816ab46fc', 'mfu', 'SCX-5315F SAMSUNG', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mfu' AND name = 'SCX-5315F SAMSUNG' COLLATE NOCASE);

-- === kopir ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '724ab3c3-f596-4267-88a0-98a864711c20', 'kopir', 'Canon FC-108', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon FC-108' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '29b4ea82-c789-44b6-8f10-5862ef4a1220', 'kopir', 'Canon FC-128', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon FC-128' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9a3b636b-01b9-4154-ac33-19dc63c11847', 'kopir', 'Canon FC-208', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon FC-208' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd7da5d1b-cecc-4b92-a423-b8264be9a50a', 'kopir', 'Canon IR 2016J', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon IR 2016J' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30aabee7-407b-4032-bd32-7291af52d979', 'kopir', 'Canon iR-1510', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon iR-1510' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f2f19edc-7592-4f86-a7bc-77fd00584f75', 'kopir', 'Canon iR-1600', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon iR-1600' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '686c3f60-b87c-423f-826d-22c2f25cdb76', 'kopir', 'Canon NP-6512', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon NP-6512' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '790caeef-0cdf-44e6-a0c5-4a6741e14426', 'kopir', 'Canon NP-7161 +Platen Cover', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Canon NP-7161 +Platen Cover' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9db54c23-407f-47c0-a688-b02e0c85e897', 'kopir', 'KONICA Minolta 7115', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'KONICA Minolta 7115' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e9c4a4be-9779-4a05-8225-41ba31526141', 'kopir', 'MITA-KYOCERA KM-1620', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'MITA-KYOCERA KM-1620' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '48e7ae75-daba-443b-ae5a-6030c233f909', 'kopir', 'Nashuatec CP450+
( RICOH JP 5500 )', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Nashuatec CP450+
( RICOH JP 5500 )' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4f679824-69ac-4d0e-8d13-f8047c729bca', 'kopir', 'Nashuatec CP490+
( RICOH JP 8500 )', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Nashuatec CP490+
( RICOH JP 8500 )' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1377fb03-b2c9-4035-b5dd-0b5e2a437841', 'kopir', 'NASHUATEC DSM516f.', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'NASHUATEC DSM516f.' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f5fc2440-92c6-4be5-99b8-9eb527f28506', 'kopir', 'PANASONIC DP-1510P/1810P', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'PANASONIC DP-1510P/1810P' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7e4b7a66-86f5-4ea2-995a-dfa4c9048d9b', 'kopir', 'PANASONIC DP-1810F', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'PANASONIC DP-1810F' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1b7e4800-c1ac-4284-a018-d9ffa9bd28d1', 'kopir', 'PANASONIC FP-7813P', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'PANASONIC FP-7813P' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '86eeb2ed-1435-4446-a107-c448ab840a32', 'kopir', 'RICOH JP 1215', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'RICOH JP 1215' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8839c2f7-27dd-4795-bcf1-23acdf7f4cd9', 'kopir', 'RICOH JP 4500', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'RICOH JP 4500' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1f2c8f6f-96d3-4f00-a79d-d197a8febfa4', 'kopir', 'RICOH JP 750', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'RICOH JP 750' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a6c65cb1-d1ae-4848-8ad0-bc830106ff29', 'kopir', 'XEROX RX-5921', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'XEROX RX-5921' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd53d328b-8e08-4744-8e84-e75dda8cbd3e', 'kopir', 'XEROX WorkCentre M15', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'XEROX WorkCentre M15' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '186ebf2e-1b76-4bbc-9b60-405f3de44b13', 'kopir', 'Xerox WorkCentre M15i', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'kopir' AND name = 'Xerox WorkCentre M15i' COLLATE NOCASE);

-- === scaner ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '63cc6668-62b3-4bd0-9916-c60abf19255a', 'scaner', 'EPSON Perfection1240i', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'scaner' AND name = 'EPSON Perfection1240i' COLLATE NOCASE);

-- === monitor ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '80e120bc-911d-4d75-87c0-e3e8fc336bbd', 'monitor', 'Acer AL1716', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Acer AL1716' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e267d7be-345b-47f7-887f-842926501da7', 'monitor', 'Acer V173', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Acer V173' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'eca5038b-f7df-4309-a6c1-b1664c61d238', 'monitor', 'AL1716', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'AL1716' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ac0899c4-91aa-4a6d-b39e-0074f1b46aa0', 'monitor', 'AOC 919', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'AOC 919' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '915f1357-c5b6-4600-b610-6e2ce629ba2b', 'monitor', 'Asus VB171', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Asus VB171' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '60df5a7c-f184-42d5-a039-9668c990c12b', 'monitor', 'BenQ FP72E (Analog)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'BenQ FP72E (Analog)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '91a26ea9-7cc3-4bca-8038-c76c98349a14', 'monitor', 'BenQ G700 (Analog)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'BenQ G700 (Analog)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '06d96824-ae81-4d4f-a4a8-7f5c7718f0b2', 'monitor', 'BenQ G702AD', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'BenQ G702AD' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dda05a09-630a-4520-af85-1462ddfa69b7', 'monitor', 'Compaq 7500', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Compaq 7500' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '41688827-1cbb-4e03-b769-943a9a6f6c49', 'monitor', 'CTX PR705F Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'CTX PR705F Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '31d22327-8c1c-44ed-a8c5-54af334b66c5', 'monitor', 'Default Monitor', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Default Monitor' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bf9aab99-899e-47c1-b5e9-0c481e5d5cb5', 'monitor', 'Dell 828fi', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Dell 828fi' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '720e03bd-31ae-4b34-8e79-aa6a75736682', 'monitor', 'Generic Non-PnP Monitor', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Generic Non-PnP Monitor' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2425b75f-e9c8-4a29-9ff3-ab3a6ce99ea7', 'monitor', 'Hannstar HQ171', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Hannstar HQ171' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '91b9a11b-0bbe-49c2-a802-88248f1d3286', 'monitor', 'Hannstar JC199D', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Hannstar JC199D' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b34138d0-a963-44ca-9cc3-441afc5f5763', 'monitor', 'HP LE1901w', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'HP LE1901w' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f2e5999d-e33e-4ccb-a6e9-9eb3b3f13442', 'monitor', 'ImageQuest V570', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ImageQuest V570' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8edc1432-c7fa-4e7b-8ac4-6d2496ccf9bf', 'monitor', 'ImageQuest V570 (12082349)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ImageQuest V570 (12082349)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b4380087-9fc6-4dac-8325-937bbbc288fa', 'monitor', 'Intel(r) AIM External TV Encoder Driver 4 [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Intel(r) AIM External TV Encoder Driver 4 [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '96d58dab-e555-4eb3-bb0c-99d2ff136fc3', 'monitor', 'KVM4308', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'KVM4308' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ac382ddd-1bf3-4a13-b1cc-bf8f4e83dba3', 'monitor', 'LG Flatron ez T710BH', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG Flatron ez T710BH' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c8d32a77-5d42-4481-9766-b5db33c56e92', 'monitor', 'LG Flatron ez T710MH', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG Flatron ez T710MH' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7db29151-2c16-4622-b0b1-9cd2b780ccf1', 'monitor', 'LG Flatron ez T710PH', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG Flatron ez T710PH' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '921fd77d-0d42-4c7d-9bc8-de19a30a7fe6', 'monitor', 'LG Flatron L1730SF', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG Flatron L1730SF' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd6d73b8b-98e5-471b-84af-605067506135', 'monitor', 'LG L1952S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG L1952S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b7a13940-0772-4f50-b763-12db095c524b', 'monitor', 'LG StudioWorks 575N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG StudioWorks 575N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2b34c58a-3c50-40c5-babc-9a219f3bfe36', 'monitor', 'LG StudioWorks 775C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'LG StudioWorks 775C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c51f4a58-338d-4286-a9a3-76be387fda11', 'monitor', 'Lite-On/Litronic B1570MNST', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Lite-On/Litronic B1570MNST' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b8cc7be8-b122-4cb2-ad79-f3c298e27137', 'monitor', 'Lite-On/Litronic C1570MNSL/T', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Lite-On/Litronic C1570MNSL/T' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3c713e2f-180a-4fbc-b1c2-bf4c8687a3cc', 'monitor', 'Philips 107P5 (LF3)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Philips 107P5 (LF3)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e6f09663-0c32-440a-b226-57fa012fd959', 'monitor', 'PHL091B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'PHL091B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2fcb1e93-1346-4161-8448-251115169f6b', 'monitor', 'Plug and Play Monitor [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Plug and Play Monitor [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '85bce9e2-ed26-47bd-8979-c8cc850c04dc', 'monitor', 'Plug and Play монитор [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Plug and Play монитор [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ee4b4282-a422-429e-8063-ee4a0ca92e40', 'monitor', 'Power Cyber Prestigio P151', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Power Cyber Prestigio P151' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ff39524e-3005-44aa-a101-aec04b8c4b1d', 'monitor', 'Proview 17''', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Proview 17''' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a025ec13-3697-4e40-b005-4f87c5cd8203', 'monitor', 'Proview 777(N) / 786(N)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Proview 777(N) / 786(N)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9c3bd013-d52a-4fb2-ae7a-d4595baffe17', 'monitor', 'Rolsen', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Rolsen' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7454fb39-0628-43c8-bf7a-ba1d9f200cbc', 'monitor', 'Sampo AlphaScan 15', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Sampo AlphaScan 15' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '69c4e120-1458-480a-a31a-586116527d3c', 'monitor', 'Samsung LTN154XA-L01', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung LTN154XA-L01' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '488a9cdc-b098-4e7b-9f0d-31e44d00c9dd', 'monitor', 'Samsung SAMTRON 55(M)E (Plus)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SAMTRON 55(M)E (Plus)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5a44342b-cf76-41d2-bf43-9fc27e29d397', 'monitor', 'Samsung SyncMaster 501s/551s/551v/MagicSyncMaster CM151A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 501s/551s/551v/MagicSyncMaster CM151A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '983298e5-2466-4661-9c04-443c71735c7d', 'monitor', 'Samsung SyncMaster 550b', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 550b' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd76365c0-e8ac-441a-b505-09c39f48b036', 'monitor', 'Samsung SyncMaster 700NF/707NF/757NF(T)/MagicSyncMaster CN177A(P)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 700NF/707NF/757NF(T)/MagicSyncMaster CN177A(P)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ed4b6263-07d3-447a-9abf-74c77700b8fd', 'monitor', 'Samsung SyncMaster 703DF(X)/753DF(X)/783DF(X)/MagicSyncMaster CD173A(T)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 703DF(X)/753DF(X)/783DF(X)/MagicSyncMaster CD173A(T)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '68bac09a-e048-4827-8e72-b8096797a0fd', 'monitor', 'Samsung SyncMaster 713MB/763MB/MagicSyncMaster CD173D(P)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 713MB/763MB/MagicSyncMaster CD173D(P)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '29e76204-1669-4bf8-a5b6-0944b42cb505', 'monitor', 'Samsung SyncMaster 740N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 740N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd48be97c-286f-47a0-87b4-896256981791', 'monitor', 'Samsung SyncMaster 788DF/793DF(X)/793MB', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 788DF/793DF(X)/793MB' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f28be824-5f20-43ce-8063-f07330954483', 'monitor', 'Samsung SyncMaster 795DF/795MB/MagicSyncMaster CD175GP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samsung SyncMaster 795DF/795MB/MagicSyncMaster CD175GP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '45ee419f-d3f6-4892-9472-ebe8bc114226', 'monitor', 'Samtron 56E/56V/57E', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Samtron 56E/56V/57E' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '55bbb619-821b-43e2-9e91-42f01668c874', 'monitor', 'SyncMaster 943 N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'SyncMaster 943 N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '035a33a1-5c7d-44e7-9498-92d8b9b0447f', 'monitor', 'SyncMasterHMDQ862649 [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'SyncMasterHMDQ862649 [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bdfe9ede-7fac-4c2a-8cd7-853930e62c4e', 'monitor', 'ViewSonic VA702b', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ViewSonic VA702b' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '711eabb4-b654-45c9-849c-c57e1d8ccd70', 'monitor', 'ViewSonic VA703-3 Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ViewSonic VA703-3 Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dcf03b5f-df5c-405c-b625-65fd51581dfc', 'monitor', 'ViewSonic VE510', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ViewSonic VE510' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '588be4ed-bee7-456b-ba94-6a3e9e606d25', 'monitor', 'ViewSonic VE510b-4/VE510s-4 [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ViewSonic VE510b-4/VE510s-4 [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '942e83a0-d0f3-415f-b646-315ecaec0a36', 'monitor', 'ViewSonic VE510s-4', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ViewSonic VE510s-4' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3297d999-8ff8-4cee-825c-775f267451aa', 'monitor', 'ViewSonic VG721m', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'ViewSonic VG721m' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cfa2f14e-05d2-4cf4-97e8-619afb0828f2', 'monitor', 'Модуль подключения монитора [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Модуль подключения монитора [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '03fa495b-9909-4b46-8b4b-2906b124dd7a', 'monitor', 'Монитор по умолчанию', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Монитор по умолчанию' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b71bcc79-9470-4d7a-824d-95baca4f7ae4', 'monitor', 'Универсальный монитор PnP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Универсальный монитор PnP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '461683ae-1982-4aac-964a-6968c47dc31c', 'monitor', 'Универсальный монитор PnP [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'monitor' AND name = 'Универсальный монитор PnP [NoDB]' COLLATE NOCASE);

-- === ibp ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0def69b3-167a-4a1b-8cbc-caed4af3169b', 'ibp', 'APC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ibp' AND name = 'APC' COLLATE NOCASE);

-- === mouse ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e60f28f4-f6c3-47ef-afd4-1e3a6fdd071e', 'mouse', 'Genius NetScroll+ Optical', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Genius NetScroll+ Optical' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'afa4978f-1fe7-4ea2-a581-6052766eb20c', 'mouse', 'HID-compliant mouse', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'HID-compliant mouse' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '08f10866-205d-42e8-9228-da0f08865aa7', 'mouse', 'HID-совместимая мышь', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'HID-совместимая мышь' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0dac1f52-30d4-4970-b4e3-5fd5b9a1bb6c', 'mouse', 'Microsoft PS/2 Mouse', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Microsoft PS/2 Mouse' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '13177160-fcbf-4d41-a017-ce5e5e0610eb', 'mouse', 'Microsoft PS/2 Port Mouse (IntelliPoint)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Microsoft PS/2 Port Mouse (IntelliPoint)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3d49c606-3512-41a5-bf00-653ec181f2d9', 'mouse', 'Microsoft PS/2 мышь', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Microsoft PS/2 мышь' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c18a8836-7497-4400-b8ea-4cbeab4e07bc', 'mouse', 'Mouse Genius NetScroll+ / Power Scroll+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Mouse Genius NetScroll+ / Power Scroll+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7928d39b-1d96-4c1e-9a6c-f4c100f62ea7', 'mouse', 'PS/2 Compatible Mouse', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'PS/2 Compatible Mouse' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f20b5f64-8492-4d39-a9d7-fa58113027e2', 'mouse', 'PS/2-совместимая мышь', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'PS/2-совместимая мышь' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '081f0384-d285-4b8c-87e7-bef817f11633', 'mouse', 'PS/2-совместимый порт для мыши', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'PS/2-совместимый порт для мыши' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5cf7c971-e68f-4d18-94ef-402b7e5445a9', 'mouse', 'USB-устройство ввода', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'USB-устройство ввода' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0d231628-5d30-4138-b0dd-e5dad6e8ec5b', 'mouse', 'Мышь Logitech для порта PS/2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Мышь Logitech для порта PS/2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '21068ff6-72b8-4405-92fe-f5c6a0e423cb', 'mouse', 'Мышь Microsoft IntelliMouse для посл. порта', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Мышь Microsoft IntelliMouse для посл. порта' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c59037d2-9aec-4afa-9da0-ad7fcc325078', 'mouse', 'Мышь PS/2-совместимая', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Мышь PS/2-совместимая' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ecfa24cc-321c-4080-9a52-44392e099f97', 'mouse', 'Стандартная мышь для COM-порта', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Стандартная мышь для COM-порта' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '05f57012-5017-45e6-9299-a80fc66d2bab', 'mouse', 'Стандартная мышь для порта PS/2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mouse' AND name = 'Стандартная мышь для порта PS/2' COLLATE NOCASE);

-- === keyboard ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd77b3a50-3702-42d9-8ec1-67d32a286486', 'keyboard', 'Chicony', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Chicony' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e2663260-fb1e-4733-8bfd-17dd09c1b87d', 'keyboard', 'Enhanced (101- or 102-key)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Enhanced (101- or 102-key)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7cc5a0ea-5e96-45e7-9fa9-e0f7c0e9c6ca', 'keyboard', 'HID Keyboard Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'HID Keyboard Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0fa25be2-a62f-450e-9a6a-4a549d0d67f4', 'keyboard', 'Keyboard Device Filter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Keyboard Device Filter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4edf3070-9c18-4170-bbfe-1cb8fa9c21c1', 'keyboard', 'PC/AT Enhanced PS/2 Keyboard (101/102-Key)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'PC/AT Enhanced PS/2 Keyboard (101/102-Key)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f3058008-0d88-4374-a9ce-cf2583d4e28a', 'keyboard', 'Standard 101/102-Key or Microsoft Natural PS/2 Keyboard', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Standard 101/102-Key or Microsoft Natural PS/2 Keyboard' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8b530446-038b-4c6e-80d1-03d98eb306fd', 'keyboard', 'Клавиатура HID', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Клавиатура HID' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5bc9c605-2ebf-4e52-be77-d2cd5abca5e7', 'keyboard', 'Расширенная клавиатура PS/2 PC/AT (101/102 клавиши)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Расширенная клавиатура PS/2 PC/AT (101/102 клавиши)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd0ab98a4-4406-44a6-9325-0d826cdb037e', 'keyboard', 'Стандартная (101/102 клавиши) или клавиатура PS/2 Microsoft Natural', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Стандартная (101/102 клавиши) или клавиатура PS/2 Microsoft Natural' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '65084a23-8a0b-4518-b086-c1e3a89eb598', 'keyboard', 'Стандартная клавиатура 101/102 или Microsoft Natural', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Стандартная клавиатура 101/102 или Microsoft Natural' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7e3fbc16-24d1-4ddd-84b5-c518a519ae53', 'keyboard', 'Стандартная клавиатура PS/2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'keyboard' AND name = 'Стандартная клавиатура PS/2' COLLATE NOCASE);

-- === phone ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '125d8b93-b50f-437b-b207-78f246e9379a', 'phone', 'Siemens Gigaset', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'phone' AND name = 'Siemens Gigaset' COLLATE NOCASE);

-- === fax ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '702fb959-79a5-4538-b9b7-3ce5ce262692', 'fax', 'fax', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'fax' AND name = 'fax' COLLATE NOCASE);

-- === photo ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '648dab3d-7cef-4a00-be36-4730f1fa9058', 'photo', 'Canon PowerShot A520', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'photo' AND name = 'Canon PowerShot A520' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c903eec1-3652-4a3e-a979-291219c7a80c', 'photo', 'Canon PowerShot A630', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'photo' AND name = 'Canon PowerShot A630' COLLATE NOCASE);

-- === sound ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bb0823f6-e20f-4fa6-b0dd-e69a5d919edd', 'sound', 'Analog Devices AD1888 @ Intel 82801FB ICH6 - AC''97 Audio Controller [C-0]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1888 @ Intel 82801FB ICH6 - AC''97 Audio Controller [C-0]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5880e7bf-b5dc-4c66-bdc3-100ec5ef78fb', 'sound', 'Analog Devices AD1888 @ SiS 7012 Audio Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1888 @ SiS 7012 Audio Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '97ef79eb-be64-4021-bc88-450410e34cbb', 'sound', 'Analog Devices AD1888 @ VIA AC 97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1888 @ VIA AC 97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '66114429-babc-420f-83f6-8d980a8ffa46', 'sound', 'Analog Devices AD1888 @ VIA AC''97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1888 @ VIA AC''97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9ff04de1-db1d-4ef0-9582-0e582003bd36', 'sound', 'Analog Devices AD1986A @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1986A @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '298b584c-dc2f-4019-8580-9e28dcda478e', 'sound', 'Analog Devices AD1986A @ nVIDIA MCP51 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1986A @ nVIDIA MCP51 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2a83f67a-b017-4ad5-9934-40ccdede6857', 'sound', 'Analog Devices AD1986A @ nVIDIA nForce 410 (MCP51) - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1986A @ nVIDIA nForce 410 (MCP51) - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7dbe9f0e-7ece-47cb-9b1f-934c4b645145', 'sound', 'Analog Devices AD1986A @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1986A @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '04bbcd86-003b-4467-b143-ef295503bdb8', 'sound', 'Analog Devices AD1986A @ VIA VT8237A High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1986A @ VIA VT8237A High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '40b60d3a-9866-4e49-bb0d-c8d1c1c03478', 'sound', 'Analog Devices AD1986A @ VIA VT8237A/8251 High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Analog Devices AD1986A @ VIA VT8237A/8251 High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6eb4d1ad-ff66-4187-9d6a-33ae3086db53', 'sound', 'AVerMedia TV Series Device - Bt878 Audio Section', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'AVerMedia TV Series Device - Bt878 Audio Section' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '87028a01-4b39-4dea-b669-26e5fd102696', 'sound', 'C-Media CMI8738/C3DX Audio Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'C-Media CMI8738/C3DX Audio Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4f7a4cb4-9005-48cc-b901-e9bfa27fa2b3', 'sound', 'C-Media CMI9739(A) @ SiS 7012 Audio Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'C-Media CMI9739(A) @ SiS 7012 Audio Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9d881c27-d937-44cb-9114-45d3fc3aa061', 'sound', 'C-Media CMI9739A/9761 @ nVIDIA MCP2 - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'C-Media CMI9739A/9761 @ nVIDIA MCP2 - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3882e576-f832-471e-9e34-c06f01eaf2ca', 'sound', 'C-Media CMI9739A/9761 @ VIA AC''97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'C-Media CMI9739A/9761 @ VIA AC''97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b0514c85-a611-4a46-80a0-f32f134de87a', 'sound', 'Cirrus Logic CS4614/22/24 CrystalClear SoundFusion Audio Accelerator', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Cirrus Logic CS4614/22/24 CrystalClear SoundFusion Audio Accelerator' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5f40164f-0e4e-4e31-8178-92180ff1426d', 'sound', 'Creative 128  4810', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Creative 128  4810' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cb2411bf-c9ca-4a51-836b-34f447290ac6', 'sound', 'Creative Audigy  5.1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Creative Audigy  5.1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '18fc0a11-34f6-4449-a8a8-ae95e368b477', 'sound', 'Creative Audigy 2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Creative Audigy 2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '903a74d3-77e1-4880-bdf3-5d63f7560a27', 'sound', 'Creative Live 5.1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Creative Live 5.1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0633b554-6bb2-4396-a821-4c7f45d1dc43', 'sound', 'Creative SB PCI128 (Ensoniq ES1370) Sound Card', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Creative SB PCI128 (Ensoniq ES1370) Sound Card' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '798377ea-a297-495d-92fc-ed0a0db58a7a', 'sound', 'Creative SB PCI128 (Ensoniq ES5880) Sound Card', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Creative SB PCI128 (Ensoniq ES5880) Sound Card' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a7cb2b7b-5b22-4c94-a974-0aef4e1e6b19', 'sound', 'ESS 1930 / 1938 / C-Media 8738-SX 4 channels', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'ESS 1930 / 1938 / C-Media 8738-SX 4 channels' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e81e5b34-4129-47b3-88ae-091f6ad87a0e', 'sound', 'Genius Live 5.1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Genius Live 5.1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '722ae46d-7861-4a58-83aa-483a76171985', 'sound', 'Genius Live 5.1 6c DVD', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Genius Live 5.1 6c DVD' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f4c0ab31-8501-445c-abe3-1e8cbed28f3c', 'sound', 'ICEnsemble ICE1232 / VIA VT1611A @ VIA AC 97 Audio Controller [H]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'ICEnsemble ICE1232 / VIA VT1611A @ VIA AC 97 Audio Controller [H]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fc4717c4-057b-41e8-aa5e-c24b7d5cdc72', 'sound', 'ICEnsemble ICE1232 / VIA VT1611A @ VIA AC''97 Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'ICEnsemble ICE1232 / VIA VT1611A @ VIA AC''97 Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '75a2954e-7e19-41fb-8ada-19fcd4b2e018', 'sound', 'ICEnsemble ICE1232 / VIA VT1611A @ VIA AC''97 Audio Controller [H]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'ICEnsemble ICE1232 / VIA VT1611A @ VIA AC''97 Audio Controller [H]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bfb1613e-51c0-4e88-8760-99f8dab7580a', 'sound', 'Intel 82801BA(M) ICH2 - AC''97 Audio Controller [B-5]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801BA(M) ICH2 - AC''97 Audio Controller [B-5]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bf668b44-0137-4f40-af54-af054bf11691', 'sound', 'Intel 82801DB(M) ICH4(-M) - AC''97 Audio Controller [A-1]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801DB(M) ICH4(-M) - AC''97 Audio Controller [A-1]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4ce0ec7f-1831-4486-a837-b35152e9144e', 'sound', 'Intel 82801DB(M) ICH4(-M) - AC''97 Audio Controller [B-0]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801DB(M) ICH4(-M) - AC''97 Audio Controller [B-0]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9124e05b-7f7a-4518-87bf-0dc97f36a874', 'sound', 'Intel 82801EB ICH5 - AC 97 Audio Controller [A-2/A-3]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801EB ICH5 - AC 97 Audio Controller [A-2/A-3]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '594095b4-5893-4e1c-9cc2-72bdcdd71cf7', 'sound', 'Intel 82801EB ICH5 - AC''97 Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801EB ICH5 - AC''97 Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c94123bd-a2ce-49a2-928d-5840a134bb9d', 'sound', 'Intel 82801EB ICH5 - AC''97 Audio Controller [A-2/A-3]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801EB ICH5 - AC''97 Audio Controller [A-2/A-3]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4a7b7786-ec19-49cd-a7d9-3006d098aa3d', 'sound', 'Intel 82801JB ICH10 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Intel 82801JB ICH10 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c26ec52f-199c-4e74-9250-3bcb510e6c27', 'sound', 'nVIDIA GP107 HDMI/DP @ nVIDIA GP107 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'nVIDIA GP107 HDMI/DP @ nVIDIA GP107 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2f15c194-1145-4a14-befb-fb6b0ec4cb79', 'sound', 'nVIDIA HDMI @ nVIDIA MCP78 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'nVIDIA HDMI @ nVIDIA MCP78 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5c622ada-cdbb-4df5-b011-2085dbc6629a', 'sound', 'NVIDIA High Definition Audio Wa', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'NVIDIA High Definition Audio Wa' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cf61d1dd-7fdb-4752-a839-79fd269f9135', 'sound', 'nVIDIA MCP2 - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'nVIDIA MCP2 - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1f5b7ae5-5774-4b63-a793-1671e1bff28a', 'sound', 'nVIDIA MCP2-S - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'nVIDIA MCP2-S - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b1acbeb4-5b66-4d48-9b36-54e807a765dc', 'sound', 'nVIDIA MCP2-S - Audio Processing Unit (Dolby Digital)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'nVIDIA MCP2-S - Audio Processing Unit (Dolby Digital)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7a0b1e83-eaf2-4703-a8fb-4f37d6c09149', 'sound', 'Realtek AC''97 Audio [NoDB]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek AC''97 Audio [NoDB]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aacfa89e-9f41-483d-a893-f24b1583f46b', 'sound', 'Realtek ALC200(P)/ALC201(A) @ Intel 82801BA ICH2 - AC 97 Audio Controller [B-5]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC200(P)/ALC201(A) @ Intel 82801BA ICH2 - AC 97 Audio Controller [B-5]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5ecc9861-c550-459c-8621-3ec5ff765187', 'sound', 'Realtek ALC200(P)/ALC201(A) @ Intel 82801BA ICH2 - AC''97 Audio Controller [B-5]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC200(P)/ALC201(A) @ Intel 82801BA ICH2 - AC''97 Audio Controller [B-5]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd4cd620c-d34c-455e-a8e3-e02bd9fb92d3', 'sound', 'Realtek ALC650 @ Intel 82801DB ICH4 - AC 97 Audio Controller [B-0]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC650 @ Intel 82801DB ICH4 - AC 97 Audio Controller [B-0]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '03ce0bf4-2d38-4c6e-ba95-494a03a7c034', 'sound', 'Realtek ALC650 @ Intel 82801DB ICH4 - AC''97 Audio Controller [B-0]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC650 @ Intel 82801DB ICH4 - AC''97 Audio Controller [B-0]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '04d949a2-079d-4adc-b40a-28121fa68133', 'sound', 'Realtek ALC650 @ SiS 7012 Audio Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC650 @ SiS 7012 Audio Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1f4341a8-4f26-472d-8903-9ddb038c7a54', 'sound', 'Realtek ALC655 @ Intel 82801DB ICH4 - AC''97 Audio Controller [B-0]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ Intel 82801DB ICH4 - AC''97 Audio Controller [B-0]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4befabb0-f8aa-47bb-b409-1d6d262ec111', 'sound', 'Realtek ALC655 @ Intel 82801EB ICH5 - AC 97 Audio Controller [A-2/A-3]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ Intel 82801EB ICH5 - AC 97 Audio Controller [A-2/A-3]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '04359b88-b22d-46a1-adea-b58045dc2cf1', 'sound', 'Realtek ALC655 @ Intel 82801EB ICH5 - AC''97 Audio Controller [A-2/A-3]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ Intel 82801EB ICH5 - AC''97 Audio Controller [A-2/A-3]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e4121ede-5d78-4cd5-beda-c98c9e4abac4', 'sound', 'Realtek ALC655 @ nVIDIA MCP2 - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ nVIDIA MCP2 - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e1b4dc7d-6b0b-4cf1-a953-24c8a7e4fc15', 'sound', 'Realtek ALC655 @ nVIDIA MCP51 - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ nVIDIA MCP51 - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1e6e8fe7-d936-4117-b9bf-47ab26ae79fd', 'sound', 'Realtek ALC655 @ nVIDIA nForce 410 (MCP51) - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ nVIDIA nForce 410 (MCP51) - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e0105238-01a3-47ba-bea7-80f3d082078a', 'sound', 'Realtek ALC655 @ nVIDIA nForce3 250 (CK8S) - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ nVIDIA nForce3 250 (CK8S) - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b2ffd30e-fd84-411e-b0f4-4b0d43a86b8e', 'sound', 'Realtek ALC655 @ SiS 7012 Audio Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ SiS 7012 Audio Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b3109f0f-1db3-449a-bbc6-5e3e41009b98', 'sound', 'Realtek ALC655 @ VIA AC 97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ VIA AC 97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '53dc2049-b1ef-4f52-bfd8-2ad66f018466', 'sound', 'Realtek ALC655 @ VIA AC''97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC655 @ VIA AC''97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5322709b-39b6-4736-894e-3db481058828', 'sound', 'Realtek ALC660 @ Intel 82801HBM ICH8M - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC660 @ Intel 82801HBM ICH8M - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd2e0621a-0d7d-4b12-900d-9058d77bc474', 'sound', 'Realtek ALC662 @ ATI SB600 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC662 @ ATI SB600 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1dd8669d-5e8a-4853-b43f-54ab3fa65b1d', 'sound', 'Realtek ALC662 @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC662 @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f2e32b88-87ae-4058-9e72-8f50747e94c5', 'sound', 'Realtek ALC662 @ Intel 82801JB ICH10 - High Definition Audio Controller [B-0]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC662 @ Intel 82801JB ICH10 - High Definition Audio Controller [B-0]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3e081160-1f26-4355-b4e6-ace52f0fc613', 'sound', 'Realtek ALC662 @ nVIDIA MCP68 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC662 @ nVIDIA MCP68 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '96d886fb-148c-44c5-9d0a-a399ce679c9a', 'sound', 'Realtek ALC662 @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC662 @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '53df556c-9563-4d55-a09f-fa784cbcd61f', 'sound', 'Realtek ALC662 @ SiS High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC662 @ SiS High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '45b68290-0389-4842-b3b4-5cdcded07075', 'sound', 'Realtek ALC850 @ nVIDIA nForce4 SLI (CK8-04) - Audio Codec Interface', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC850 @ nVIDIA nForce4 SLI (CK8-04) - Audio Codec Interface' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '03f73778-43eb-4607-9f50-abf56420fb4b', 'sound', 'Realtek ALC850 @ VIA AC''97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC850 @ VIA AC''97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ad8c1bf9-9dc4-4fe6-b150-632c732dc2a1', 'sound', 'Realtek ALC861 @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC861 @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '924ea459-350c-42a5-aa14-a3eba71c6eee', 'sound', 'Realtek ALC880(D) @ nVIDIA MCP51 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC880(D) @ nVIDIA MCP51 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '71005107-ef8a-4daa-a9b1-be5d5a739fad', 'sound', 'Realtek ALC880(D) @ nVIDIA nForce 430 (MCP51) - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC880(D) @ nVIDIA nForce 430 (MCP51) - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd94648d0-cf1a-417b-af0f-34b9ab118798', 'sound', 'Realtek ALC883 @ ATI SB600 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC883 @ ATI SB600 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '17a23f9b-d407-4215-a7f7-3014d885aac1', 'sound', 'Realtek ALC883 @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC883 @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f4796ef4-f5f0-40de-ac18-737c0b1316ed', 'sound', 'Realtek ALC883 @ Unknown', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC883 @ Unknown' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cd081110-c801-4f89-b278-5b93a1fd6cd5', 'sound', 'Realtek ALC887 @ Intel Ibex Peak PCH - High Definition Audio Controller [B3]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek ALC887 @ Intel Ibex Peak PCH - High Definition Audio Controller [B3]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c8b4dbfa-6706-4b04-bb72-53db908b2a1d', 'sound', 'Realtek HD Audio output', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek HD Audio output' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aa919308-5b54-4dd4-8f33-ddaeaec7b2c7', 'sound', 'Realtek RL5383/ALC100(P) @ Intel 82801AA I/O Controller Hub - AC 97 Audio Controller [B-1]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek RL5383/ALC100(P) @ Intel 82801AA I/O Controller Hub - AC 97 Audio Controller [B-1]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cadbff84-2b82-481d-bf1b-e53c9d396bc4', 'sound', 'Realtek RL5383/ALC100(P) @ Intel 82801AA I/O Controller Hub - AC''97 Audio Adapter [B-1]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek RL5383/ALC100(P) @ Intel 82801AA I/O Controller Hub - AC''97 Audio Adapter [B-1]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '73fb4d39-9a7e-4435-9cf6-d9236eff716a', 'sound', 'Realtek RL5383/ALC100(P) @ Intel 82801BA ICH2 - AC''97 Audio Controller [B-5]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek RL5383/ALC100(P) @ Intel 82801BA ICH2 - AC''97 Audio Controller [B-5]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9241e35b-6c45-4622-924b-715276bf07b2', 'sound', 'Realtek RL5383/ALC100(P) @ VIA AC 97 Audio Controller [H]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek RL5383/ALC100(P) @ VIA AC 97 Audio Controller [H]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '280baf8e-8227-4a93-a5fa-c21b82e48843', 'sound', 'Realtek RL5383/ALC100(P) @ VIA AC''97 Audio Controller [H]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek RL5383/ALC100(P) @ VIA AC''97 Audio Controller [H]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aa5174ce-6b17-446d-830f-ed156eaba43b', 'sound', 'Realtek Unknown @ ATI SB600 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek Unknown @ ATI SB600 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '29423f8c-8551-45cc-9dd8-b1ea053509fa', 'sound', 'Realtek Unknown @ nVIDIA MCP61 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Realtek Unknown @ nVIDIA MCP61 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c654d6dd-aca5-4f7d-ab88-0dd8fc1031bc', 'sound', 'SiS 7012 Audio Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'SiS 7012 Audio Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5032af0d-31e6-4c13-812f-38cdebde7263', 'sound', 'VIA AC''97 Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'VIA AC''97 Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '23b87d27-1def-4ca7-b932-bd071b173dd4', 'sound', 'VIA AC''97 Audio Controller [H]', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'VIA AC''97 Audio Controller [H]' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '716f7bcd-cc38-45a2-97b3-92906aec1e49', 'sound', 'VIA AC''97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'VIA AC''97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4f835db2-49c5-4f86-b2fd-26383b73b795', 'sound', 'VIA VT1617(A) @ VIA AC''97 Enhanced Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'VIA VT1617(A) @ VIA AC''97 Enhanced Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0fa4e3ee-ef0b-4bb7-a234-a93e4dfe5924', 'sound', 'VIA VT1708B @ Intel 82801JB ICH10 - High Definition Audio Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'VIA VT1708B @ Intel 82801JB ICH10 - High Definition Audio Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ca842ff3-1fe0-4c25-a2ba-bed9872987de', 'sound', 'Voice Modem Wave #00 Handset', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Voice Modem Wave #00 Handset' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ec6faeda-4c1e-4c93-b077-b3b6645b1650', 'sound', 'Аудио устройства USB', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'sound' AND name = 'Аудио устройства USB' COLLATE NOCASE);

-- === optical ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd7bcc857-ad2a-45db-8b4a-fd2a7c7c148b', 'optical', '_NEC CD-ROM CD-3002A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = '_NEC CD-ROM CD-3002A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7a86d4e5-8e96-41f3-8faa-dabe68dae00d', 'optical', '_NEC DV-5800E', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = '_NEC DV-5800E' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd7781605-240d-4f8b-8660-42a3cc12a6d7', 'optical', '_NEC DVD_RW ND-3550A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = '_NEC DVD_RW ND-3550A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '77e821cc-5a31-4ab2-945e-0248e656d68f', 'optical', '_NEC DVD_RW ND-3570A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = '_NEC DVD_RW ND-3570A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ae4bb9a0-9c5f-4e76-a1cf-c1894b24b758', 'optical', '_PEEONEER', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = '_PEEONEER' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2c6bac11-3821-4733-9242-184151c12bff', 'optical', 'AOPEN COM5232/AAH PRO', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'AOPEN COM5232/AAH PRO' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '90719666-b2ab-483b-bdf1-e7f6e71ac6da', 'optical', 'ASUS CRW-5232AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'ASUS CRW-5232AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '496a4bf7-681e-45d6-94a4-f4fa639855a1', 'optical', 'ASUS DVD-E616A3', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'ASUS DVD-E616A3' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e96c0364-e734-49af-9e9c-c067c3c9abf6', 'optical', 'ATAPI iHAS124 F', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'ATAPI iHAS124 F' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9f2723cb-bf7b-40f4-b73e-5e32ac9fcb67', 'optical', 'ATAPI-CD ROM-DRIVE-52MAX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'ATAPI-CD ROM-DRIVE-52MAX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cea41705-78e2-4847-980b-44522eb8eaff', 'optical', 'BENQ COMBO CB523C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'BENQ COMBO CB523C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '91e8a519-0f28-42e4-a44e-74e606414ae2', 'optical', 'CD 52x ASUStec', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'CD 52x ASUStec' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4214999a-54d7-4b9d-946a-10e3cc8d5db3', 'optical', 'CD 52x LG', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'CD 52x LG' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '409fc473-bde8-4ccb-9f04-0eb9ceaa3d65', 'optical', 'CD 52x MSI', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'CD 52x MSI' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3c114a54-8f6a-4f52-9b1d-f60205d24aaf', 'optical', 'CD 52x Nec', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'CD 52x Nec' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2f7b29d1-4759-4c78-939e-23247afd71ae', 'optical', 'CD 52x Sony', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'CD 52x Sony' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cad53206-e1ab-40b6-b62f-66f2106ff671', 'optical', 'CD 52x Teac', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'CD 52x Teac' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2d06729e-1c67-40a4-ab1a-16941f1f587b', 'optical', 'COMBO IDE5232CO', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'COMBO IDE5232CO' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '224ccae7-7f7e-43e0-a50a-2525c992010e', 'optical', 'COMPAQ CRD-8402B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'COMPAQ CRD-8402B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1c7edc74-847e-4b93-be9d-9094496d1cff', 'optical', 'DVD', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'DVD' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b9c88336-85b7-4d32-9dec-0f25954023f9', 'optical', 'FREECOM_ DVD+/-RW16B6', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'FREECOM_ DVD+/-RW16B6' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7ffca133-4d9e-4575-935d-d1e37868a3a9', 'optical', 'GBOX GP67SPQ3W SCSI CdRom Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'GBOX GP67SPQ3W SCSI CdRom Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8e44ec19-ce76-4672-bff6-5f54f2a9080b', 'optical', 'HL-DT-ST CD-ROM GCR-8520B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST CD-ROM GCR-8520B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '10eae3f5-f739-406c-96f7-b11bc5b7c5da', 'optical', 'HL-DT-ST CD-ROM GCR-8522B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST CD-ROM GCR-8522B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a2041ec0-9c5b-42f8-8a68-609f497034d0', 'optical', 'HL-DT-ST CD-ROM GCR-8523B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST CD-ROM GCR-8523B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '487ae3ee-d956-46b5-9399-64109f0695d1', 'optical', 'HL-DT-ST DVD-RAM GSA-H20L', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST DVD-RAM GSA-H20L' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ee2766fe-3659-4444-9280-770a6e14f59a', 'optical', 'HL-DT-ST DVDRAM GH22NS50', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST DVDRAM GH22NS50' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5c259321-5c01-4145-9497-041deb517100', 'optical', 'HL-DT-ST DVDRAM GSA-H42L', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST DVDRAM GSA-H42L' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fbadeab4-c7c4-4f06-857e-ffbbb0353f07', 'optical', 'HL-DT-ST DVDRAM GT20N USB Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'HL-DT-ST DVDRAM GT20N USB Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cdb9328f-a737-4076-8a27-c6631cd76ce5', 'optical', 'hp CDDVDW TS-H653R ATA Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'hp CDDVDW TS-H653R ATA Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e808600c-6e14-4f4d-9c62-a6f131770841', 'optical', 'hp DVD RAM UJ892', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'hp DVD RAM UJ892' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '28a6edf4-2c3f-4226-afad-d5ba6eb3f174', 'optical', 'LG CD-ROM CRD-8521B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'LG CD-ROM CRD-8521B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b97a88f4-f2f1-4528-9283-b0ae5857faf7', 'optical', 'LG CD-ROM CRD-8522B', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'LG CD-ROM CRD-8522B' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'beec019d-536e-41e1-bb92-6e2bd6ca6cec', 'optical', 'LITE-ON CD-ROM LTN-529S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'LITE-ON CD-ROM LTN-529S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7f1aec38-4a14-4e1b-b888-b8a24650b448', 'optical', 'LITE-ON CD-RW SOHR-5238S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'LITE-ON CD-RW SOHR-5238S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '56d78947-ec23-431b-a490-6f1bd028eabb', 'optical', 'LITEON CD-ROM LTN526', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'LITEON CD-ROM LTN526' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1e9bc6d1-7bd5-45d7-b64c-bd615ba2c55b', 'optical', 'MATSHITA CD-RW CW-7586', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'MATSHITA CD-RW CW-7586' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '009309f4-f398-493a-8a63-609d85ff0e76', 'optical', 'MATSHITA DVD-RAM UJ880AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'MATSHITA DVD-RAM UJ880AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'df58b4eb-d36a-462c-bbf7-8a0037fef6cc', 'optical', 'MITSUMI CD-ROM FX54++M', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'MITSUMI CD-ROM FX54++M' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0b654ac0-10ec-4430-a82e-4685f3b12ec5', 'optical', 'NEC CD-ROM CD-3002A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'NEC CD-ROM CD-3002A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '150ae96b-d13b-44fa-98c3-bcf3613beb7d', 'optical', 'NERO IMAGEDRIVE2 SCSI CdRom Device (Virtual CD-ROM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'NERO IMAGEDRIVE2 SCSI CdRom Device (Virtual CD-ROM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5b6ec209-be8b-40ba-900b-0bfbe5af8ba3', 'optical', 'Optiarc DVD RW AD-5170A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-5170A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7d88f7c7-043d-4ce4-bdf1-0055487e81c3', 'optical', 'Optiarc DVD RW AD-5200A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-5200A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7ff3c7bb-4a6b-4d55-9d9e-d788720524dd', 'optical', 'Optiarc DVD RW AD-5240S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-5240S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ca527f58-556a-4bed-9603-adcc2875da31', 'optical', 'Optiarc DVD RW AD-7170A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-7170A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '51a54f26-3f0c-446b-a8c6-218486ffae63', 'optical', 'Optiarc DVD RW AD-7191A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-7191A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a5624ea4-f113-4080-98ef-7728000195d1', 'optical', 'Optiarc DVD RW AD-7201S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-7201S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '59f9fb59-72aa-4212-aa9e-6da025ac784b', 'optical', 'Optiarc DVD RW AD-7243S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-7243S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '47b6eed5-4fc3-49da-bcb6-06e15834818d', 'optical', 'Optiarc DVD RW AD-7640S USB Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-7640S USB Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '347df656-4eaa-47e6-9527-f955788de601', 'optical', 'Optiarc DVD RW AD-7700S USB Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD RW AD-7700S USB Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8272659f-9250-4b0e-9818-bcc2b430d0f1', 'optical', 'Optiarc DVD-ROM DDU1671S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD-ROM DDU1671S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6e615bfd-e698-4ff8-8842-85415ebe873c', 'optical', 'Optiarc DVD-ROM DDU1675S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'Optiarc DVD-ROM DDU1675S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fe7bf09e-a6d7-4b63-b4c4-d6c7cab7706c', 'optical', 'PIONEER DVD-RW  DVR-111D ATA Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'PIONEER DVD-RW  DVR-111D ATA Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ef1f8ee5-ca3a-4db3-b52c-2e6702491925', 'optical', 'PIONEER DVD-RW DVR-212D', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'PIONEER DVD-RW DVR-212D' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a566109e-a36e-49a5-b996-55fc05395aff', 'optical', 'PIONEER DVD-RW DVR-212D SCSI CdRom Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'PIONEER DVD-RW DVR-212D SCSI CdRom Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4db31561-d1f9-417b-b9c7-21114dc63035', 'optical', 'RW8314B IMV135U SCSI CdRom Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'RW8314B IMV135U SCSI CdRom Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '99635455-eea0-45df-89f5-431f57b33db5', 'optical', 'SAMSUNG CD-ROM SC-148S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SAMSUNG CD-ROM SC-148S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '221442a5-5b07-47f0-92bc-1fa6181ebb15', 'optical', 'SAMSUNG CD-ROM SC-152G', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SAMSUNG CD-ROM SC-152G' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ec1d1852-8f35-4b41-a39a-78426cf445bc', 'optical', 'SAMSUNG CD-ROM SC-152L', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SAMSUNG CD-ROM SC-152L' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '819d2632-df06-4ff1-bcd5-12adfb47bbd6', 'optical', 'SCSIVAX DVD/CD-ROM SCSI CdRom Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SCSIVAX DVD/CD-ROM SCSI CdRom Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8ddd4d66-a189-40c8-ad7d-c7c5bcde86d5', 'optical', 'SONY CD-ROM CDU4821', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-ROM CDU4821' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '21415d9e-b182-4b8b-b348-6cd6a76edd09', 'optical', 'SONY CD-ROM CDU5211', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-ROM CDU5211' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ff086da7-7b8a-4758-9b25-19d26b8e2c1e', 'optical', 'SONY CD-ROM CDU5221', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-ROM CDU5221' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4008aec4-b1a5-404d-9618-d87a68d89017', 'optical', 'SONY CD-ROM CDU5261', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-ROM CDU5261' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ff140f52-e271-4b0d-a30f-86d3ca696acd', 'optical', 'SONY CD-RW CRX175E', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-RW CRX175E' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e54cb972-dea1-4c39-bf28-057c51e979b4', 'optical', 'SONY CD-RW CRX230ED', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-RW CRX230ED' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6c49d043-2b8d-440a-885a-9cabc88bc3fb', 'optical', 'SONY CD-RW CRX230EE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY CD-RW CRX230EE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f683d77f-cabf-41fb-801f-f67f195adc92', 'optical', 'SONY DVD-ROM DDU1615', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY DVD-ROM DDU1615' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '95b99841-0662-44f3-8405-fd89b5c93ea3', 'optical', 'SONY DVD-ROM DDU1615S', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY DVD-ROM DDU1615S' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9a57ca5c-906d-49e9-adc7-a138f957411f', 'optical', 'SONY DVD-ROM DDU1622', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'SONY DVD-ROM DDU1622' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '77234c75-5264-4bad-9058-d169fd8b8bee', 'optical', 'TEAC CD-W552G', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TEAC CD-W552G' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '13b45350-d036-4e4a-8103-b6822fd8ae16', 'optical', 'TEAC DV-28S-V USB Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TEAC DV-28S-V USB Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9f86af5a-4e49-4e51-9009-1a16f3f89397', 'optical', 'TEAC DV-516GA', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TEAC DV-516GA' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '38d7cde1-018d-46a7-a995-3f7a5a51b2ba', 'optical', 'TEAC DV-516GB', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TEAC DV-516GB' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1045439c-3c7f-45d7-8757-d78f66af937a', 'optical', 'TSSTcorp CD-R/RW TS-H292A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CD-R/RW TS-H292A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9a6c53c8-8aa2-43ef-856e-44c47dbd1326', 'optical', 'TSSTcorp CD/DVDW SH-S162A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CD/DVDW SH-S162A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0e676385-12c6-480a-93f1-29d74e4f7551', 'optical', 'TSSTcorp CD/DVDW SH-S182M', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CD/DVDW SH-S182M' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6e645c31-95de-4afe-983f-541dfd37ff0b', 'optical', 'TSSTcorp CDDVDW SH-S223C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CDDVDW SH-S223C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b2b88073-b721-475f-9818-a081090ff717', 'optical', 'TSSTcorp CDDVDW SH-S223F', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CDDVDW SH-S223F' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '738145dd-396d-4a61-8bb8-e72fe43dd494', 'optical', 'TSSTcorp CDDVDW TS-L632H', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CDDVDW TS-L632H' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '22fbad5e-02af-4a7a-b734-31e7f6e0cda5', 'optical', 'TSSTcorp CDW/DVD SH-M522C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp CDW/DVD SH-M522C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a85c38c8-f46d-4062-b1ca-fe0245258bd2', 'optical', 'TSSTcorp DVD-ROM SH-D162C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'TSSTcorp DVD-ROM SH-D162C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '792ea024-764a-495b-ba4e-51645e20b7f8', 'optical', 'XEJ XYZO9Q74 SCSI CdRom Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'optical' AND name = 'XEJ XYZO9Q74 SCSI CdRom Device' COLLATE NOCASE);

-- === modem ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0d1b5e9f-1717-44bb-bd41-e1406120ce5c', 'modem', 'Acorp - 56 K', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Acorp - 56 K' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c55aa7f7-c19d-4d5c-afe5-16136e12f683', 'modem', 'Bluetooth DUN Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Bluetooth DUN Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e6d8c45a-1a03-44d0-b907-0e6c1dd99841', 'modem', 'Courier V.Everything EXT PnP (V90-x2)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Courier V.Everything EXT PnP (V90-x2)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '90340dee-9ffe-4806-be14-94c91eac0e31', 'modem', 'D-Link DFM-562IS HSFi PCI Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'D-Link DFM-562IS HSFi PCI Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '06adc2f3-57da-4482-9caa-614d1439ff42', 'modem', 'D-Link DSL-200 USB ADSL Modem (WAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'D-Link DSL-200 USB ADSL Modem (WAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a1246092-f234-4418-9074-58bc3ddd8b6e', 'modem', 'D-Link DU-562M External Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'D-Link DU-562M External Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7d4280a4-97cb-4b46-b860-2f58d063662f', 'modem', 'Motorola SM56 Speakerphone Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Motorola SM56 Speakerphone Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '059e00f7-79f6-44c4-ad86-2fdac8536c45', 'modem', 'Rockwell 56000 External Modem PnP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Rockwell 56000 External Modem PnP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '34e95746-0917-4e2b-9831-0191a5ed5a2c', 'modem', 'Rockwell External V.90 K56 Voice Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Rockwell External V.90 K56 Voice Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bdced29d-1880-42da-aa63-3180d9718ae3', 'modem', 'USR Sportster 14400', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'USR Sportster 14400' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'baa98592-75a7-47e0-9083-12aa13a4a2fd', 'modem', 'VoiceView 9600 bps Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'VoiceView 9600 bps Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8f5a3d55-cfb8-4eff-adb7-af0127baf764', 'modem', 'ZyXEL Omni56K NEO, Plug&Play', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'ZyXEL Omni56K NEO, Plug&Play' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f8ac646b-db2d-4bdc-981a-e0f17f2d61e7', 'modem', 'ZyXEL Omni56K NEO, Plug&Play #2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'ZyXEL Omni56K NEO, Plug&Play #2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '328c8a54-8947-4693-abe5-00aeafe9d900', 'modem', 'ZyXEL U-336E Plus, Plug&Play', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'ZyXEL U-336E Plus, Plug&Play' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '85591f38-6a54-4c69-a2f5-90b78dd73bc4', 'modem', 'Отсутствует', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'modem' AND name = 'Отсутствует' COLLATE NOCASE);

-- === usb ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1da5f3b7-8603-4727-883c-7f54037a0728', 'usb', 'Aladdin USB Keys', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Aladdin USB Keys' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3582533b-55ee-4c77-82f7-758ff690c0c0', 'usb', 'American Power Conversion USB UPS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'American Power Conversion USB UPS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '07c09e86-ecb0-44c1-9acb-2a78fd621655', 'usb', 'American Power Conversion USB ИБП', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'American Power Conversion USB ИБП' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '75e8e8bc-f93b-4c72-a9a3-25c9f6fa2373', 'usb', 'ASUS USB2.0 UVC VGA WebCam', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'ASUS USB2.0 UVC VGA WebCam' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'df47e6c2-07a5-48d2-b35c-ec9667df6ca2', 'usb', 'Canon MF3110', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Canon MF3110' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '40d1402c-47c9-4c56-bbfa-9d767fe9035b', 'usb', 'Canon MF3200 Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Canon MF3200 Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '92557a9b-e3d6-4730-b790-e0d0592aa0bc', 'usb', 'D-Link DSL-200 USB ADSL Modem (WAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'D-Link DSL-200 USB ADSL Modem (WAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ff5c96b8-c8a8-416d-af15-d4f2cc6c4b2b', 'usb', 'D-Link DU-562M External Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'D-Link DU-562M External Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4a9935a6-55ba-49ec-b8c8-172540ed5776', 'usb', 'DOT4 USB Printing Support', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'DOT4 USB Printing Support' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1bb7efb0-0b50-482a-a313-d469c7b06843', 'usb', 'DOT4 USB поддержка печати', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'DOT4 USB поддержка печати' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1968ad8f-ec6a-49ee-abfa-2124915a0054', 'usb', 'EPSON Perfection1240', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'EPSON Perfection1240' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9e7fe39e-26b2-49cd-979b-9e87fa761b63', 'usb', 'EPSON Perfection1240 #2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'EPSON Perfection1240 #2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fae52fc6-4073-4b60-8751-0e50531639ba', 'usb', 'Guardant Stealth/Net II USB dongle', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Guardant Stealth/Net II USB dongle' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '83ada596-6ee8-488b-9721-cb28c20334ef', 'usb', 'Guardant Stealth/Net II USB Key', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Guardant Stealth/Net II USB Key' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd2c46925-2bd7-47fb-819e-bfe96ac7092e', 'usb', 'Guardant Stealth/Net USB Key', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Guardant Stealth/Net USB Key' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '490e148e-e57b-495c-b556-42cff2f70833', 'usb', 'hp LaserJet 1010 (DOT4)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'hp LaserJet 1010 (DOT4)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0f1e63e4-3628-468f-afff-2a9e87209de9', 'usb', 'hp LaserJet 1300 (DOT4)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'hp LaserJet 1300 (DOT4)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2c9d2fa2-f326-42c3-a7a4-d3f90dc197db', 'usb', 'Perfection1240', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Perfection1240' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c69b0960-11a1-44cd-8f1b-30b264fc0273', 'usb', 'USB', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '675cfd4f-2b64-4653-b1e2-50840c2355dc', 'usb', 'USB Bluetooth Wireless Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB Bluetooth Wireless Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c190f155-50ad-458d-9081-b7ea188dfd0a', 'usb', 'USB Data Cable (COM4)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB Data Cable (COM4)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd2c7f008-4ffc-41bb-ae8b-167feeb71acc', 'usb', 'USB HID-совместимое устройство', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB HID-совместимое устройство' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '37c5ad08-5de2-4791-add5-2582d0029ebb', 'usb', 'USB Mass Storage Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB Mass Storage Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '180d94aa-46ff-44ad-b8b3-aa1c90b1722c', 'usb', 'USB Printing Support', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB Printing Support' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a2724d69-dec2-41e7-8996-7e62a8abace8', 'usb', 'USB Scanner', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB Scanner' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '125c715e-ea01-439f-9f7c-ecbb00bc0841', 'usb', 'USB-ADSL Modem', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'USB-ADSL Modem' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5013a6a6-1858-4ba4-a843-e606bdc16e70', 'usb', 'Запоминающее устройство для USB', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Запоминающее устройство для USB' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '407080ae-46d0-4600-832f-889d62accde5', 'usb', 'Неизвестное устройство', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Неизвестное устройство' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '41efd180-6df9-4adf-99c1-5a8e8f160b1e', 'usb', 'Нет', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Нет' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '12ada152-6342-4f2f-b868-4b4e4de9b3fb', 'usb', 'Отсутствует', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Отсутствует' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '60d45ab9-d1c3-4996-9d6d-44c3dc8cf71f', 'usb', 'Поддержка USB принтера', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'usb' AND name = 'Поддержка USB принтера' COLLATE NOCASE);

-- === net ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9fb2e0ad-ba64-4601-bec7-ba766879ac5c', 'net', '3Com', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '001e2b3c-4eec-4762-b829-054e20413c64', 'net', '3Com 3C905TX-based Ethernet Adapter (Generic)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com 3C905TX-based Ethernet Adapter (Generic)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8cc0374-cff6-4fd2-abd7-a5488d67fa79', 'net', '3Com 3C905TX-based Ethernet адаптер (универсальный)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com 3C905TX-based Ethernet адаптер (универсальный)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cca43a4a-15c1-480f-aec7-4197e9c150d0', 'net', '3Com 3C90x Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com 3C90x Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f3c58707-8e4e-4ad3-adc6-68816136beaa', 'net', '3Com EtherLink 10/100 PCI For Complete PC Management NIC (3C905C-TX)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com EtherLink 10/100 PCI For Complete PC Management NIC (3C905C-TX)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6f7436d6-bba7-4ea6-a8da-be903f794d7d', 'net', '3Com EtherLink XL 10/100 PCI For Complete PC Management NIC (3C905C-TX)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com EtherLink XL 10/100 PCI For Complete PC Management NIC (3C905C-TX)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2cb356a9-1ebe-4db7-9591-5ed31c0ba186', 'net', '3Com EtherLink XL 10/100 PCI TX ??????? (3C905B-TX)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com EtherLink XL 10/100 PCI TX ??????? (3C905B-TX)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '35eb727c-cc4c-4eb9-b8c6-31ba155b6194', 'net', '3Com EtherLink XL 10/100 PCI TX NIC (3C905B-TX)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com EtherLink XL 10/100 PCI TX NIC (3C905B-TX)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '15e05852-be69-475c-b296-f72c6a84f24c', 'net', '3Com EtherLink XL 10/100 PCI TX адаптер (3C905B-TX)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com EtherLink XL 10/100 PCI TX адаптер (3C905B-TX)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b04a7ef3-0c0f-4dc6-8290-9d0854655efb', 'net', '3Com PCI 3c905B Cyclone 100baseTx', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = '3Com PCI 3c905B Cyclone 100baseTx' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '396b4bb3-7a8b-4ca4-9b45-74a389684fa2', 'net', 'ASUS NX1101 Gigabit Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'ASUS NX1101 Gigabit Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '47827541-40b3-4f04-a1d6-2fc3875eb255', 'net', 'Atheros AR9285 Wireless Network Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Atheros AR9285 Wireless Network Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd0d25a9b-c4c6-47f1-8ac0-b2978f3eecad', 'net', 'Atheros L1 Gigabit Ethernet 10/100/1000Base-T Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Atheros L1 Gigabit Ethernet 10/100/1000Base-T Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2b460a0d-e252-4b89-bbb9-ecb185c71157', 'net', 'Atheros L1 Gigabit Ethernet 10/100/1000Base-T Controller - Минипорт планировщика пакетов', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Atheros L1 Gigabit Ethernet 10/100/1000Base-T Controller - Минипорт планировщика пакетов' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd706bc21-29bf-42d1-a2ba-0edd73b8fad0', 'net', 'Attansic L1 Gigabit Ethernet 10/100/1000Base-T Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Attansic L1 Gigabit Ethernet 10/100/1000Base-T Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8f64bbb-0de1-4807-af73-2504420273e1', 'net', 'Bluetooth Device (Personal Area Network)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Bluetooth Device (Personal Area Network)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '117bd585-eeec-45df-b806-455ca6c16dd4', 'net', 'Bluetooth PAN Network Adapter - Минипорт планировщика пакетов', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Bluetooth PAN Network Adapter - Минипорт планировщика пакетов' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd4443d1d-922d-4c08-a568-072308ec5131', 'net', 'Broadcom NetXtreme Gigabit Ethernet', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Broadcom NetXtreme Gigabit Ethernet' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '21bebbe2-6ed8-4aab-a3d5-44acb59488f8', 'net', 'CNet PRO200 PCI Fast Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'CNet PRO200 PCI Fast Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e2c83979-fd0b-4366-be0e-e8664dd426b0', 'net', 'D-Link DFE-538TX 10/100 Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'D-Link DFE-538TX 10/100 Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '15a15edc-cbfb-40d9-b526-c1a53ae3ea56', 'net', 'eth0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'eth0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1eb80e94-ce74-4742-956f-078e9a61bd6a', 'net', 'Intel 8255x-based PCI Ethernet Adapter (10/100)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel 8255x-based PCI Ethernet Adapter (10/100)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd1b9d433-bf44-434c-bad6-1cf0e779d5af', 'net', 'Intel(R) 82559 Fast Ethernet LAN on Motherboard', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) 82559 Fast Ethernet LAN on Motherboard' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f0a5a3a5-4a09-4796-b05d-dcb3bd1e0563', 'net', 'Intel(R) 82566DC Gigabit Network Connection', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) 82566DC Gigabit Network Connection' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd4385a54-17d7-49f3-8984-f63126c0c624', 'net', 'Intel(R) 82567LM-3 Gigabit Network Connection', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) 82567LM-3 Gigabit Network Connection' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'de5b2d11-dbea-4938-9485-0303f50255c6', 'net', 'Intel(R) 82574L Gigabit Network Connection', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) 82574L Gigabit Network Connection' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a01a6768-debb-40bb-af37-8ffcbc5bab4e', 'net', 'Intel(R) 82575EB Gigabit Network Connection', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) 82575EB Gigabit Network Connection' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a7b501be-bd0a-401b-9535-bff212b6b84c', 'net', 'Intel(R) Ethernet Server Adapter I350-T2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) Ethernet Server Adapter I350-T2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e75ddc8e-cb6c-4b64-ae9b-e06d04948ac2', 'net', 'Intel(R) Gigabit CT Desktop Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) Gigabit CT Desktop Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f647bf3f-7839-4b25-bba1-82a5a2aff76c', 'net', 'Intel(R) PRO Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) PRO Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '31f72d39-3162-465f-8ca0-877643e47ae3', 'net', 'Intel(R) PRO/100 M Network Connection', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) PRO/100 M Network Connection' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '73024ff6-0577-49c1-b864-6b6b38c50230', 'net', 'Intel(R) PRO/1000 PL сетевое подключение', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) PRO/1000 PL сетевое подключение' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '58805f4d-ef34-4ef6-bac9-10a2a4a07c55', 'net', 'Intel(R) PRO/1000 PM сетевое подключение', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Intel(R) PRO/1000 PM сетевое подключение' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '01a4c86b-eb81-4321-858d-c717547d989a', 'net', 'NVIDIA nForce 10/100 Mbps Ethernet', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'NVIDIA nForce 10/100 Mbps Ethernet' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '667f97a7-f554-4ed2-9c18-b395cac81148', 'net', 'NVIDIA nForce 10/100/1000 Mbps Ethernet', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'NVIDIA nForce 10/100/1000 Mbps Ethernet' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9a041a9a-3207-4a84-9724-5fe192b9d7d1', 'net', 'NVIDIA nForce MCP Networking Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'NVIDIA nForce MCP Networking Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '67afcd17-44cd-4851-b23b-6eb70f42569b', 'net', 'NVIDIA nForce Networking Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'NVIDIA nForce Networking Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '000fe5cc-6808-475d-a3cc-b13a8b241a27', 'net', 'NVIDIA nForce Networking Controller - Network Load Balancing Filter Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'NVIDIA nForce Networking Controller - Network Load Balancing Filter Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e599122e-712c-42d7-812c-6c6a40929350', 'net', 'NVIDIA nForce Networking Controller - Packet Scheduler Miniport', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'NVIDIA nForce Networking Controller - Packet Scheduler Miniport' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b0cbc422-54dd-4290-98c2-83e470665522', 'net', 'PPP Adapter.', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'PPP Adapter.' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e2f8fd92-9c24-4a9c-aa17-1192937da9b5', 'net', 'Realtek 8139-series PCI NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek 8139-series PCI NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '41fe7a7f-dbdb-4d0f-874d-5933feb41087', 'net', 'Realtek PCIe GBE Family Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek PCIe GBE Family Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '14f89788-1e37-4b48-9351-89805623e28f', 'net', 'Realtek RTL8139 Family PCI Fast Ethernet NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8139 Family PCI Fast Ethernet NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '214fe1d7-e563-4aff-be6b-1bbedec0eb85', 'net', 'Realtek RTL8139/810x Family Fast Ethernet NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8139/810x Family Fast Ethernet NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fef400e3-766a-4b09-8b5e-046eb4094cb5', 'net', 'Realtek RTL8139/810X Family PCI Fast Ethernet NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8139/810X Family PCI Fast Ethernet NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'facd0303-bb17-4f46-bfd7-4c3bc12b610b', 'net', 'Realtek RTL8168/8111 PCI-E Gigabit Ethernet NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8168/8111 PCI-E Gigabit Ethernet NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7c371780-06d7-4828-80e8-083c0e87a3d4', 'net', 'Realtek RTL8168B/8111B Family PCI-E GBE NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8168B/8111B Family PCI-E GBE NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8b8a3af5-4011-41ef-83b2-6dc049936d67', 'net', 'Realtek RTL8168C/8111C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8168C/8111C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c84235cf-3a3d-44e7-b2cb-ec6ee635aa8f', 'net', 'Realtek RTL8168D/8111D Family PCI-E GBE NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8168D/8111D Family PCI-E GBE NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f4506cab-2f8a-4a14-9540-acb3d1ba0468', 'net', 'Realtek RTL8169/8110 Family Gigabit Ethernet NIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Realtek RTL8169/8110 Family Gigabit Ethernet NIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2982863a-ff50-49cc-b74b-9c1ebf58396f', 'net', 'RSPD:HP Network Team #1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'RSPD:HP Network Team #1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'eaf887c4-45c8-4a55-bfab-b7ec5e2f566b', 'net', 'SIMATIC Miniport CP1623 PCIe Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'SIMATIC Miniport CP1623 PCIe Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '092bfaa0-ac62-4265-9039-47ef45d62060', 'net', 'SiS 900-Based PCI Fast Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'SiS 900-Based PCI Fast Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '113d9b3e-fa60-4374-824f-1c88f5dcec57', 'net', 'SiS 900-Based PCI Fast Ethernet адаптер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'SiS 900-Based PCI Fast Ethernet адаптер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ea122b4a-a53e-4dda-b01d-95363e33ad0c', 'net', 'SiS NIC SISNIC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'SiS NIC SISNIC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c6e02062-aed4-4713-9f16-dccaf8c96c87', 'net', 'Unknown', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Unknown' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '378eee6a-4e4f-4ba5-86d1-379e99a0cf14', 'net', 'VIA Compatable Fast Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'VIA Compatable Fast Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9003791c-105e-4e56-bac1-1989e0d538d9', 'net', 'VIA Compatable Fast Ethernet адаптер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'VIA Compatable Fast Ethernet адаптер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7025eb54-0c64-44a7-9ed5-3b5d6abe5ec2', 'net', 'VIA PCI 10/100Mb Fast Ethernet адаптер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'VIA PCI 10/100Mb Fast Ethernet адаптер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '64dbdc0e-8430-4336-8182-df62c3a33113', 'net', 'VIA Rhine II Fast Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'VIA Rhine II Fast Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6808e74d-68e8-41fe-bbd8-3a9995958f75', 'net', 'VIA VT6105 Rhine III Fast Ethernet Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'VIA VT6105 Rhine III Fast Ethernet Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c62e141f-44d9-4c32-b26a-2a86d4885ff5', 'net', 'VMware Virtual Ethernet Adapter for VMnet1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'VMware Virtual Ethernet Adapter for VMnet1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2369d71c-1b81-45b5-9657-c651f159ace1', 'net', 'Адаптер Realtek RTL8139(A) PCI Fast Ethernet', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Адаптер Realtek RTL8139(A) PCI Fast Ethernet' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4346166a-c06d-44e5-ad79-ebc76411e6c1', 'net', 'Неизвесно', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Неизвесно' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '53a6d2a7-8926-4960-b6de-2933fc23c7dd', 'net', 'Нет', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Нет' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b4fd54a8-a315-4b97-a4c3-cd29ad1f3544', 'net', 'Сетевая карта Realtek RTL8168C(P)/8111C(P) Family PCI-E Gigabit Ethernet NIC (NDIS 6.20)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net' AND name = 'Сетевая карта Realtek RTL8168C(P)/8111C(P) Family PCI-E Gigabit Ethernet NIC (NDIS 6.20)' COLLATE NOCASE);

-- === net_dev ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '430361b1-a070-4993-bcaf-31cf50b59d25', 'net_dev', 'Cетевой адаптер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Cетевой адаптер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e0331225-31c1-4fae-b0cd-f43e78f60b86', 'net_dev', 'Беспроводные устройства', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Беспроводные устройства' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '926eef5e-e15d-4a93-8425-d2f15be72c16', 'net_dev', 'Коммутатор', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Коммутатор' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '353a4abc-5527-4092-84ad-133ed9c244fd', 'net_dev', 'Конвертор', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Конвертор' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ff0cf539-0b00-4721-b4a8-51665f8a6495', 'net_dev', 'Концентратор', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Концентратор' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '381544e7-c394-4667-8717-6e08eb79a2d3', 'net_dev', 'Маршрутизатор', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Маршрутизатор' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5eba914d-360f-4c16-8fd6-21fbd3cded51', 'net_dev', 'Мост', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Мост' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1c058a91-bbb9-4a4a-b636-c797bc36db34', 'net_dev', 'Переключатель', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Переключатель' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '22d384d4-2406-4522-8eb9-60056f5c0e10', 'net_dev', 'Принт-сервер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Принт-сервер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a4b7cd79-9478-4d59-98cd-e561077b95a1', 'net_dev', 'Репитер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Репитер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'af6a329b-5660-45b4-a6e3-d7c5b458a1e1', 'net_dev', 'Сплиттер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Сплиттер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd0a51527-3189-4a51-8937-15eeaba3cc52', 'net_dev', 'Трансивер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Трансивер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9b707155-bc1c-462c-bd6f-49f4506cba63', 'net_dev', 'Файервол', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'net_dev' AND name = 'Файервол' COLLATE NOCASE);

-- === dev_net ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '173e9995-9d60-48a7-b73c-20bd9d33ce40', 'dev_net', '3COM 3C16754', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = '3COM 3C16754' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '61f2332d-ffba-4d9a-ad59-3f2011168815', 'dev_net', 'D-Link <DES-10024D>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DES-10024D>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f91e091f-67f1-47fc-b39b-9b25a5fa0322', 'dev_net', 'D-Link <DES-1008D>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DES-1008D>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '27f451d5-a4ec-46a5-8dd1-269f11dd0a7c', 'dev_net', 'D-Link <DES-1016D>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DES-1016D>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4867c810-bf74-4529-8031-087df8071480', 'dev_net', 'D-Link <DGS-1008D>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DGS-1008D>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e271afc3-7307-41c2-86a7-59ab1da2c617', 'dev_net', 'D-Link <DWL 2100AP>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DWL 2100AP>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8d379aed-eefc-47ca-9175-8039e7d8ad25', 'dev_net', 'D-Link <DWL-2100AP>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DWL-2100AP>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1a8267fe-7373-4e6a-9878-2b418370c44a', 'dev_net', 'D-Link <DWL-900AP+>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DWL-900AP+>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aebe28a8-cc9e-4cad-aeae-7fa7f6f65def', 'dev_net', 'D-Link <DWL2100AP>', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'D-Link <DWL2100AP>' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '42d904ee-f3c7-4114-ae94-dfd7bf65d256', 'dev_net', 'Surecom EP-808SX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'dev_net' AND name = 'Surecom EP-808SX' COLLATE NOCASE);

-- === other ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ab7dbb23-5b77-408c-a58c-d776c22fba8b', 'other', 'Контейнер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'other' AND name = 'Контейнер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2ea5256b-a309-4044-a296-661ad29f2aa5', 'other', 'Корпус', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'other' AND name = 'Корпус' COLLATE NOCASE);
-- Обратная связь пользователя: справочник 'Прочее оборудование' -
-- примеры устройств, не относящихся к классам (ленточные библиотеки,
-- преобразователи интерфейсов, контроллеры); тип 'Прочее оборудование'
-- (…0010) использует этот dict через dictmodels::codeForTypeName.
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9f1c2a10-7c4b-4a9e-8f2a-3b6d5e7c9011', 'other', 'Ленточная библиотека', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'other' AND name = 'Ленточная библиотека' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a3d84b20-1e6f-4c7a-b8d9-2f4a6c8e0122', 'other', 'Преобразователь интерфейсов', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'other' AND name = 'Преобразователь интерфейсов' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b7e93c40-2f7a-4d8b-c9ea-3a5b7d9f0133', 'other', 'Контроллер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'other' AND name = 'Контроллер' COLLATE NOCASE);

-- === mb ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cea32f3e-db97-4679-af93-ec6111fcd8a7', 'mb', 'Abit SL30(T)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Abit SL30(T)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e566fc7f-63c6-490e-ad37-569deb558f58', 'mb', 'Abit VL6', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Abit VL6' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1ce804b8-c6eb-4fd7-9555-bfce5548b901', 'mb', 'Abit VL6 (1 ISA, 5 PCI, 1 AGP, 1 AMR, 3 DIMM, Audio)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Abit VL6 (1 ISA, 5 PCI, 1 AGP, 1 AMR, 3 DIMM, Audio)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '197c4c18-de6d-4604-88d1-417da7739764', 'mb', 'Acorp 6A815E1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Acorp 6A815E1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'eab78595-b20c-4878-862b-5f25af1fcddb', 'mb', 'Albatron PX845E/PX845E Pro/PX845E Pro II/PX845EV1/PX845EV1 Pro', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Albatron PX845E/PX845E Pro/PX845E Pro II/PX845EV1/PX845EV1 Pro' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '39ed73cc-92e7-465a-b21e-595ddadd5d54', 'mb', 'ASRock 775VM8', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ASRock 775VM8' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '23df8a3c-7c6d-4187-bb95-cb214ec47d81', 'mb', 'Asus A8N-SLI', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus A8N-SLI' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9526b9c4-8b99-41e4-bbfa-ed4ee2cd6f03', 'mb', 'Asus A8N-SLI SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus A8N-SLI SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '55500e92-76d8-48b7-9db8-1cbd36803cf7', 'mb', 'Asus A8N-SLI SE (3 PCI, 1 PCI-E x1, 1 PCI-E x4, 2 PCI-E x16, 4 DDR DIMM, Audio, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus A8N-SLI SE (3 PCI, 1 PCI-E x1, 1 PCI-E x4, 2 PCI-E x16, 4 DDR DIMM, Audio, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b150a0f2-1697-4ccb-a906-f529a5cebfaa', 'mb', 'Asus A8N-VM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus A8N-VM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1ab1dbaa-efb0-45fc-b666-3bb908cdbb79', 'mb', 'Asus A8N-VM (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus A8N-VM (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f0325a8a-f969-4001-adf7-96eb4a73b7b3', 'mb', 'Asus F3000L Series Notebook', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus F3000L Series Notebook' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '461f71b3-f07c-494e-a8ab-3a430d340b2a', 'mb', 'Asus K8V-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus K8V-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'df787c94-6436-4b55-8d17-e313122adfaf', 'mb', 'Asus K8V-MX (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus K8V-MX (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7aed2123-6ab9-4e39-a68c-192fa835dcef', 'mb', 'Asus M2A-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2A-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '83ad86d1-6f3e-4367-b104-80c549cf8b40', 'mb', 'Asus M2A-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR2 DIMM, Audio, Video, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2A-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR2 DIMM, Audio, Video, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5f19eaf3-06ec-4d74-8a9d-9c3f45bddea6', 'mb', 'Asus M2A-VM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2A-VM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fd144c36-2641-496a-bcc9-377a677ba66c', 'mb', 'Asus M2A-VM (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2A-VM (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dd34072f-d160-474f-850d-0d6b1718c043', 'mb', 'Asus M2N-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2N-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2a7ffc11-13b0-4d96-9ca1-684c85818854', 'mb', 'Asus M2N-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2N-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1f3031b7-6afc-4422-86e3-df6ec25faf03', 'mb', 'Asus M2N-MX SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2N-MX SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1b814dfb-081b-4d53-8254-8f1f4c43e4aa', 'mb', 'Asus M2N-MX SE Plus', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2N-MX SE Plus' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd3e39c03-b9ec-49e7-8f7a-21d3dcbe06bb', 'mb', 'Asus M2N68-AM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2N68-AM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e3437ba1-32be-436b-a791-cc6316147b5e', 'mb', 'Asus M2N8-VMX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M2N8-VMX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4ce6d4c0-725e-4c9e-9a1f-3e43e37aa087', 'mb', 'Asus M3A78-CM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M3A78-CM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c6ae65bc-3d14-4076-a27e-8d2ce797f8e3', 'mb', 'Asus M3N78-EM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M3N78-EM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'eff07c57-de29-4e18-ad8e-71159bc81aab', 'mb', 'Asus M3N78-VM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus M3N78-VM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5d306c2b-542c-4b68-b241-33049ea12e28', 'mb', 'Asus P4P800-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P4P800-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f69a75e3-5c2b-48d9-9913-70a3addf385e', 'mb', 'Asus P4PE-X/SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P4PE-X/SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0f3f4f8c-fc99-43d8-af00-0befaa64057c', 'mb', 'Asus P4S800-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P4S800-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5e7518f8-4a35-4962-be27-748293a60a39', 'mb', 'Asus P4SP-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P4SP-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'df05f3fe-5cd9-4154-871d-43c784e45baa', 'mb', 'Asus P5LD2 SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5LD2 SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'db75180b-9f14-4645-bf3f-92e94a7fd953', 'mb', 'Asus P5LD2 SE (3 PCI, 2 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5LD2 SE (3 PCI, 2 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8632e91e-3895-4c7b-940c-489066d8a4b7', 'mb', 'Asus P5PL2-E', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5PL2-E' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aa1fcba3-5d63-42a2-8b64-fd480b1c83ad', 'mb', 'Asus P5QL-CM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5QL-CM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '66560769-cdc1-4c55-af22-795bd46de7de', 'mb', 'Asus P5VD2-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5VD2-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bf2df530-6a2c-47b1-93bf-6be437202a35', 'mb', 'Asus P5VD2-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR2 DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5VD2-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR2 DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c452d474-d272-4c07-b9a7-ddff36859775', 'mb', 'Asus P5VD2-VM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Asus P5VD2-VM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ff05ed8b-8990-4bd1-9b0b-c68fa9111894', 'mb', 'ASUSTeK Computer INC. M2A-VM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ASUSTeK Computer INC. M2A-VM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '74ed7f67-b850-47de-9afc-3926f3ccd6ca', 'mb', 'Chaintech 6OIA3T', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Chaintech 6OIA3T' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c957c5e6-1538-4745-9e7c-8bbb5c333982', 'mb', 'Chaintech 6OJA3T', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Chaintech 6OJA3T' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c4653754-2505-46f4-98f5-6d22468a96ae', 'mb', 'Dell OptiPlex G1 400MTbr+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Dell OptiPlex G1 400MTbr+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3dfd9bfa-ca07-44ea-904f-f7ac80f78e89', 'mb', 'DFI CS35-TC/TL', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'DFI CS35-TC/TL' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'be75087d-cbd5-4ddd-a6a7-a00607caa6b3', 'mb', 'DFI CS35-TC/TL (3 PCI, 1 AGP, 1 CNR, 2 DIMM, Audio, Video)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'DFI CS35-TC/TL (3 PCI, 1 AGP, 1 CNR, 2 DIMM, Audio, Video)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a13b2154-f490-4e4a-a0fa-6a8602b593bc', 'mb', 'ECS 865PE-A v2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS 865PE-A v2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6554a360-807f-4e91-834b-632892ca01de', 'mb', 'ECS 865PE-A v2 (5 PCI, 1 AGP, 4 DDR DIMM, Audio, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS 865PE-A v2 (5 PCI, 1 AGP, 4 DDR DIMM, Audio, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ec08bec8-5f14-4bba-9689-169e5cbd44e0', 'mb', 'ECS C51G-M754', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS C51G-M754' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aebd499a-9d38-4438-81a9-ab993f0c484f', 'mb', 'ECS C51G-M754 (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS C51G-M754 (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f6f7ffed-69da-4e3b-9117-7d0c1989ca14', 'mb', 'ECS K8M800-M2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS K8M800-M2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3c933d32-f367-4b57-bef0-e7410d59262c', 'mb', 'ECS L4S5MG3/GX+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS L4S5MG3/GX+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '66b34574-cc1c-497d-ae65-8d723d84ecf6', 'mb', 'ECS L4S5MG3/GX+ (2 PCI, 1 AGP, 1 CNR, 2 DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS L4S5MG3/GX+ (2 PCI, 1 AGP, 1 CNR, 2 DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '194429f8-3100-486b-99ad-09514bd25ccc', 'mb', 'ECS N2U400-A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS N2U400-A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ddf23895-0990-4aeb-aca5-50e7fc7d46da', 'mb', 'ECS N2U400-A (5 PCI, 1 AGP, 3 DDR DIMM, Audio)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'ECS N2U400-A (5 PCI, 1 AGP, 3 DDR DIMM, Audio)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b8e0c1fb-d140-45df-a801-565f6f3f35c2', 'mb', 'Epox EP-4GEM800(I)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-4GEM800(I)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b7a64e61-841c-450c-924f-b749cb67683c', 'mb', 'Epox EP-8HMMI-A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8HMMI-A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '888aa443-060b-4369-94f6-73f45ba05109', 'mb', 'Epox EP-8HMMI-A (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8HMMI-A (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '164503c9-c1c5-4287-afe0-fc98ff64f6a1', 'mb', 'Epox EP-8K9A(I)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8K9A(I)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '87b70255-3b4a-43d6-953e-36ba4e6eb7db', 'mb', 'Epox EP-8KDA7I', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8KDA7I' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b44291f8-5299-4bf3-8443-aaaea5e4f53c', 'mb', 'Epox EP-8KDA7I (5 PCI, 1 AGP, 2 DDR DIMM, Audio, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8KDA7I (5 PCI, 1 AGP, 2 DDR DIMM, Audio, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'be689ef9-29de-4d13-9546-89dccbff68f8', 'mb', 'Epox EP-8RDA3+ Pro / 8RDA6+ Pro', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8RDA3+ Pro / 8RDA6+ Pro' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e344fb46-b135-4dd8-9673-e234180153c4', 'mb', 'Epox EP-8RDA3+ Pro / 8RDA6+ Pro (6 PCI, 1 AGP, 3 DDR DIMM, Audio, Gigabit LAN, IEEE-1394)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-8RDA3+ Pro / 8RDA6+ Pro (6 PCI, 1 AGP, 3 DDR DIMM, Audio, Gigabit LAN, IEEE-1394)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30654147-d1c4-4d5a-bd9e-eaac1a97586f', 'mb', 'Epox EP-9NPAJ / 9NPA+ / 9NPA+ Ultra', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-9NPAJ / 9NPA+ / 9NPA+ Ultra' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '07a00196-60ce-47a0-8e2b-15be621eb43d', 'mb', 'Epox EP-9NPAJ / 9NPA+ / 9NPA+ Ultra (3 PCI, 3 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-9NPAJ / 9NPA+ / 9NPA+ Ultra (3 PCI, 3 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '849e429f-fc09-4aeb-b48d-8bda01c57281', 'mb', 'Epox EP-9NPAJ / 9NPA+ Ultra', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Epox EP-9NPAJ / 9NPA+ Ultra' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b4936235-b6a1-4c5d-abe8-204a605ac562', 'mb', 'F3L', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'F3L' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bbff6208-4949-4052-8c82-7e16b7a95ab8', 'mb', 'Foxconn 6100K8MA-RS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Foxconn 6100K8MA-RS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '65379cd3-7e67-4b30-a8dd-cc6b3f055ac4', 'mb', 'Foxconn 6100M2MA Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Foxconn 6100M2MA Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4ad23f07-7c00-4e3b-b4ad-012effce1ed2', 'mb', 'Foxconn 6100M2MA Series (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Foxconn 6100M2MA Series (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f9878ae6-d6a2-49bd-97df-7c9040847644', 'mb', 'Foxconn 915 Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Foxconn 915 Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '972c5b3f-ca39-474c-a51c-a5d2919b54e8', 'mb', 'Foxconn 945G7AD/945G7MC/945GC7MC/945GZ7MC/945P7AD/945P7MC/945PL7MC Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Foxconn 945G7AD/945G7MC/945GC7MC/945GZ7MC/945P7AD/945P7MC/945PL7MC Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e3f116dd-5cbf-49ea-a001-a4ddef6b89f9', 'mb', 'Foxconn 945G7AD/945G7MC/945GZ7MC/945P7AD/945P7MC/945PL7MC Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Foxconn 945G7AD/945G7MC/945GZ7MC/945P7AD/945P7MC/945PL7MC Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '24d5e93e-9a9f-4638-8294-ab3069cd23ef', 'mb', 'G41M-GS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'G41M-GS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '071a345f-eb9a-4365-b421-1f9ab1831a00', 'mb', 'Gigabyte B365 HD3', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte B365 HD3' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '961b45e2-5967-4e6f-915f-72fdf8b2595d', 'mb', 'Gigabyte GA-586T2/TX2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-586T2/TX2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '608fba42-704d-467b-9b73-2121ef247626', 'mb', 'Gigabyte GA-6IEM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-6IEM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f730fbea-bfc8-4123-b203-24e0dd57dfbb', 'mb', 'Gigabyte GA-7NF-RZ(C)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-7NF-RZ(C)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cef5111a-f4df-4bd5-8191-7fa9a0baf08f', 'mb', 'Gigabyte GA-7VA', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-7VA' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2677d3cd-6d86-48d6-93cf-33e08cfa09c8', 'mb', 'Gigabyte GA-8I845GVM-RZ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-8I845GVM-RZ' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '163db091-11c2-46b9-b4f6-3a63d717f5e6', 'mb', 'Gigabyte GA-8I865GVMK', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-8I865GVMK' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8ab6ab0c-77a5-481f-8fc1-f84142711755', 'mb', 'Gigabyte GA-8PE800', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-8PE800' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fcefb510-7124-45e8-abc1-a0edf08b0c8b', 'mb', 'Gigabyte GA-8S648FX(-L)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-8S648FX(-L)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2f1f7e4c-4627-4dd0-a554-3d5e222573f2', 'mb', 'Gigabyte GA-8SIMLH', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-8SIMLH' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ea62086e-7f2d-4ff4-88d4-d9c90c5bb171', 'mb', 'Gigabyte GA-K8N51GMF-9', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-K8N51GMF-9' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '20442329-c45b-4cd9-a3db-a82eadbd7f0f', 'mb', 'Gigabyte GA-K8N51GMF-9(-RH)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-K8N51GMF-9(-RH)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1d29ead4-111c-476a-ade7-412346965c96', 'mb', 'Gigabyte GA-K8N51GMF-9(-RH) (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Video, Gigabit LAN, IEEE-1394)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-K8N51GMF-9(-RH) (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Video, Gigabit LAN, IEEE-1394)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c11b9de5-618c-4349-8623-cd916d4e87af', 'mb', 'Gigabyte GA-K8VT800 v2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-K8VT800 v2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c64861b7-0f10-4e86-8b20-53bf0abdb1c3', 'mb', 'Gigabyte GA-K8VT800 v2 / K8VT800-RH', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-K8VT800 v2 / K8VT800-RH' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '11784810-7ff2-4f93-a244-7127e44fcd32', 'mb', 'Gigabyte GA-K8VT800 v2 / K8VT800-RH (5 PCI, 1 AGP, 3 DDR DIMM, Audio, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-K8VT800 v2 / K8VT800-RH (5 PCI, 1 AGP, 3 DDR DIMM, Audio, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b7535e48-09e3-458c-847c-e38de44e96c6', 'mb', 'Gigabyte GA-M61PM-S2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-M61PM-S2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b3a2d282-ff35-4b0a-b21d-888e2efd13ff', 'mb', 'Gigabyte GA-P55M-UD2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Gigabyte GA-P55M-UD2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd5b12a73-25ea-4306-afe3-4e9c23d0a0c9', 'mb', 'Hewlett-Packard HP Compaq 6000 Pro SFF PC', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Hewlett-Packard HP Compaq 6000 Pro SFF PC' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8aa5326-6b1f-4445-bced-2908ced5925b', 'mb', 'HP ProLiant DL320 G6', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'HP ProLiant DL320 G6' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9fa5b5ef-42db-4e5a-8961-0f3ab5022574', 'mb', 'HP ProLiant DL360 Gen9', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'HP ProLiant DL360 Gen9' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f00dff79-6e3b-43e8-ab77-ee413e2a5d4e', 'mb', 'Intel Clearwater 2 SE7501CW2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Clearwater 2 SE7501CW2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '972ab40e-d02f-49fa-ab00-4a05da95a892', 'mb', 'Intel Clearwater 2 SE7501CW2 (2 PCI, 3 PCI-X, 4 DIMM, Video, Gigabit LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Clearwater 2 SE7501CW2 (2 PCI, 3 PCI-X, 4 DIMM, Video, Gigabit LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '34f37cc2-231a-4f3a-bbdf-d388d6e19779', 'mb', 'Intel Rock Lake D865PERL', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Rock Lake D865PERL' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ac86d6eb-6792-41d7-aaf2-21f24807b512', 'mb', 'Intel Rock Lake D865PERL (5 PCI, 1 AGP, 4 DDR DIMM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Rock Lake D865PERL (5 PCI, 1 AGP, 4 DDR DIMM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f6a451f4-e68c-45c5-8abe-d08f13292d27', 'mb', 'Intel Rogers City DG965RY', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Rogers City DG965RY' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '25c8d7d0-cfd9-4f20-a233-49eba148722d', 'mb', 'Intel Rogers City DG965RY (3 PCI, 3 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN, IEEE-1394)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Rogers City DG965RY (3 PCI, 3 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN, IEEE-1394)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bb4000fe-9eb1-450e-bc7d-da8d928c9b65', 'mb', 'Intel STL2', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel STL2' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '353be217-fa40-4cd1-be23-9092323939cd', 'mb', 'Intel Torrey Pines SE7210TP1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Torrey Pines SE7210TP1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f466ae93-2744-45e4-8085-07b3088daf5a', 'mb', 'Intel Urbanna S5520UR', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Intel Urbanna S5520UR' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '616c71c0-3d8f-4b79-adfa-c6e607e1cf88', 'mb', 'K50C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'K50C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '12068c2f-1b9f-4ff5-a28b-f3e0874a2240', 'mb', 'Kraftway GEG', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Kraftway GEG' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5fa3d353-0d38-43aa-88ae-b3b1e36fe274', 'mb', 'M2A-MX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'M2A-MX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4c3f2842-faad-4d98-a3b9-3aec00f60557', 'mb', 'M2N-MX SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'M2N-MX SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4064c7be-51b1-42b9-8ed2-c9ed307567c6', 'mb', 'M2N-MX SE Plus', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'M2N-MX SE Plus' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '74ca44d3-32bd-4f8a-8a43-4a0c620d2e22', 'mb', 'M3A78', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'M3A78' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b73680d6-d2a0-4a5a-9e7d-14eb87808bc8', 'mb', 'M3N78-EM', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'M3N78-EM' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f036290a-35cd-4cd3-83f4-41a84fc4e1ac', 'mb', 'MICRO-STAR', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MICRO-STAR' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3b6bda43-32c1-4218-bc09-d3ec924e8146', 'mb', 'MS-7242', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MS-7242' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '92d6d0ad-1067-4da0-ac77-ebba4a7a65ef', 'mb', 'MSI 651M-V (MS-7005 v2.0)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MSI 651M-V (MS-7005 v2.0)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'eae1bcb8-2989-4c7b-8d37-d1892380c3a4', 'mb', 'MSI 651M-V (MS-7005 v2.0) (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MSI 651M-V (MS-7005 v2.0) (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd4fa47c7-803b-4d8a-9d14-17303d401785', 'mb', 'MSI 815EM Pro (MS-6315)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MSI 815EM Pro (MS-6315)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7f2071fd-3682-49db-85b5-d86d8cf3d02f', 'mb', 'MSI K8MM-V (MS-7142)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MSI K8MM-V (MS-7142)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f0dd1e08-c06f-4403-9f0d-b2c9f0d32424', 'mb', 'MSI K8NGM-V (MS-7228)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MSI K8NGM-V (MS-7228)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8c0d2cc6-5b1e-4033-a62d-15aed52a97a9', 'mb', 'MSI K8NGM-V (MS-7228) (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR DIMM, Audio, Video, LAN)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'MSI K8NGM-V (MS-7228) (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR DIMM, Audio, Video, LAN)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3dec1c82-a7f8-4fd5-a842-70bbf96f871d', 'mb', 'P5E-VM HDMI', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'P5E-VM HDMI' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '111921bd-130d-46f4-94a3-f238bb40d3cd', 'mb', 'PCPartner 815AS3/815MS3/815PAS3/815PMS3', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'PCPartner 815AS3/815MS3/815PAS3/815PMS3' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3cd6ba08-4de4-4820-8ed4-471d1699cfcb', 'mb', 'Soltek SL-65KIV/KV(B)/67KV', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Soltek SL-65KIV/KV(B)/67KV' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '25371e22-36a7-4df2-ab79-6224b0fe1701', 'mb', 'Supermicro X11DDW-L', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Supermicro X11DDW-L' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8736638-54d1-4118-9824-aef84983a7e8', 'mb', 'Supermicro X7SB4/E', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Supermicro X7SB4/E' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dd6b7a50-0aa4-4069-8ba9-6e168738e136', 'mb', 'TOSHIBA Satellite L20', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'TOSHIBA Satellite L20' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e3e48c26-e8c7-4e81-904c-649e41a1240e', 'mb', 'X200CA', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'X200CA' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b9a02179-ac70-4a76-b90d-27799661241f', 'mb', 'Неизвестно', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'mb' AND name = 'Неизвестно' COLLATE NOCASE);

-- === cpu ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6d13c210-cdc4-4c56-9834-8701fd84c417', 'cpu', 'AMD Athlon(tm) 64 Processor 3000+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 Processor 3000+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd27cde02-51d1-400b-a6b8-8f706c8b8cc7', 'cpu', 'AMD Athlon(tm) 64 Processor 3200+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 Processor 3200+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '01124b79-b25a-45ec-a67a-4aaa599dc462', 'cpu', 'AMD Athlon(tm) 64 Processor 3800+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 Processor 3800+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '43479908-31c5-4f96-a3b6-143266a5265c', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 3600+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 3600+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '88b4f12f-b767-40bc-8f44-3b15c76ef5f9', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 3800+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 3800+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '252ae632-2949-4513-b56e-6006b2b3b835', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 4000+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 4000+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '41f52b7d-bb3f-40b6-89a5-e3572d3a7ca5', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 4200+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 4200+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1a70911e-11b0-4bf2-bef6-dda666ecbc21', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 4400+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 4400+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2e27aa43-f44a-430e-8b30-0700c43be17c', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 4800+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 4800+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '17ae19a6-c57b-4129-9f7e-a35909643212', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 5200+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 5200+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4f08cd58-633c-4f12-b3db-cdc45d74baac', 'cpu', 'AMD Athlon(tm) 64 X2 Dual Core Processor 6000+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) 64 X2 Dual Core Processor 6000+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2b8fdaab-be7e-4a57-bfd2-2458f182a909', 'cpu', 'AMD Athlon(tm) XP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Athlon(tm) XP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '21321556-7395-402e-8e0e-129c7545ce95', 'cpu', 'AMD Phenom(tm) 8450 Triple-Core Processor', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Phenom(tm) 8450 Triple-Core Processor' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0f67f59b-1cc2-44cd-b8bd-0a45f162c9cc', 'cpu', 'AMD Phenom(tm) 8650 Triple-Core Processor', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Phenom(tm) 8650 Triple-Core Processor' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '547d5eb3-2a0c-4292-a710-55b097f89dac', 'cpu', 'AMD Sempron', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Sempron' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4c55ca6b-a41a-4ffd-b23f-aa89b070f441', 'cpu', 'AMD Sempron(tm)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Sempron(tm)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4710a8c9-878a-4f40-ae60-10e376d1c3a0', 'cpu', 'AMD Sempron(tm) Processor 2600+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Sempron(tm) Processor 2600+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4f0c5912-480d-4051-924a-04443a4068a9', 'cpu', 'AMD Sempron(tm) Processor 2800+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Sempron(tm) Processor 2800+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3b5a8cba-372b-42a8-acc6-7d4bf1a4c769', 'cpu', 'AMD Sempron(tm) Processor 3000+', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'AMD Sempron(tm) Processor 3000+' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2c470c77-cc4b-4736-88df-df74c74a18fe', 'cpu', 'C1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'C1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a5d8e20f-1269-4afe-a908-31b961be27eb', 'cpu', 'CELERON(TM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'CELERON(TM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bce59ed9-bd64-4483-af70-e730b1f80952', 'cpu', 'Intel Celeron(R)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Celeron(R)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b056de71-eb3f-4ef3-8779-0573efa4191f', 'cpu', 'Intel Celeron(TM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Celeron(TM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '168fd8a5-0b24-481f-8027-fa97576fd969', 'cpu', 'Intel Celeron, 733 MHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Celeron, 733 MHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '75cd0353-1649-4ff6-973e-7cf253a2fa7a', 'cpu', 'Intel Celeron-A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Celeron-A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0802e365-13c4-4ae2-938b-5200e9b650c8', 'cpu', 'Intel Celeron-A, 400 MHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Celeron-A, 400 MHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd1f2e3d2-b5dc-4ce4-9cfd-5923d5a4180d', 'cpu', 'Intel Pentium III', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Pentium III' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'add40374-bf28-46ec-bdf1-447617d88ef5', 'cpu', 'Intel Pentium(R) 4', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel Pentium(R) 4' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '74ba12ff-c830-40d9-b37b-54691284149f', 'cpu', 'Intel(R) Celeron(R)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1a372278-c30b-4174-8ff5-692707b363a6', 'cpu', 'Intel(R) Celeron(R) CPU', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) CPU' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e5e6acca-7c02-47ef-9586-48aa35c6152f', 'cpu', 'Intel(R) Celeron(R) CPU 1007U @ 1.50GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) CPU 1007U @ 1.50GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '104b61e0-d4c6-4f96-9edd-ee8109ac26ee', 'cpu', 'Intel(R) Celeron(R) CPU 2.66GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) CPU 2.66GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a54d6b68-a74b-4823-a7bf-ebb19e67ac10', 'cpu', 'Intel(R) Celeron(R) CPU 2.80GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) CPU 2.80GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '813f7cc3-37d3-4d9e-8667-0fe9da64540c', 'cpu', 'Intel(R) Celeron(R) CPU E3200 @ 2.40GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) CPU E3200 @ 2.40GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '06b8985e-f7e0-43a7-92ca-f2a52a8dea3a', 'cpu', 'Intel(R) Celeron(R) D CPU 220 @ 1.20GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) D CPU 220 @ 1.20GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ccce2da1-1e7b-4055-90f2-be708635ab98', 'cpu', 'Intel(R) Celeron(R) D CPU 3.06GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) D CPU 3.06GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a51b2bfc-32f6-4f9c-ad4e-bb629253743b', 'cpu', 'Intel(R) Celeron(R) D CPU 3.33GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Celeron(R) D CPU 3.33GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8117bc3f-4e50-404b-8ddf-1286283982e8', 'cpu', 'Intel(R) Core(TM) i3 CPU', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Core(TM) i3 CPU' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1e3b0e3c-8bbd-4237-85e9-7bc249615645', 'cpu', 'Intel(R) Core(TM) i5-9400 CPU @ 2.90GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Core(TM) i5-9400 CPU @ 2.90GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'afa5a717-5a25-4f8b-869f-74d85794227d', 'cpu', 'Intel(R) Core(TM)2 Quad CPU Q8400 @ 2.66GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Core(TM)2 Quad CPU Q8400 @ 2.66GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '857c82af-3b99-43f8-91a6-99ed8a34f667', 'cpu', 'Intel(R) Core(TM)2 Quad CPU Q9400 @ 2.66GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Core(TM)2 Quad CPU Q9400 @ 2.66GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '308b5b05-7a6d-4996-b829-9bf29d1f9563', 'cpu', 'Intel(R) Pentium(R) 4 CPU', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) 4 CPU' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1ab195cd-c9d8-4e19-9d37-389905211540', 'cpu', 'Intel(R) Pentium(R) 4 CPU 2.80GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) 4 CPU 2.80GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '23b7d2e4-1657-42c1-bec4-ef41f014cf8c', 'cpu', 'Intel(R) Pentium(R) 4 CPU 3.00GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) 4 CPU 3.00GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f5a25f9c-58b0-42ba-9060-fd242452ddab', 'cpu', 'Intel(R) Pentium(R) 4 processor', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) 4 processor' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ed7ac945-eb92-4fe7-b379-31af59429584', 'cpu', 'Intel(R) Pentium(R) D CPU 2.66GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) D CPU 2.66GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0dda91b2-93d4-4536-b6e1-2dccaa847fd2', 'cpu', 'Intel(R) Pentium(R) Dual CPU T2390 @ 1.86GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) Dual CPU T2390 @ 1.86GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8aa6b46-4329-472a-953d-abf108fd93d0', 'cpu', 'Intel(R) Pentium(R) III processor', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) III processor' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '170a886a-5770-4d81-b7d1-34b566bd8b9b', 'cpu', 'Intel(R) Pentium(R) M processor 1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Pentium(R) M processor 1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6930d0ee-9ee8-44b1-ae26-4dd047887121', 'cpu', 'Intel(R) Xeon(R) CPU E5-2630 v3 @ 2.40GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Xeon(R) CPU E5-2630 v3 @ 2.40GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a2b6a939-e41c-47e0-af74-0510d7d33576', 'cpu', 'Intel(R) Xeon(R) CPU E5504 @ 2.00GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Xeon(R) CPU E5504 @ 2.00GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aaa653ed-2325-4d81-bd68-d7ea52fb8d3f', 'cpu', 'Intel(R) Xeon(R) CPU E5506 @ 2.13GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Xeon(R) CPU E5506 @ 2.13GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f6a91a9f-1508-4242-946e-5e95f3df7668', 'cpu', 'Intel(R) Xeon(R) CPU E5630 @ 2.53GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Xeon(R) CPU E5630 @ 2.53GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aba5e2cc-0359-4b2c-a41b-5b12d1fe3b0a', 'cpu', 'Intel(R) Xeon(R) Silver 4110 CPU @ 2.10GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Xeon(R) Silver 4110 CPU @ 2.10GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4ef7bcd3-6821-4a21-a760-f51fd4fa363d', 'cpu', 'Intel(R) Xeon(TM) Processor 2.80GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Intel(R) Xeon(TM) Processor 2.80GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8148c8b-27f5-45e8-87c8-77966725e417', 'cpu', 'Null', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Null' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a80d8c06-42c4-4533-954e-5bc4f8229800', 'cpu', 'Pentium', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Pentium' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'cb679c7b-290c-48ee-9cda-2ac5653fbbd9', 'cpu', 'PENTIUM III', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'PENTIUM III' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '245501c9-2011-42a7-aed3-d6232de51330', 'cpu', 'Pentium(R) Dual-Core CPU E6300 @ 2.80GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Pentium(R) Dual-Core CPU E6300 @ 2.80GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2b364fd5-50ac-4da0-99fe-b4dc7a943fad', 'cpu', 'Pentium(R) Dual-Core CPU E6500 @ 2.93GHz', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Pentium(R) Dual-Core CPU E6500 @ 2.93GHz' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fd5d232e-6b22-4e01-8a45-ec3d87ee19a5', 'cpu', 'Pentium-IV', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'cpu' AND name = 'Pentium-IV' COLLATE NOCASE);

-- === hdd ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b42c29e4-0ffe-4c1c-81c7-b55c4d2be005', 'hdd', 'FUJITSU MBA3147RC SCSI Disk Device (147 ГБ, 15000 RPM, Serial Attached SCSI)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'FUJITSU MBA3147RC SCSI Disk Device (147 ГБ, 15000 RPM, Serial Attached SCSI)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4d21fbf7-48e4-4e7a-a985-9ed4e91270c9', 'hdd', 'FUJITSU MHV2040BH', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'FUJITSU MHV2040BH' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd5fd5e9a-bd75-437d-85c5-b40f4fc4f70a', 'hdd', 'FUJITSU MPE3064AT', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'FUJITSU MPE3064AT' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a6951bfc-96b1-47ef-aaf4-181ac77e2ccf', 'hdd', 'FUJITSU MPE3084AE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'FUJITSU MPE3084AE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '37150db2-e95f-44c3-994f-5c4fed272d5e', 'hdd', 'FUJITSU MPG3204AH E', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'FUJITSU MPG3204AH E' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '477103d0-8310-4055-9836-5f6b8e1a481b', 'hdd', 'GB0160EAPRR SCSI Disk Device (149 ГБ)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'GB0160EAPRR SCSI Disk Device (149 ГБ)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1480dab0-de77-47a0-9f3c-99574cdaed89', 'hdd', 'GENERIC IDE DISK TYPE47', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'GENERIC IDE DISK TYPE47' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '728f44cb-081d-4e03-b8c4-d41ed36f0181', 'hdd', 'GENERIC IDE DISK TYPE55', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'GENERIC IDE DISK TYPE55' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2dfc9b81-f42e-4f79-b86d-b81cb0ef3d6c', 'hdd', 'HDS728080PLA380', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'HDS728080PLA380' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '74156c13-e916-4016-a3cd-f8723e653c95', 'hdd', 'HGST HUS722T1TALA604', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'HGST HUS722T1TALA604' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '76d52493-eb33-4134-ae76-4bf047a5bdd3', 'hdd', 'HGST HUS722T1TALA604 (1 ТБ, 7200 RPM, SATA-III)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'HGST HUS722T1TALA604 (1 ТБ, 7200 RPM, SATA-III)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '824e452e-a0bc-4a02-8e4e-c401f32b5048', 'hdd', 'HP LOGICAL VOLUME SCSI Disk Device (558 ГБ)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'HP LOGICAL VOLUME SCSI Disk Device (558 ГБ)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '55d95d1d-0fe6-418f-a632-8a32e28a25bc', 'hdd', 'IFT A12E-G2121-2 SCSI Disk Device (1862 ГБ)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'IFT A12E-G2121-2 SCSI Disk Device (1862 ГБ)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '052a3545-90b8-4e14-94ed-ee7f825a2b9a', 'hdd', 'Intel Raid 1 Volume SCSI Disk Device (884 ГБ)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Intel Raid 1 Volume SCSI Disk Device (884 ГБ)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '878567af-9acd-4977-9331-b3da386b12e4', 'hdd', 'Maxtor 2B010H1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 2B010H1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9e5ed309-1892-4b85-b7a6-57a09002fa06', 'hdd', 'Maxtor 2B010H1 (10 Гб, 5400 RPM, Ultra-ATA/100)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 2B010H1 (10 Гб, 5400 RPM, Ultra-ATA/100)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0c3f472d-5e8f-4eaf-9e72-c701772c2e09', 'hdd', 'Maxtor 2B020H1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 2B020H1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '52669f97-83c3-4d35-a2e9-e8440ca27cb2', 'hdd', 'Maxtor 2R010H1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 2R010H1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '56af7955-d6da-43a3-aceb-cb93acb19ae2', 'hdd', 'Maxtor 6E020L0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 6E020L0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '099d4546-0d65-439d-b905-331381bc19f6', 'hdd', 'Maxtor 6E030L0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 6E030L0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0c8a522e-d4e2-4816-b0bb-7fa41b390fa2', 'hdd', 'Maxtor 6E040L0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Maxtor 6E040L0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6d21a4e8-e4fb-49a8-8955-9e8fdd214912', 'hdd', 'MAXTOR 6L020J1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'MAXTOR 6L020J1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '84c1f0d1-91c3-4801-8990-00b9a9b65d08', 'hdd', 'MAXTOR STM3160811AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'MAXTOR STM3160811AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '76fd5329-78b9-4292-88b2-20f7bb6e735a', 'hdd', 'MAXTOR STM3500320AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'MAXTOR STM3500320AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '50df9bc9-e9ef-4f84-8480-09744bb519b6', 'hdd', 'MAXTOR STM380815AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'MAXTOR STM380815AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6f8c702b-5391-4132-8d3f-1ef3122a9db1', 'hdd', 'MEGARAID LD 0 MEGARAID SCSI Disk Device (34 Гб)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'MEGARAID LD 0 MEGARAID SCSI Disk Device (34 Гб)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5b53a809-2ff0-4915-a69a-cd7f02af5607', 'hdd', 'r1 (233 ГБ, IDE)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'r1 (233 ГБ, IDE)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f4a2781f-4098-43e1-a6a7-57d45a0c8b22', 'hdd', 'SAMSUNG HD080HJ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG HD080HJ' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ad7b6266-c942-4df9-9718-01024768db4a', 'hdd', 'SAMSUNG HD160HJ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG HD160HJ' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '402a4717-37d4-428d-ab24-33ddfc6761ba', 'hdd', 'SAMSUNG HD321HJ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG HD321HJ' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4ee85c31-9e15-4883-a3e9-50bbd58b3ce6', 'hdd', 'SAMSUNG HD322HJ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG HD322HJ' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a1b07abd-ebfa-4415-b6a8-1694bdd6c73f', 'hdd', 'SAMSUNG SP0401N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SP0401N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '09555f49-2042-4dc1-a31f-8896b217a28e', 'hdd', 'SAMSUNG SP0411N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SP0411N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6f8c2487-12ef-4af0-9a86-b79dc4d3a3eb', 'hdd', 'SAMSUNG SP0802N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SP0802N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '17f95c99-64dc-49e9-a877-c90094720d52', 'hdd', 'SAMSUNG SP0822N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SP0822N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a894fc5d-85f9-4929-949a-ddc02f05b1fb', 'hdd', 'SAMSUNG SP0842N', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SP0842N' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8c2c3df8-1e7b-4dc4-a3fc-393d40f9b13f', 'hdd', 'SAMSUNG SP2504C', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SP2504C' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f9574bac-389f-4b04-ab13-c15e4038419a', 'hdd', 'SAMSUNG SV1021H', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SAMSUNG SV1021H' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c511c3c1-0a79-4f32-a103-87445cb973c5', 'hdd', 'SEAGATE ST3146356SS SCSI Disk Device (146 ГБ, 15000 RPM, Serial Attached SCSI)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SEAGATE ST3146356SS SCSI Disk Device (146 ГБ, 15000 RPM, Serial Attached SCSI)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5a055c0a-65e9-4cbb-b63d-507030d36b47', 'hdd', 'SEAGATE ST3146755SS SCSI Disk Device (136 ГБ)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SEAGATE ST3146755SS SCSI Disk Device (136 ГБ)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4248d235-8126-43bd-b533-5b1edafa1165', 'hdd', 'SEAGATE ST336607LW', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SEAGATE ST336607LW' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9d175701-3ad7-4c69-bc04-39bbfce2e3dc', 'hdd', 'SEAGATE ST336607LW SCSI Disk Device (36 Гб, 10000 RPM, Ultra320 SCSI)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'SEAGATE ST336607LW SCSI Disk Device (36 Гб, 10000 RPM, Ultra320 SCSI)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '13517f2e-63aa-4866-b345-3dfef988b26f', 'hdd', 'ST3120022A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3120022A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7e194603-528a-4952-852b-1c09cb38f808', 'hdd', 'ST3120026A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3120026A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2fa0778a-337a-4453-bfd9-1dc83c2214a7', 'hdd', 'ST3120026AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3120026AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'aa5bc3c8-814e-481f-947b-cff357c74f29', 'hdd', 'ST3120813AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3120813AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e485542d-e2f7-49fd-889c-3aa0dcf40ad8', 'hdd', 'ST3120827AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3120827AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8e96ea76-9a6d-4a7d-bd19-682b4e692cdb', 'hdd', 'ST3160811AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3160811AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bbd76f08-bc86-4d5c-b918-d658eb52cfe3', 'hdd', 'ST3160813AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3160813AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '755ac639-bff2-419d-a9a5-b656b74e41a1', 'hdd', 'ST3160815AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3160815AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '93d6f99c-bc12-47c0-9b26-dc91568554a4', 'hdd', 'ST3160815SV', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3160815SV' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a13e9e35-564b-415a-a671-b18638a38f97', 'hdd', 'ST320011A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST320011A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f01afd57-92a8-4804-b48c-4a68ff08fc99', 'hdd', 'ST3200826AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3200826AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7f30802d-58d4-496d-a951-007460cc5eb1', 'hdd', 'ST3200827AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3200827AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e36e5841-0038-4ce2-ab1b-2fe1e6f1ef16', 'hdd', 'ST320410A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST320410A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'eb7808d8-131a-46a3-9bce-18a6f0a4dcb7', 'hdd', 'ST320413A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST320413A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c680402e-2c62-4ece-b96c-ff29c2705237', 'hdd', 'ST3250410AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3250410AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c8f92314-9ba4-4420-a584-30f7fc7203aa', 'hdd', 'ST3320418AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3320418AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1adc8c25-cb24-4eaf-818b-c9a72a0b2bbe', 'hdd', 'ST3320613AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3320613AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '93d36dc3-a73c-42a3-82a0-8e9c570e2550', 'hdd', 'ST340014A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST340014A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f96a9170-69e4-44a9-943d-e16ae33f9ffa', 'hdd', 'ST340016A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST340016A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'abc310bf-4401-420f-a906-16afc996114c', 'hdd', 'ST3500320AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3500320AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e0be1037-34f1-4e01-a4ca-8ee8017cd0d3', 'hdd', 'ST3500410AS ATA Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3500410AS ATA Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3d47eda0-cbc0-4cb1-81c0-b7e8810d636a', 'hdd', 'ST3500418AS ATA Device (500 ГБ, 7200 RPM, SATA-II)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3500418AS ATA Device (500 ГБ, 7200 RPM, SATA-II)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '983cfbf6-c842-4921-8ee2-4e8c0b45e313', 'hdd', 'ST360015A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST360015A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ef650251-41d8-4b3e-b79f-3a9d8483ed7f', 'hdd', 'ST3750528AS ATA Device', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3750528AS ATA Device' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0dfa2c94-8377-4e6f-9e9f-bb585c3a0a4d', 'hdd', 'ST380011A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST380011A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '12a773f3-724f-44b3-9965-6f2f8e819c72', 'hdd', 'ST3802110A', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3802110A' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '049a06e6-9395-4dc3-815d-88a14c2fec40', 'hdd', 'ST3808110AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST3808110AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd90f3d7f-c4e9-4073-8f37-09f12fc7bc85', 'hdd', 'ST380811AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST380811AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '926f0147-601a-4be2-86df-27306f8dfb22', 'hdd', 'ST380815AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST380815AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5f52d056-1ae3-4e5d-8325-f1a782e7f6d7', 'hdd', 'ST500DM002-1BD142 (500 ГБ, 7200 RPM, SATA-III)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST500DM002-1BD142 (500 ГБ, 7200 RPM, SATA-III)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b815b3c1-2eb1-448d-b949-203a62422b33', 'hdd', 'ST9250315AS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'ST9250315AS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd2b2fd71-8da7-4b97-8a6a-ff27f2ab6b21', 'hdd', 'TSSTcorp CDDVDW SH-S223F', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'TSSTcorp CDDVDW SH-S223F' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ba601f90-33af-4aec-b939-0f31a5a8203a', 'hdd', 'WDC WD1003FZEX-00MK2A0 (1 ТБ, 7200 RPM, SATA-III)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD1003FZEX-00MK2A0 (1 ТБ, 7200 RPM, SATA-III)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '20365997-26ca-4a4f-bc50-55fc6ba25713', 'hdd', 'WDC WD10EZEX-08WN4A0 (1 ТБ, 7200 RPM, SATA-III)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD10EZEX-08WN4A0 (1 ТБ, 7200 RPM, SATA-III)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '93d4a743-635d-4a54-b26c-3ed94a76f04a', 'hdd', 'WDC WD1200JS-00MHB1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD1200JS-00MHB1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4c32d969-4519-471f-8852-824c609c8e4f', 'hdd', 'WDC WD1600AAJS-61M0A0 (160 ГБ, 7200 RPM, SATA-II)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD1600AAJS-61M0A0 (160 ГБ, 7200 RPM, SATA-II)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '500b2a96-071f-4b05-93e1-7712e2e52e22', 'hdd', 'WDC WD1600AVJS-63WNA0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD1600AVJS-63WNA0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a82caeaa-b1a1-4df5-bfe6-e1937058492f', 'hdd', 'WDC WD1600BEVT-22ZCT0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD1600BEVT-22ZCT0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a7798c06-08e4-4c3f-8948-a56b4329a52f', 'hdd', 'WDC WD2500JS-22NCB1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD2500JS-22NCB1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c3feccaa-dec7-45e9-8701-24cd1b84997e', 'hdd', 'WDC WD2502ABYS-02B7A0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD2502ABYS-02B7A0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '110cac05-ee1d-4c44-a1af-9160e27c6ad3', 'hdd', 'WDC WD400BB-00GFA0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD400BB-00GFA0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '74a17bab-485b-4a90-a54a-aa6e208ed033', 'hdd', 'WDC WD400BB-00JHA0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD400BB-00JHA0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a9fe5da1-6b87-43f0-a1f3-5cca4bb03e8f', 'hdd', 'WDC WD5002ABYS-02B1B0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD5002ABYS-02B1B0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fd2e3bd1-4a24-45b7-81d6-68e93d08cbfa', 'hdd', 'WDC WD800BB-00JHC0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD800BB-00JHC0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f3b53e5e-abc2-4b64-a41f-c8bf12ab38fa', 'hdd', 'WDC WD800BB-00JKA0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD800BB-00JKA0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fe86112c-f285-4bf8-8888-efd3f23903df', 'hdd', 'WDC WD800BB-08JHC0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD800BB-08JHC0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '03174130-867c-4e10-96fd-2ecda3f0be96', 'hdd', 'WDC WD800JD-19MSA1', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'WDC WD800JD-19MSA1' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0bf826a5-6a73-42d6-9211-b43f840799e5', 'hdd', 'Wine Disk Drive', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'hdd' AND name = 'Wine Disk Drive' COLLATE NOCASE);

-- === ram ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '95f54676-f7e7-4c5b-a2d7-bec74d409d22', 'ram', '1 ГБ (2 ranks, 8 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '1 ГБ (2 ranks, 8 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8afa7230-dd11-4b88-a0d3-31698471a1ab', 'ram', '1 Гб (1 rank, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '1 Гб (1 rank, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd51e22f6-7db6-4ceb-a5b3-f347c810f830', 'ram', '1 Гб (1 rank, 8 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '1 Гб (1 rank, 8 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c105766d-3564-4ae9-8b91-e775538b3210', 'ram', '1 Гб (2 ranks, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '1 Гб (2 ranks, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6cbd0529-0201-4cc5-b6e2-4113f6fc4fca', 'ram', '1024 Мб (1 rank, 8 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '1024 Мб (1 rank, 8 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dfa9ae1d-e1fb-4e38-aa11-28e79348bec7', 'ram', '1024 Мб (2 ranks, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '1024 Мб (2 ranks, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9a43bcb6-40e0-43fe-be20-0c3228626692', 'ram', '128 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '128 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ece64faf-86b5-48d7-bb7b-e8081c0ee4d7', 'ram', '128 Мб (1 rank, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '128 Мб (1 rank, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '22d62af3-8da4-47bd-a211-81c81f98e72c', 'ram', '128 Мб (1 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '128 Мб (1 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7e66a18d-3a65-4213-8ed4-766c9a5fa694', 'ram', '16 ГБ (2 ranks, 16 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '16 ГБ (2 ranks, 16 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '484bbb04-a490-4f9f-aaf0-1cf5bd118412', 'ram', '2 Гб (2 ranks, 8 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '2 Гб (2 ranks, 8 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd705e456-6eae-4d96-a4b2-65581962b7d7', 'ram', '253 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '253 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2452aa95-0f42-4ded-808c-68885f0cf101', 'ram', '256 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '256 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b977001e-81b7-40cd-8c5d-54cc3393e209', 'ram', '256 Мб (1 rank, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '256 Мб (1 rank, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '99a8f976-69d4-49f6-93b8-b99617a4039d', 'ram', '256 Мб (1 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '256 Мб (1 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e305b5c8-8ce2-4648-b69f-b9940d9cdf73', 'ram', '256 Мб (2 ranks, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '256 Мб (2 ranks, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e6de0ac4-8619-4ddc-9279-e61fe600771a', 'ram', '256 Мб (2 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '256 Мб (2 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dd439a08-a31c-47ef-a0b3-e05abd77281b', 'ram', '256 Мб (SDRAM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '256 Мб (SDRAM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0ae9d9c9-1171-4eb5-aac4-f475376a31a7', 'ram', '32 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '32 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '611ddc49-df0e-4c7e-ad44-d6caa9146d8c', 'ram', '32 Мб (1 rank, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '32 Мб (1 rank, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '947d1734-6dfe-408d-a35e-fc80f260f1d6', 'ram', '32 Мб (1 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '32 Мб (1 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd1fb26f5-7a86-4a96-9ff8-14a70fadb6c9', 'ram', '4 ГБ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '4 ГБ' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f8155c26-cdfd-490d-b4b8-161096ed1a01', 'ram', '4 ГБ (1 rank, 8 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '4 ГБ (1 rank, 8 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '053fc6d7-f769-4084-a38c-d231e6975860', 'ram', '448 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '448 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6d16a3ec-2b5e-4c1e-a448-906deea52c82', 'ram', '448 Мб (DDR2 SDRAM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '448 Мб (DDR2 SDRAM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e92b65b1-45b3-48ab-9b8a-35b31e70cfc3', 'ram', '480 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '480 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '08d5cad2-74a7-4d99-998c-277302e08b8b', 'ram', '512 Mb', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '512 Mb' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f9734fc2-82da-46e5-896d-407f952ded5b', 'ram', '512 Мб (1 rank, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '512 Мб (1 rank, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ef325a5e-dd1b-4137-b2c3-746e5ff028e0', 'ram', '512 Мб (1 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '512 Мб (1 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dd9569e4-a045-463b-9003-f5ce8822f5de', 'ram', '512 Мб (2 ranks, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '512 Мб (2 ranks, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3bf48d33-1734-4883-9edd-ab7d109ef8f5', 'ram', '512 Мб (2 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '512 Мб (2 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a8fb9b0b-e2d3-42ec-85c3-f4e14bdd75a0', 'ram', '64 Мб', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '64 Мб' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0a3cc99f-4d57-4e2a-a6f0-86162caf2027', 'ram', '64 Мб (1 rank, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '64 Мб (1 rank, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bc87b9dd-283c-4ce4-a1a1-4d7e1c990862', 'ram', '64 Мб (1 rows, 4 banks)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '64 Мб (1 rows, 4 banks)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'de02d3fc-88ce-4805-a5be-35651fbb14f4', 'ram', '8 ГБ', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'ram' AND name = '8 ГБ' COLLATE NOCASE);

-- === svga ===
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b4bec164-4707-40f8-b079-4600333736ab', 'svga', '()', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = '()' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '9c017e51-2518-4b6a-b873-8d155eeb5c46', 'svga', 'ASPEED Graphics Family(WDDM)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ASPEED Graphics Family(WDDM)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd40d2e40-b246-422d-90b1-e2118f07ad9d', 'svga', 'ATI ES1000', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI ES1000' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '80596e1f-3059-45fc-bbea-48dfc14bb292', 'svga', 'ATI Radeon  HD310', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Radeon  HD310' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0f62f4f2-cb8f-4975-b350-20dba149a3e9', 'svga', 'ATI Radeon X1200 Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Radeon X1200 Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '573d24d1-dfce-4feb-81ce-2256599776cb', 'svga', 'ATI Radeon Xpress 1250', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Radeon Xpress 1250' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '921cc16e-b134-43e8-8d20-df9db009997a', 'svga', 'ATI RADEON XPRESS 200 Series', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI RADEON XPRESS 200 Series' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4d0dcb7e-1dca-4d25-a114-fd1fc03c75c2', 'svga', 'ATI RAGE Mobility', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI RAGE Mobility' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd2ea4181-db63-4fe2-b845-53cb450bed08', 'svga', 'ATI RS690', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI RS690' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2162179c-de05-4296-ad28-0ef871193406', 'svga', 'ATI Technologies Inc. 3D RAGE IIC PCI', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Technologies Inc. 3D RAGE IIC PCI' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3ea63dce-94c2-4ae5-8851-9a2ec870203a', 'svga', 'ATI Technologies Inc. RAGE P/M Mobility AGP 2X', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Technologies Inc. RAGE P/M Mobility AGP 2X' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '418c8696-db66-4621-ad7b-8a6bb10c0e13', 'svga', 'ATI Technologies Inc. RAGE XL AGP 2X', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Technologies Inc. RAGE XL AGP 2X' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6a49c017-ceba-4bcc-ae8f-fb18ecbf2afc', 'svga', 'ATI Technologies, Inc. 3D RAGE PRO AGP 2X', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Technologies, Inc. 3D RAGE PRO AGP 2X' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e7168496-a884-4a2b-bf01-c9df493f354c', 'svga', 'ATI Technologies, Inc. RAGE XL PCI', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'ATI Technologies, Inc. RAGE XL PCI' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '76206a05-0a47-41d9-af43-556d90f40bca', 'svga', 'GeForce FX 5200', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'GeForce FX 5200' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c4cbe8f2-f704-4575-a54c-b4c35f58cb52', 'svga', 'GeForce4 MX 440 with AGP8X', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'GeForce4 MX 440 with AGP8X' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '00b7f9b3-3db6-4c0c-9475-0c9c9f81fdea', 'svga', 'Intel(r) 82815 Graphics Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(r) 82815 Graphics Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3de0e469-86f5-416e-8b4c-08d599a45d42', 'svga', 'Intel(R) 82815 Graphics Controller (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) 82815 Graphics Controller (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e73e2d87-edda-44b6-ae79-ee3a420f9fb5', 'svga', 'Intel(R) 82845G Graphics Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) 82845G Graphics Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dd2741f9-90ac-4e2b-8fa1-56de8de33e50', 'svga', 'Intel(R) 82845G/GL/GE/PE/GV Graphics Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) 82845G/GL/GE/PE/GV Graphics Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '83373487-8bbe-4c30-817b-a90bf22b474d', 'svga', 'Intel(R) 82865G Graphics Controller', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) 82865G Graphics Controller' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '74f23b1d-91a5-4f3a-ba92-db31654b64a0', 'svga', 'Intel(R) 82915G/GV/910GL Express Chipset Family', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) 82915G/GV/910GL Express Chipset Family' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c1b2afba-27cc-4901-9793-86d3217e8d74', 'svga', 'Intel(R) 82945G Express Chipset Family', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) 82945G Express Chipset Family' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '750f31bc-1548-42fe-977f-6120a6695009', 'svga', 'Intel(R) G35 Express Chipset Family', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) G35 Express Chipset Family' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '135057c0-e7ac-4df3-b95a-a6f64c2fdd78', 'svga', 'Intel(R) G41 Express Chipset', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) G41 Express Chipset' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '0d8c68f9-7c3f-45ee-aadf-d81235adb8a4', 'svga', 'Intel(R) G45/G43 Express Chipset', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) G45/G43 Express Chipset' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '8755687c-75bf-41ee-b091-b401f92289ad', 'svga', 'Intel(R) HD Graphics 4000', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) HD Graphics 4000' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dd582484-2c62-4b50-a5af-dfa81fb261d1', 'svga', 'Intel(R) Q45/Q43 Express Chipset', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Intel(R) Q45/Q43 Express Chipset' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '6e0ac0cb-fb24-44b0-9f2d-4cb9dee91d42', 'svga', 'Matrox G200eh (HP) WDDM 2.0', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Matrox G200eh (HP) WDDM 2.0' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'd6580353-df4f-42ef-899e-d228b38df1a3', 'svga', 'Matrox Graphics G200e (ServerEngines)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Matrox Graphics G200e (ServerEngines)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a1b77907-4ed6-42c5-b827-5e01b70dfc8c', 'svga', 'Matrox Graphics G200eW (Nuvoton)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Matrox Graphics G200eW (Nuvoton)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1325eb1d-4f08-43b2-bdb5-22451cd0d9a5', 'svga', 'Mobile Intel(R) 915GM/GMS,910GML Express Chipset Family', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Mobile Intel(R) 915GM/GMS,910GML Express Chipset Family' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a9d8d7d5-6ee1-48a0-b7fa-0d2e71165ac1', 'svga', 'Mobile Intel(R) 965 Express Chipset Family', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Mobile Intel(R) 965 Express Chipset Family' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '19bc3513-d261-4d6a-80d9-8faebd8096cf', 'svga', 'NVIDIA GeForce 6100', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6100' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'de315ac3-9932-4d5a-aba6-0874d7fcce52', 'svga', 'NVIDIA GeForce 6100 nForce 405', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6100 nForce 405' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '35c7d705-a76a-41da-acea-5dea6e0cb672', 'svga', 'NVIDIA GeForce 6100 nForce 430', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6100 nForce 430' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'dde71061-96c2-495f-ac33-23ed28f23fec', 'svga', 'NVIDIA GeForce 6150SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6150SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '905b5cd3-5460-4bef-bdba-a5d035ec4c02', 'svga', 'NVIDIA GeForce 6150SE nForce 430', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6150SE nForce 430' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '770d06fb-b2ea-47ef-aa0d-0c3e39a5168f', 'svga', 'NVIDIA GeForce 6600 GT', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6600 GT' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '660f6a9c-a22c-4c01-8db6-07f2dd558579', 'svga', 'NVIDIA GeForce 6600 LE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 6600 LE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '84af275d-5ace-4eb4-8f11-8c72a0697b13', 'svga', 'NVIDIA GeForce 7050 PV / NVIDIA nForce 630a', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 7050 PV / NVIDIA nForce 630a' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c3b24057-8378-4582-9706-0861d8e1393b', 'svga', 'NVIDIA GeForce 7300 GS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 7300 GS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '1bbf65a6-4d71-4f3a-9fec-baa017bbaf0d', 'svga', 'NVIDIA GeForce 8200', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 8200' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a5075a57-a36d-4c73-8d4f-552442da4010', 'svga', 'NVIDIA GeForce 8300', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 8300' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '3c0d4e3e-5b09-4cd8-a10d-9f864fb35664', 'svga', 'nVIDIA GeForce 8400 GS', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'nVIDIA GeForce 8400 GS' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '5a426485-a17a-4ce2-8b60-afa59bceb533', 'svga', 'NVIDIA GeForce 9600 GT', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce 9600 GT' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'acec57fb-75fe-4f33-82f2-290fb2087b3c', 'svga', 'NVIDIA GeForce FX 5200', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce FX 5200' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30282edc-d4f9-4678-a0b9-72a2a6d605ee', 'svga', 'NVIDIA GeForce FX 5200 (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce FX 5200 (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '89abe98b-917d-4da5-b071-ba06d02d80ef', 'svga', 'NVIDIA GeForce FX 5500', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce FX 5500' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'da4e7ad8-f46f-4563-b315-7adf7b4e4565', 'svga', 'NVIDIA GeForce2 MX 100/200', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce2 MX 100/200' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ec724eb6-07af-4074-a29a-eaf3c112f30d', 'svga', 'NVIDIA GeForce2 MX/MX 400', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce2 MX/MX 400' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '58188423-4148-4253-a31c-7cfcb3b802a6', 'svga', 'NVIDIA GeForce2 MX/MX 400 (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce2 MX/MX 400 (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a5605df7-1360-4435-a5ab-a5b774a8266a', 'svga', 'NVIDIA GeForce4 MX 4000', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce4 MX 4000' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8db5e44-6a5b-41ad-afd1-78b4a7852d51', 'svga', 'NVIDIA GeForce4 MX 440 with AGP8X', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA GeForce4 MX 440 with AGP8X' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '19576a8c-49ee-4fc8-b716-f63b85703f68', 'svga', 'NVIDIA Quadro FX 380', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA Quadro FX 380' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '770da54a-e671-4610-8a58-b286e2a0e588', 'svga', 'NVIDIA RIVA TNT', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA RIVA TNT' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '842d9edb-e99a-40c6-80f7-2db34dcd0ef2', 'svga', 'NVIDIA RIVA TNT (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA RIVA TNT (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '96eebce6-6d2b-479f-8600-1b4dc690350a', 'svga', 'NVIDIA RIVA TNT2 Model 64/Model 64 Pro', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA RIVA TNT2 Model 64/Model 64 Pro' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c076d309-3f1a-458c-b59b-dc571e29c6b4', 'svga', 'NVIDIA RIVA TNT2 Model 64/Model 64 Pro (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA RIVA TNT2 Model 64/Model 64 Pro (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '246c2b0f-847f-43ad-a549-16ef4f54280a', 'svga', 'NVIDIA RIVA TNT2/TNT2 Pro', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA RIVA TNT2/TNT2 Pro' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7b53a4ea-fbaf-4432-ab66-2aeadc9f4713', 'svga', 'NVIDIA RIVA TNT2/TNT2 Pro (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA RIVA TNT2/TNT2 Pro (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c8d718d8-1fee-4a13-8e3c-45b2ae0558a6', 'svga', 'NVIDIA Vanta/Vanta LT (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'NVIDIA Vanta/Vanta LT (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fa64af4e-21ed-4f6f-bc5d-f8d34e3c625d', 'svga', 'Quadro P620', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Quadro P620' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2b0e64f0-851a-46e5-b5b7-4b8b81a82755', 'svga', 'RADEON 9200 PRO Family (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'RADEON 9200 PRO Family (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '48ca30f2-2935-4cf2-954e-85cb6c910fb6', 'svga', 'RADEON 9250 - Secondary', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'RADEON 9250 - Secondary' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b2be10cf-0300-4484-999c-61847febb96a', 'svga', 'RADEON 9550 Secondary', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'RADEON 9550 Secondary' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'bdd94ad9-93f0-455f-8270-3b0b202a6e48', 'svga', 'Radeon X1300 Series Secondary', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Radeon X1300 Series Secondary' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2fe1cd14-7571-4a0e-bc2d-0462e7e7567f', 'svga', 'RAGE XL PCI', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'RAGE XL PCI' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '2e015b57-62e2-487f-b196-92d4a5d0b3f9', 'svga', 'RAGE XL PCI Family (Microsoft Corporation)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'RAGE XL PCI Family (Microsoft Corporation)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'e8aea966-146b-413e-a29d-1e2865c2d619', 'svga', 'S3 Graphics Inc. Savage4', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'S3 Graphics Inc. Savage4' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '576dcbe8-0539-4ad3-ac88-8ed049bee9e9', 'svga', 'S3 Trio64V2-DX/GX (775/785)', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'S3 Trio64V2-DX/GX (775/785)' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7552f8e0-c5e8-4b9d-9b14-7317fe93acc5', 'svga', 'SAPPHIRE RADEON 9250', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SAPPHIRE RADEON 9250' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '66283781-003b-4fdf-bbe9-49f6c3473aeb', 'svga', 'SiS 5598/6326', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 5598/6326' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '7089f37d-eb7a-4e80-ba50-8a178601d2de', 'svga', 'SiS 650_651_M650_740', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 650_651_M650_740' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'b4c06f1d-3fb8-4459-851f-04eb1fc9f276', 'svga', 'SiS 650_651_M650_M652_740', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 650_651_M650_M652_740' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '704fece4-d004-4aa4-ac8e-b35a55f99270', 'svga', 'SiS 651', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 651' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fffd7aaa-7e74-41c6-9208-94b3c97af0f0', 'svga', 'SiS 651_661FX_741_760_760GX_M661FX_M661MX_M741_M760_M760GX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 651_661FX_741_760_760GX_M661FX_M661MX_M741_M760_M760GX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'c3bde61a-2bd9-47b8-9453-20566c0a5265', 'svga', 'SiS 651_661FX_741_760_M661FX_M661MX_M741_M760', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 651_661FX_741_760_M661FX_M661MX_M741_M760' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'fbcb5609-8e81-480a-ab4d-aaa2e6e65632', 'svga', 'SiS 661FX', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS 661FX' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'a3e8c757-417f-425b-b42b-b2858d45df4c', 'svga', 'SiS Mirage 3 Graphics', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS Mirage 3 Graphics' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '4c5db261-ab85-427d-8c91-85765e4adca6', 'svga', 'SiS Mirage Graphics', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'SiS Mirage Graphics' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '48930499-0cc3-432e-b34a-bd904ee50291', 'svga', 'Standard VGA Graphics Adapter', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'Standard VGA Graphics Adapter' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '61da3e67-fd64-4496-9e08-ffcdcb4b4bf1', 'svga', 'VGA', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'VGA' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'ddee9c8d-1d6c-4b58-b50d-a82787cc086c', 'svga', 'VIA Chrome9 HC IGP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'VIA Chrome9 HC IGP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '291ac51c-7266-4a95-ad2f-8455799f8daf', 'svga', 'VIA/S3G UniChrome Pro IGP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'VIA/S3G UniChrome Pro IGP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT 'f1b5cd68-11d7-41a6-8db8-e3faec35688d', 'svga', 'VIA/S3G UniChromeII Graphics', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type = 'svga' AND name = 'VIA/S3G UniChromeII Graphics' COLLATE NOCASE);
)CLASSDICT";
    return QByteArray(sql);   // strlen по '\0' (sql - const char*)
}

QByteArray seedSql()
{
    // Этап 18: содержимое database/seed_sqlite.sql (эталон) в коде программы
    // + класс-справочники моделей техники (classDictSql). Применяется
    // только на свежесозданной БД (см. initializeDatabase).
    const char* sql = R"BASESCHEMA(-- =====================================================================
--  ЭТАЛОН-СПРАВОЧНИК (этап 18). База данных создаётся непосредственно
--  в коде программы: живой источник - database/baseschema.cpp.
--  Этот SQL-файл в ресурсы не включается и программой не читается;
--  при изменении схемы править baseschema.cpp (и синхронно файл).
-- =====================================================================

-- =====================================================================
--  Начальные данные (seed) для SQLite. Идемпотентно (INSERT OR IGNORE).
-- =====================================================================

-- ---- Конфигурация приложения --------------------------------------
INSERT OR IGNORE INTO app_config(key,value) VALUES
    ('app_name','EquipmentAccounting'),
    ('org','Организация'),
    ('company_name','Организация'),
    ('db_version','1'),
    ('password_policy','min6');

-- ---- Типы техники --------------------------------------------------
INSERT OR IGNORE INTO equipment_types(id,name,icon_emoji,category,sort_order) VALUES
    ('00000000-0000-0000-0000-000000000001','АРМ (Рабочая станция)','💻','pc',10),
    ('00000000-0000-0000-0000-000000000002','Сервер','🖥️','server',20),
    ('00000000-0000-0000-0000-000000000003','Ноутбук','💻','pc',30),
    ('00000000-0000-0000-0000-000000000004','Принтер','🖨️','printer',40),
    ('00000000-0000-0000-0000-000000000005','МФУ','📠','printer',50),
    ('00000000-0000-0000-0000-000000000006','Копир','🖨️','printer',60),
    ('00000000-0000-0000-0000-000000000007','Сканер','📷','scaner',70),
    ('00000000-0000-0000-0000-000000000008','Монитор','🖥️','monitor',80),
    ('00000000-0000-0000-0000-000000000009','Коммутатор','🌐','network',90),
    ('00000000-0000-0000-0000-00000000000a','Маршрутизатор','🌐','network',100),
    ('00000000-0000-0000-0000-00000000000b','ИБП','🔋','ups',110),
    ('00000000-0000-0000-0000-00000000000c','Телефон','☎️','peripheral',120),
    ('00000000-0000-0000-0000-00000000000d','Факс','📠','peripheral',130),
    ('00000000-0000-0000-0000-00000000000e','Клавиатура','⌨️','peripheral',140),
    ('00000000-0000-0000-0000-00000000000f','Мышь','🖱️','peripheral',150),
    ('00000000-0000-0000-0000-000000000010','Прочее оборудование','📦','other',999);

-- ---- Производители -------------------------------------------------
INSERT OR IGNORE INTO manufacturers(id,name,country,website) VALUES
    ('10000000-0000-0000-0000-000000000001','Intel','США','www.intel.com'),
    ('10000000-0000-0000-0000-000000000002','AMD','США','www.amd.com'),
    ('10000000-0000-0000-0000-000000000003','NVIDIA','США','www.nvidia.com'),
    ('10000000-0000-0000-0000-000000000004','HP','США','www.hp.com'),
    ('10000000-0000-0000-0000-000000000005','Dell','США','www.dell.com'),
    ('10000000-0000-0000-0000-000000000006','Lenovo','Китай','www.lenovo.com'),
    ('10000000-0000-0000-0000-000000000007','ASUS','Тайвань','www.asus.com'),
    ('10000000-0000-0000-0000-000000000008','Acer','Тайвань','www.acer.com'),
    ('10000000-0000-0000-0000-000000000009','Canon','Япония','www.canon.com'),
    ('10000000-0000-0000-0000-00000000000a','Epson','Япония','www.epson.com'),
    ('10000000-0000-0000-0000-00000000000b','Kyocera','Япония','www.kyocera.com'),
    ('10000000-0000-0000-0000-00000000000c','Samsung','Корея','www.samsung.com'),
    ('10000000-0000-0000-0000-00000000000d','Xerox','США','www.xerox.com'),
    ('10000000-0000-0000-0000-00000000000e','Brother','Япония','www.brother.com'),
    ('10000000-0000-0000-0000-00000000000f','APC','США','www.apc.com'),
    ('10000000-0000-0000-0000-000000000010','Eaton','Ирландия','www.eaton.com'),
    ('10000000-0000-0000-0000-000000000011','Cisco','США','www.cisco.com'),
    ('10000000-0000-0000-0000-000000000012','D-Link','Тайвань','www.dlink.com'),
    ('10000000-0000-0000-0000-000000000013','TP-Link','Китай','www.tp-link.com'),
    ('10000000-0000-0000-0000-000000000014','MikroTik','Латвия','www.mikrotik.com'),
    ('10000000-0000-0000-0000-000000000015','Kingston','США','www.kingston.com'),
    ('10000000-0000-0000-0000-000000000016','Seagate','США','www.seagate.com'),
    ('10000000-0000-0000-0000-000000000017','Western Digital','США','www.wdc.com'),
    ('10000000-0000-0000-0000-000000000018','Gigabyte','Тайвань','www.gigabyte.com'),
    ('10000000-0000-0000-0000-000000000019','MSI','Тайвань','www.msi.com'),
    ('10000000-0000-0000-0000-00000000001a','NoName','','');

-- ---- Модели компонентов (каталог) ---------------------------------
INSERT OR IGNORE INTO component_models(id,component_type,name,manufacturer_id,spec1,spec2,num1) VALUES
    ('20000000-0000-0000-0000-000000000001','cpu','Core i5-12400','10000000-0000-0000-0000-000000000001','LGA1700','6C/12T',2500),
    ('20000000-0000-0000-0000-000000000002','cpu','Core i7-12700K','10000000-0000-0000-0000-000000000001','LGA1700','12C/20T',3600),
    ('20000000-0000-0000-0000-000000000003','cpu','Ryzen 5 5600X','10000000-0000-0000-0000-000000000002','AM4','6C/12T',3700),
    ('20000000-0000-0000-0000-000000000004','motherboard','B660M DS3H','10000000-0000-0000-0000-000000000018','LGA1700','B660',0),
    ('20000000-0000-0000-0000-000000000005','ram','DDR4-3200 16GB','10000000-0000-0000-0000-000000000015','DDR4','3200',16),
    ('20000000-0000-0000-0000-000000000006','storage','ST1000DM010','10000000-0000-0000-0000-000000000016','SATA','HDD',1000),
    ('20000000-0000-0000-0000-000000000007','storage','WD Blue SN570 500GB','10000000-0000-0000-0000-000000000017','NVMe','SSD',500),
    ('20000000-0000-0000-0000-000000000008','gpu','GeForce GT 1030','10000000-0000-0000-0000-000000000003','GDDR5','PCIe',2048),
    ('20000000-0000-0000-0000-000000000009','monitor','Dell P2419H','10000000-0000-0000-0000-000000000005','1920x1080','IPS',24),
    ('20000000-0000-0000-0000-00000000000a','printer','LaserJet Pro M404dn','10000000-0000-0000-0000-000000000004','Лазерный','A4',0),
    ('20000000-0000-0000-0000-00000000000b','mfu','i-SENSYS MF643Cdw','10000000-0000-0000-0000-000000000009','Лазерный','A4',0),
    ('20000000-0000-0000-0000-00000000000c','network_device','Catalyst 3750','10000000-0000-0000-0000-000000000011','Коммутатор','48 портов',48),
    ('20000000-0000-0000-0000-00000000000d','ups','Smart-UPS 3000','10000000-0000-0000-0000-00000000000f','Online','3000VA',3000),
    ('20000000-0000-0000-0000-00000000000e','cartridge','HP 79A','10000000-0000-0000-0000-000000000004','Лазерный','Чёрный',3000),
    ('20000000-0000-0000-0000-00000000000f','network','Realtek RTL8168','10000000-0000-0000-0000-00000000001a','Ethernet','1000',1000),
    ('20000000-0000-0000-0000-000000000010','optical','DVD-RW GH24','10000000-0000-0000-0000-00000000001a','DVD-RW','SATA',24),
    ('20000000-0000-0000-0000-000000000011','psu','БП 500W','10000000-0000-0000-0000-00000000001a','ATX','500W',500),
    ('20000000-0000-0000-0000-000000000012','case','ATX Mid Tower','10000000-0000-0000-0000-00000000001a','ATX','',0),
    ('20000000-0000-0000-0000-000000000013','keyboard','Enhanced 101','10000000-0000-0000-0000-00000000001a','USB','',0),
    ('20000000-0000-0000-0000-000000000014','mouse','Optical Mouse','10000000-0000-0000-0000-00000000001a','USB','',0);

-- ---- Базовые записи универсальных справочников --------------------
-- Обратная связь: сид выполняется ПОСЛЕ миграций - на свежей базе
-- миграция 3 уже занесла часть этих имён (другие id), и
-- INSERT OR IGNORE (только по id) дублировал записи.
-- Гвард по (dict_type, name COLLATE NOCASE), алиасные пары
-- (tip_po↔software_type, tip_to↔maintenance_type) - одна сущность.
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000001', 'os', 'Windows 10 Pro', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('os') AND name = 'Windows 10 Pro' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000002', 'os', 'Windows 11 Pro', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('os') AND name = 'Windows 11 Pro' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000003', 'os', 'Astra Linux SE', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('os') AND name = 'Astra Linux SE' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000004', 'os', 'Debian GNU/Linux', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('os') AND name = 'Debian GNU/Linux' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000005', 'tip_po', 'Офисный пакет', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip_po','software_type') AND name = 'Офисный пакет' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000006', 'tip_po', 'Антивирус', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip_po','software_type') AND name = 'Антивирус' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000007', 'uroven', 'Низкий', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('uroven') AND name = 'Низкий' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000008', 'uroven', 'Средний', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('uroven') AND name = 'Средний' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000009', 'uroven', 'Высокий', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('uroven') AND name = 'Высокий' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000000a', 'uroven', 'Критический', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('uroven') AND name = 'Критический' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000000b', 'tip', 'Системный блок', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip') AND name = 'Системный блок' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000000c', 'tip', 'Ноутбук', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip') AND name = 'Ноутбук' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000000d', 'tip', 'Сервер', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip') AND name = 'Сервер' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000000e', 'tip_to', 'Регламентное ТО', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip_to','maintenance_type') AND name = 'Регламентное ТО' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000000f', 'tip_to', 'Чистка от пыли', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip_to','maintenance_type') AND name = 'Чистка от пыли' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000010', 'tip_to', 'Замена комплектующих', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('tip_to','maintenance_type') AND name = 'Замена комплектующих' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000011', 'cable', 'UTP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable') AND name = 'UTP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000012', 'cable', 'FTP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable') AND name = 'FTP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000013', 'cable', 'STP', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable') AND name = 'STP' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000014', 'cable', 'оптика', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable') AND name = 'оптика' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000015', 'cable', 'витая пара', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable') AND name = 'витая пара' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000016', 'cable', 'телефонный', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable') AND name = 'телефонный' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000017', 'cable_category', 'Cat3', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_category') AND name = 'Cat3' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000018', 'cable_category', 'Cat5e', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_category') AND name = 'Cat5e' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-000000000019', 'cable_category', 'Cat6', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_category') AND name = 'Cat6' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000001a', 'cable_category', 'Cat6a', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_category') AND name = 'Cat6a' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000001b', 'cable_category', 'оптика', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_category') AND name = 'оптика' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000001c', 'cable_panel', 'патч-панель', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_panel') AND name = 'патч-панель' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000001d', 'cable_panel', 'кросс', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_panel') AND name = 'кросс' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000001e', 'cable_panel', 'розетка', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_panel') AND name = 'розетка' COLLATE NOCASE);
INSERT INTO dictionaries(id, dict_type, name, is_archived) SELECT '30000000-0000-0000-0000-00000000001f', 'cable_panel', 'магистраль', 0 WHERE NOT EXISTS (SELECT 1 FROM dictionaries WHERE dict_type IN ('cable_panel') AND name = 'магистраль' COLLATE NOCASE);

-- ---- Демонстрационные локации и ответственные ---------------------
INSERT OR IGNORE INTO locations(id,parent_id,name,type,address) VALUES
    ('40000000-0000-0000-0000-000000000001',NULL,'Главный офис','building','ул. Ленина, 1'),
    ('40000000-0000-0000-0000-000000000002','40000000-0000-0000-0000-000000000001','Отдел ИТ','department',NULL),
    ('40000000-0000-0000-0000-000000000003','40000000-0000-0000-0000-000000000001','2-й этаж','floor',NULL),
    ('40000000-0000-0000-0000-000000000004','40000000-0000-0000-0000-000000000003','Кабинет 201','room',NULL),
    ('40000000-0000-0000-0000-000000000005','40000000-0000-0000-0000-000000000003','Серверная','room',NULL);

INSERT OR IGNORE INTO responsible_persons(id,name,phone,department,position) VALUES
    ('50000000-0000-0000-0000-000000000001','Иванов Иван Иванович','+7 (123) 456-78-90','Отдел ИТ','Системный администратор'),
    ('50000000-0000-0000-0000-000000000002','Петров Пётр Петрович','+7 (123) 456-78-91','Администрация','Начальник отдела');

INSERT OR IGNORE INTO suppliers(id,name,contact_person,phone,email,address) VALUES
    ('60000000-0000-0000-0000-000000000001','ООО "ТехноПоставка"','Сидоров Сидор Сидорович','+7 (123) 456-78-92','info@techno.ru','г. Москва, ул. Техническая, д. 1'),
    ('60000000-0000-0000-0000-000000000002','АО "Компьютерный мир"','Смирнов Алексей Алексеевич','+7 (123) 456-78-93','sales@compworld.ru','г. Москва, ул. Цифровая, д. 42');
)BASESCHEMA";
    return QByteArray(sql) + classDictSql();   // strlen по ' ' (sql - const char*)
}

QByteArray compatViewsSql()
{
    // Этап 18: содержимое database/bko_compat_views.sql (эталон) в коде программы.
    // Используется initializeDatabase() и миграцией 8 (refreshCompatViews).
    const char* sql = R"BASESCHEMA(-- =====================================================================
--  ЭТАЛОН-СПРАВОЧНИК (этап 18). База данных создаётся непосредственно
--  в коде программы: живой источник - database/baseschema.cpp.
--  Этот SQL-файл в ресурсы не включается и программой не читается;
--  при изменении схемы править baseschema.cpp (и синхронно файл).
-- =====================================================================

-- =====================================================================
--  Совместимые представления legacy-схемы BKO.
--  Назначение: дать возможность читать данные новыми отчётами/скриптами
--  под привычными именами (KOMPY, SPR_*) без дублирования данных.
--  Все представления доступны только для чтения.
-- =====================================================================

-- ---- Ядро: учёт оргтехники (KOMPY) --------------------------------
-- ID - legacy-числовой (через legacy_id_map), UUID - новая схема.
CREATE VIEW IF NOT EXISTS KOMPY AS
SELECT
    CAST(lm.legacy_id AS INTEGER)          AS ID,
    e.id                                   AS UUID,
    e.network_name                         AS NET_NAME,
    e.alias                                AS PSEVDONIM,
    ld.name                                AS MESTO,
    lr.name                                AS kabn,
    e.purpose                              AS TIP_COMPA,
    COALESCE(lb.name, '')                  AS FILIAL,
    e.inventory_number                     AS INV_NO_SYSTEM,
    e.serial_number                        AS Ser_N_SIS,
    e.part_number                          AS Part_N_SIS,
    e.nomenclature_number                  AS NomNom,
    e.seal_number                          AS Nplomb,
    e.seal_date                            AS dtPlomb,
    e.os                                   AS OS,
    e.antivirus                            AS ANTIVIRUS,
    p.name                                 AS OTvetstvennyj,
    mr.name                                AS MOL,
    e.system_manufacturer                  AS SYS_PR,
    e.system_model                         AS PATH,
    e.legacy_type_tag                      AS TipTehn,
    e.category                             AS category,
    e.telephone                            AS TELEPHONE,
    e.request_ref                          AS Zaiavk,
    e.invoice_number                       AS SFAktNo,
    e.invoice_date                         AS dataSF,
    e.price                                AS CenaRub,
    e.book_value                           AS StoimRub,
    e.arrival_date                         AS DataVVoda,
    e.write_off_date                       AS data_sp,
    e.off_balance_date                     AS date_nb,
    e.barcode                              AS BARKODE,
    e.ip_address                           AS NET_IP_1,
    e.mac_address                          AS NET_MAC_1,
    (SELECT CAST(lm2.legacy_id AS INTEGER) FROM legacy_id_map lm2
      WHERE lm2.entity='kompy' AND lm2.new_id=e.parent_equipment_id) AS PCL,
    e.snmp_community                       AS SNMP_COMMUNITY,
    e.snmp_enabled                         AS SNMP,
    e.is_written_off                       AS Spisan,
    e.is_off_balance                       AS Balans,
    e.is_not_working                       AS notwork,
    e.warranty_scope                       AS Garantia_Sist,
    CASE WHEN e.nds_rate = 20 THEN 1 ELSE 0 END AS Dvadcat,
    CASE WHEN e.nds_rate = 18 THEN 1 ELSE 0 END AS Vosemn,
    CASE WHEN e.nds_rate = 10 THEN 1 ELSE 0 END AS Desiat,
    CASE WHEN e.nds_rate = 0  THEN 1 ELSE 0 END AS BNDS,
    e.status                               AS status,
    e.notes                                AS ZAMETKI,
    e.created_at                           AS "date",
    e.updated_at                           AS D_T
FROM equipment e
LEFT JOIN legacy_id_map lm          ON lm.entity='kompy' AND lm.new_id=e.id
LEFT JOIN locations lr              ON e.location_id = lr.id
LEFT JOIN locations ld              ON lr.parent_id = ld.id
LEFT JOIN locations lb              ON ld.parent_id = lb.id
LEFT JOIN responsible_persons p     ON e.responsible_id = p.id
LEFT JOIN responsible_persons mr    ON e.mat_responsible_id = mr.id;

-- ---- Справочник производителей (SPR_PROIZV) -----------------------
CREATE VIEW IF NOT EXISTS SPR_PROIZV AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       NULL AS A, country AS B, website AS C
FROM manufacturers;

-- ---- МОЛ / ответственные (SPR_OTV, SPR_USER) ----------------------
CREATE VIEW IF NOT EXISTS SPR_OTV AS
SELECT id AS ID, name AS Name, phone AS Phone, notes AS Prim,
       position AS A, department AS B, email AS C
FROM responsible_persons;

CREATE VIEW IF NOT EXISTS SPR_USER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       position AS A, department AS B, email AS C
FROM responsible_persons;

-- ---- Кабинеты (SPR_KAB) -------------------------------------------
CREATE VIEW IF NOT EXISTS SPR_KAB AS
SELECT id AS ID, name AS Name, NULL AS N_F, NULL AS N_M, 0 AS Proizv,
       notes AS Prim, address AS A, phone AS B, NULL AS C, is_archived AS ARHIV
FROM locations WHERE type = 'room';

-- ---- Подразделения / филиалы (SPR_FILIAL, SPR_OTD_FILIAL) ---------
CREATE VIEW IF NOT EXISTS SPR_FILIAL AS
SELECT id AS ID, name AS FILIAL, 0 AS Proizv, notes AS Prim,
       address AS A, phone AS B, NULL AS C, is_archived AS ARHIV
FROM locations WHERE type = 'department';

CREATE VIEW IF NOT EXISTS SPR_OTD_FILIAL AS
SELECT id AS ID, name AS FILIAL, 0 AS Proizv, notes AS Prim,
       address AS A, phone AS B, NULL AS C, is_archived AS ARHIV
FROM locations WHERE type = 'department';

-- ---- Универсальные справочники ------------------------------------
CREATE VIEW IF NOT EXISTS SPR_TIP AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'tip';

CREATE VIEW IF NOT EXISTS SPR_OS AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'os';

CREATE VIEW IF NOT EXISTS SPR_PO AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'po';

CREATE VIEW IF NOT EXISTS SPR_TIP_PO AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'tip_po';

CREATE VIEW IF NOT EXISTS SPR_Master AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'master';

CREATE VIEW IF NOT EXISTS SPR_Uroven AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'uroven';

CREATE VIEW IF NOT EXISTS SPR_MESTO AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'mesto';

CREATE VIEW IF NOT EXISTS SPR_POSTAV AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'postav';

CREATE VIEW IF NOT EXISTS SPR_LIC AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'lic';

CREATE VIEW IF NOT EXISTS SPR_OTHER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'other';

-- ---- Модели компонентов по категориям ------------------------------
CREATE VIEW IF NOT EXISTS SPR_CPU AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='cpu';

CREATE VIEW IF NOT EXISTS SPR_MB AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='motherboard';

CREATE VIEW IF NOT EXISTS SPR_RAM AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='ram';

CREATE VIEW IF NOT EXISTS SPR_HDD AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='storage';

CREATE VIEW IF NOT EXISTS SPR_SVGA AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='gpu';

CREATE VIEW IF NOT EXISTS SPR_MONITOR AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='monitor';

CREATE VIEW IF NOT EXISTS SPR_PRINTER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='printer';

CREATE VIEW IF NOT EXISTS SPR_MFU AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='mfu';

CREATE VIEW IF NOT EXISTS SPR_SCANER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='scanner';

CREATE VIEW IF NOT EXISTS SPR_NET AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='network';

CREATE VIEW IF NOT EXISTS SPR_NET_DEV AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='network_device';

CREATE VIEW IF NOT EXISTS SPR_IBP AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='ups';

CREATE VIEW IF NOT EXISTS SPR_OPTICAL AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='optical';

CREATE VIEW IF NOT EXISTS SPR_CASE AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='case';

CREATE VIEW IF NOT EXISTS SPR_BP AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='psu';

CREATE VIEW IF NOT EXISTS SPR_KEYBOARD AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='keyboard';

CREATE VIEW IF NOT EXISTS SPR_MOUSE AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='mouse';

CREATE VIEW IF NOT EXISTS SPR_SOUND AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='sound';

CREATE VIEW IF NOT EXISTS SPR_CART AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='cartridge';

-- ---- Журнал перемещений (dvig) -------------------------------------
CREATE VIEW IF NOT EXISTS dvig AS
SELECT m.id AS ID, m.equipment_id AS ID_COMP,
       fl.name AS oldMesto, tl.name AS NewMesto,
       m.reason AS Prich, m.date AS data, m.created_at AS "time",
       m.user_login AS UserName
FROM movements m
LEFT JOIN locations fl ON m.from_location_id = fl.id
LEFT JOIN locations tl ON m.to_location_id = tl.id;

-- ---- Ремонты (Remont) ---------------------------------------------
CREATE VIEW IF NOT EXISTS Remont AS
SELECT r.id AS Id, r.request_date AS "Date", r.equipment_id AS Id_Comp,
       r.description AS Remont, r.level AS Uroven, r.master AS Master,
       r.number AS NomerRemKomp, r.status AS status, r.reason AS istochnik,
       r.phone AS phone, r.deadline AS srok, r.close_date AS stopdate,
       r.cost AS Summ, r.is_closed AS zakryt, r.answer AS MeMo
FROM repairs r;


-- ---- Кабельный журнал (TBL_NET_MAG) -------------------------------
CREATE VIEW IF NOT EXISTS TBL_NET_MAG AS
SELECT id AS id, line_id AS id_line, cable_type AS tip_cab,
       cable_length AS dlin_cab, panel_type AS tip_cab_line,
       0 AS svt, port AS net_port_svt, phone AS phone,
       equipment_note AS svt_memo, 0 AS commutator,
       commutator_port AS net_port_commutator, commutator_note AS commutator_memo,
       pref AS pref, sks_id AS sid
FROM cable_journal;

-- =====================================================================
--  Этап 9А: представления дозаполненных legacy-таблиц BKO.
--  Стиль: PK-идентификаторы (Id/ID) - legacy-числовые через legacy_id_map;
--  ссылки на технику/локации - UUID натива (прецедент dvig/Remont, к ним
--  же прилагается UUID-колонка исходной строки); колонки legacy без
--  нативной аналогии выдаются как NULL с комментарием 'не маппится в натив'.
-- =====================================================================

-- ---- Пользователи компьютеров (USER_COMP, equipment_users) ---------
-- Пароль переносятся 'как есть' - XOR-строка legacy (ключ '1234567890').
CREATE VIEW IF NOT EXISTS USER_COMP AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS ID,
    eu.id                          AS UUID,
    eu.equipment_id                AS ID_COMP,
    eu.login                       AS USERNAME,
    eu.password_hash               AS PASSWORD,
    eu.email                       AS EMAIL,
    eu.email_password              AS EPASS,
    eu.name                        AS FIO,
    eu.icq                         AS icq,
    eu.jabber                      AS jabber,
    eu.pdc                         AS PDC,
    eu.memo                        AS MEMO,
    NULL                           AS UMEMO        -- не маппится в натив (spec §15; единый MEMO)
FROM equipment_users eu
LEFT JOIN legacy_id_map lm ON lm.entity = 'USER_COMP' AND lm.new_id = eu.id;

-- ---- Заметки по технике (Zametki, notes) ---------------------------
CREATE VIEW IF NOT EXISTS Zametki AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS Id,
    n.id                           AS UUID,
    n.equipment_id                 AS Id_Comp,
    n."date"                       AS D_T,
    n.text                         AS Zametki,
    n.author                       AS Master,
    n.number                       AS NomerZamKomp,
    n.comp_name                    AS Comp_Name,
    n.place_text                   AS Mesto_Compa
FROM notes n
LEFT JOIN legacy_id_map lm ON lm.entity = 'Zametki' AND lm.new_id = n.id
WHERE n.equipment_id IS NOT NULL;

-- ---- Заметки по объекту (ZAM_OTD, notes без техники) ---------------
CREATE VIEW IF NOT EXISTS ZAM_OTD AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS ID,
    n.id                           AS UUID,
    n.location_id                  AS ID_OTD,
    n."date"                       AS D_T,
    n.text                         AS ZAMETKA,
    n.author                       AS Master,
    n.number                       AS NomerZamOtd,
    NULL                           AS ID_ZAM,      -- не маппится в натив
    n.level                        AS uroven,
    n.vip                          AS vip
FROM notes n
LEFT JOIN legacy_id_map lm ON lm.entity = 'ZAM_OTD' AND lm.new_id = n.id
WHERE n.equipment_id IS NULL;

-- ---- Гарантия системного блока (Garantia_sis, guarantees) ----------
-- Legacy-даты хранились тремя колонками день/месяц/год; в нативе это ISO.
-- Части вычисляются substr-ом из start_date/end_date.
CREATE VIEW IF NOT EXISTS Garantia_sis AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS Id,
    g.id                           AS UUID,
    g.equipment_id                 AS Id_Comp,
    s.name                         AS Postav,
    CAST(substr(g.start_date,9,2) AS INTEGER) AS den,
    CAST(substr(g.start_date,6,2) AS INTEGER) AS mesiac,
    substr(g.start_date,1,4)                  AS god,
    CAST(substr(g.end_date,9,2)  AS INTEGER)  AS day_o,
    CAST(substr(g.end_date,6,2)  AS INTEGER)  AS month_o,
    substr(g.end_date,1,4)                    AS Year_o,
    g.start_date                   AS start_date_iso,
    g.end_date                     AS end_date_iso
FROM guarantees g
LEFT JOIN legacy_id_map lm ON lm.entity = 'Garantia_sis' AND lm.new_id = g.id
LEFT JOIN suppliers s ON g.supplier_id = s.id
WHERE g.component_id IS NULL;

-- ---- Гарантия по комплектующим (garant_comp, guarantees) -----------
-- Этап 10Б импортирует garant_comp в guarantees (строка на каждую
-- компоненту слота: component_id NOT NULL, entity='guarantee_block',
-- guarantees.legacy_id = "<garant_comp.Id>#<слот>"). Строки группируются
-- по Id_Comp, даты блоков - CASE по component_type; <X>_POST - имя
-- поставщика из suppliers (числовой legacy Postav, не найденный в
-- справочнике, хранится в notes и здесь даёт NULL).
CREATE VIEW IF NOT EXISTS garant_comp AS
SELECT
    CAST(MIN(g.legacy_id) AS INTEGER) AS Id,        -- строка garant_comp
    g.equipment_id                 AS Id_Comp,
    CAST(substr(MAX(CASE WHEN g.component_type='cpu'         THEN g.start_date END),9,2) AS INTEGER) AS CPU_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='cpu'         THEN g.start_date END),6,2) AS INTEGER) AS CPU_MP,
    substr(MAX(CASE WHEN g.component_type='cpu'              THEN g.start_date END),1,4)             AS CPU_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='cpu'         THEN g.end_date   END),9,2) AS INTEGER) AS CPU_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='cpu'         THEN g.end_date   END),6,2) AS INTEGER) AS CPU_MPo,
    substr(MAX(CASE WHEN g.component_type='cpu'              THEN g.end_date   END),1,4)             AS CPU_GPo,
    MAX(CASE WHEN g.component_type='cpu' THEN s.name END) AS CPU_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='motherboard' THEN g.start_date END),9,2) AS INTEGER) AS MB_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='motherboard' THEN g.start_date END),6,2) AS INTEGER) AS MB_MP,
    substr(MAX(CASE WHEN g.component_type='motherboard'      THEN g.start_date END),1,4)             AS MB_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='motherboard' THEN g.end_date   END),9,2) AS INTEGER) AS MB_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='motherboard' THEN g.end_date   END),6,2) AS INTEGER) AS MB_MPo,
    substr(MAX(CASE WHEN g.component_type='motherboard'      THEN g.end_date   END),1,4)             AS MB_GPo,
    MAX(CASE WHEN g.component_type='motherboard' THEN s.name END) AS MB_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='ram'         THEN g.start_date END),9,2) AS INTEGER) AS RAM_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='ram'         THEN g.start_date END),6,2) AS INTEGER) AS RAM_MP,
    substr(MAX(CASE WHEN g.component_type='ram'              THEN g.start_date END),1,4)             AS RAM_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='ram'         THEN g.end_date   END),9,2) AS INTEGER) AS RAM_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='ram'         THEN g.end_date   END),6,2) AS INTEGER) AS RAM_MPo,
    substr(MAX(CASE WHEN g.component_type='ram'              THEN g.end_date   END),1,4)             AS RAM_GPo,
    MAX(CASE WHEN g.component_type='ram' THEN s.name END) AS RAM_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='storage'     THEN g.start_date END),9,2) AS INTEGER) AS HDD_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='storage'     THEN g.start_date END),6,2) AS INTEGER) AS HDD_MP,
    substr(MAX(CASE WHEN g.component_type='storage'          THEN g.start_date END),1,4)             AS HDD_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='storage'     THEN g.end_date   END),9,2) AS INTEGER) AS HDD_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='storage'     THEN g.end_date   END),6,2) AS INTEGER) AS HDD_MPo,
    substr(MAX(CASE WHEN g.component_type='storage'          THEN g.end_date   END),1,4)             AS HDD_GPo,
    MAX(CASE WHEN g.component_type='storage' THEN s.name END) AS HDD_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='gpu'         THEN g.start_date END),9,2) AS INTEGER) AS SVGA_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='gpu'         THEN g.start_date END),6,2) AS INTEGER) AS SVGA_MP,
    substr(MAX(CASE WHEN g.component_type='gpu'              THEN g.start_date END),1,4)             AS SVGA_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='gpu'         THEN g.end_date   END),9,2) AS INTEGER) AS SVGA_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='gpu'         THEN g.end_date   END),6,2) AS INTEGER) AS SVGA_MPo,
    substr(MAX(CASE WHEN g.component_type='gpu'              THEN g.end_date   END),1,4)             AS SVGA_GPo,
    MAX(CASE WHEN g.component_type='gpu' THEN s.name END) AS SVGA_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='sound'       THEN g.start_date END),9,2) AS INTEGER) AS SOUND_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='sound'       THEN g.start_date END),6,2) AS INTEGER) AS SOUND_MP,
    substr(MAX(CASE WHEN g.component_type='sound'            THEN g.start_date END),1,4)             AS SOUND_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='sound'       THEN g.end_date   END),9,2) AS INTEGER) AS SOUND_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='sound'       THEN g.end_date   END),6,2) AS INTEGER) AS SOUND_MPo,
    substr(MAX(CASE WHEN g.component_type='sound'            THEN g.end_date   END),1,4)             AS SOUND_GPo,
    MAX(CASE WHEN g.component_type='sound' THEN s.name END) AS SOUND_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='optical'     THEN g.start_date END),9,2) AS INTEGER) AS CDROM_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='optical'     THEN g.start_date END),6,2) AS INTEGER) AS CDROM_MP,
    substr(MAX(CASE WHEN g.component_type='optical'          THEN g.start_date END),1,4)             AS CDROM_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='optical'     THEN g.end_date   END),9,2) AS INTEGER) AS CDROM_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='optical'     THEN g.end_date   END),6,2) AS INTEGER) AS CDROM_MPo,
    substr(MAX(CASE WHEN g.component_type='optical'          THEN g.end_date   END),1,4)             AS CDROM_GPo,
    MAX(CASE WHEN g.component_type='optical' THEN s.name END) AS CDROM_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='network'     THEN g.start_date END),9,2) AS INTEGER) AS NET_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='network'     THEN g.start_date END),6,2) AS INTEGER) AS NET_MP,
    substr(MAX(CASE WHEN g.component_type='network'          THEN g.start_date END),1,4)             AS NET_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='network'     THEN g.end_date   END),9,2) AS INTEGER) AS NET_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='network'     THEN g.end_date   END),6,2) AS INTEGER) AS NET_MPo,
    substr(MAX(CASE WHEN g.component_type='network'          THEN g.end_date   END),1,4)             AS NET_GPo,
    MAX(CASE WHEN g.component_type='network' THEN s.name END) AS NET_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='modem'       THEN g.start_date END),9,2) AS INTEGER) AS MODEM_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='modem'       THEN g.start_date END),6,2) AS INTEGER) AS MODEM_MP,
    substr(MAX(CASE WHEN g.component_type='modem'            THEN g.start_date END),1,4)             AS MODEM_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='modem'       THEN g.end_date   END),9,2) AS INTEGER) AS MODEM_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='modem'       THEN g.end_date   END),6,2) AS INTEGER) AS MODEM_MPo,
    substr(MAX(CASE WHEN g.component_type='modem'            THEN g.end_date   END),1,4)             AS MODEM_GPo,
    MAX(CASE WHEN g.component_type='modem' THEN s.name END) AS MODEM_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='monitor'     THEN g.start_date END),9,2) AS INTEGER) AS MONITOR_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='monitor'     THEN g.start_date END),6,2) AS INTEGER) AS MONITOR_MP,
    substr(MAX(CASE WHEN g.component_type='monitor'          THEN g.start_date END),1,4)             AS MONITOR_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='monitor'     THEN g.end_date   END),9,2) AS INTEGER) AS MONITOR_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='monitor'     THEN g.end_date   END),6,2) AS INTEGER) AS MONITOR_MPo,
    substr(MAX(CASE WHEN g.component_type='monitor'          THEN g.end_date   END),1,4)             AS MONITOR_GPo,
    MAX(CASE WHEN g.component_type='monitor' THEN s.name END) AS MONITOR_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='scanner'     THEN g.start_date END),9,2) AS INTEGER) AS SCANER_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='scanner'     THEN g.start_date END),6,2) AS INTEGER) AS SCANER_MP,
    substr(MAX(CASE WHEN g.component_type='scanner'          THEN g.start_date END),1,4)             AS SCANER_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='scanner'     THEN g.end_date   END),9,2) AS INTEGER) AS SCANER_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='scanner'     THEN g.end_date   END),6,2) AS INTEGER) AS SCANER_MPo,
    substr(MAX(CASE WHEN g.component_type='scanner'          THEN g.end_date   END),1,4)             AS SCANER_GPo,
    MAX(CASE WHEN g.component_type='scanner' THEN s.name END) AS SCANER_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='other'       THEN g.start_date END),9,2) AS INTEGER) AS AS_DP,   -- 'AS' ≈ прочее
    CAST(substr(MAX(CASE WHEN g.component_type='other'       THEN g.start_date END),6,2) AS INTEGER) AS AS_MP,
    substr(MAX(CASE WHEN g.component_type='other'            THEN g.start_date END),1,4)             AS AS_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='other'       THEN g.end_date   END),9,2) AS INTEGER) AS AS_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='other'       THEN g.end_date   END),6,2) AS INTEGER) AS AS_MPo,
    substr(MAX(CASE WHEN g.component_type='other'            THEN g.end_date   END),1,4)             AS AS_GPo,
    MAX(CASE WHEN g.component_type='other' THEN s.name END) AS AS_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='keyboard'    THEN g.start_date END),9,2) AS INTEGER) AS KEYBOARD_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='keyboard'    THEN g.start_date END),6,2) AS INTEGER) AS KEYBOARD_MP,
    substr(MAX(CASE WHEN g.component_type='keyboard'         THEN g.start_date END),1,4)             AS KEYBOARD_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='keyboard'    THEN g.end_date   END),9,2) AS INTEGER) AS KEYBOARD_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='keyboard'    THEN g.end_date   END),6,2) AS INTEGER) AS KEYBOARD_MPo,
    substr(MAX(CASE WHEN g.component_type='keyboard'         THEN g.end_date   END),1,4)             AS KEYBOARD_GPo,
    MAX(CASE WHEN g.component_type='keyboard' THEN s.name END) AS KEYBOARD_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='mouse'       THEN g.start_date END),9,2) AS INTEGER) AS MOUSE_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='mouse'       THEN g.start_date END),6,2) AS INTEGER) AS MOUSE_MP,
    substr(MAX(CASE WHEN g.component_type='mouse'            THEN g.start_date END),1,4)             AS MOUSE_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='mouse'       THEN g.end_date   END),9,2) AS INTEGER) AS MOUSE_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='mouse'       THEN g.end_date   END),6,2) AS INTEGER) AS MOUSE_MPo,
    substr(MAX(CASE WHEN g.component_type='mouse'            THEN g.end_date   END),1,4)             AS MOUSE_GPo,
    MAX(CASE WHEN g.component_type='mouse' THEN s.name END) AS MOUSE_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='ups'         THEN g.start_date END),9,2) AS INTEGER) AS IBP_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='ups'         THEN g.start_date END),6,2) AS INTEGER) AS IBP_MP,
    substr(MAX(CASE WHEN g.component_type='ups'              THEN g.start_date END),1,4)             AS IBP_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='ups'         THEN g.end_date   END),9,2) AS INTEGER) AS IBP_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='ups'         THEN g.end_date   END),6,2) AS INTEGER) AS IBP_MPo,
    substr(MAX(CASE WHEN g.component_type='ups'              THEN g.end_date   END),1,4)             AS IBP_GPo,
    MAX(CASE WHEN g.component_type='ups' THEN s.name END) AS IBP_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='filter'      THEN g.start_date END),9,2) AS INTEGER) AS FS_DP,    -- фильтр
    CAST(substr(MAX(CASE WHEN g.component_type='filter'      THEN g.start_date END),6,2) AS INTEGER) AS FS_MP,
    substr(MAX(CASE WHEN g.component_type='filter'           THEN g.start_date END),1,4)             AS FS_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='filter'      THEN g.end_date   END),9,2) AS INTEGER) AS FS_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='filter'      THEN g.end_date   END),6,2) AS INTEGER) AS FS_MPo,
    substr(MAX(CASE WHEN g.component_type='filter'           THEN g.end_date   END),1,4)             AS FS_GPo,
    MAX(CASE WHEN g.component_type='filter'      THEN s.name END) AS FS_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='usb'         THEN g.start_date END),9,2) AS INTEGER) AS USB_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='usb'         THEN g.start_date END),6,2) AS INTEGER) AS USB_MP,
    substr(MAX(CASE WHEN g.component_type='usb'              THEN g.start_date END),1,4)             AS USB_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='usb'         THEN g.end_date   END),9,2) AS INTEGER) AS USB_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='usb'         THEN g.end_date   END),6,2) AS INTEGER) AS USB_MPo,
    substr(MAX(CASE WHEN g.component_type='usb'              THEN g.end_date   END),1,4)             AS USB_GPo,
    MAX(CASE WHEN g.component_type='usb'         THEN s.name END) AS USB_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='pci'         THEN g.start_date END),9,2) AS INTEGER) AS PCI_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='pci'         THEN g.start_date END),6,2) AS INTEGER) AS PCI_MP,
    substr(MAX(CASE WHEN g.component_type='pci'              THEN g.start_date END),1,4)             AS PCI_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='pci'         THEN g.end_date   END),9,2) AS INTEGER) AS PCI_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='pci'         THEN g.end_date   END),6,2) AS INTEGER) AS PCI_MPo,
    substr(MAX(CASE WHEN g.component_type='pci'              THEN g.end_date   END),1,4)             AS PCI_GPo,
    MAX(CASE WHEN g.component_type='pci'         THEN s.name END) AS PCI_POST,
    CAST(substr(MAX(CASE WHEN g.component_type='floppy'      THEN g.start_date END),9,2) AS INTEGER) AS FDD_DP,
    CAST(substr(MAX(CASE WHEN g.component_type='floppy'      THEN g.start_date END),6,2) AS INTEGER) AS FDD_MP,
    substr(MAX(CASE WHEN g.component_type='floppy'           THEN g.start_date END),1,4)             AS FDD_GP,
    CAST(substr(MAX(CASE WHEN g.component_type='floppy'      THEN g.end_date   END),9,2) AS INTEGER) AS FDD_DPo,
    CAST(substr(MAX(CASE WHEN g.component_type='floppy'      THEN g.end_date   END),6,2) AS INTEGER) AS FDD_MPo,
    substr(MAX(CASE WHEN g.component_type='floppy'           THEN g.end_date   END),1,4)             AS FDD_GPo,
    MAX(CASE WHEN g.component_type='floppy'      THEN s.name END) AS FDD_POST
FROM guarantees g
LEFT JOIN suppliers s ON s.id = g.supplier_id
WHERE g.component_id IS NOT NULL AND g.equipment_id IS NOT NULL
GROUP BY g.equipment_id;

-- ---- Сетевые порты (net_port, network_ports) -----------------------
CREATE VIEW IF NOT EXISTS net_port AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS Id,
    np.id                          AS UUID,
    np.equipment_id                AS id_net,      -- UUID техники (см. KOMPY.UUID)
    np.port                        AS port,
    np.net_name                    AS net_n,
    np.mac                         AS mac,
    (SELECT CAST(lm2.legacy_id AS INTEGER) FROM legacy_id_map lm2
      WHERE lm2.entity = 'kompy' AND lm2.new_id = np.equipment_id) AS id_net_num
FROM network_ports np
LEFT JOIN legacy_id_map lm ON lm.entity = 'net_port' AND lm.new_id = np.id;

-- ---- Реакции по заявкам (remonty_plus, repair_events) --------------
CREATE VIEW IF NOT EXISTS remonty_plus AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS id,
    re.id                          AS UUID,
    re.repair_id                   AS id_rem,      -- UUID ремонта (Remont.Id)
    re.date                        AS data,
    re.author                      AS master,
    re.text                        AS otzyv
FROM repair_events re
LEFT JOIN legacy_id_map lm ON lm.entity = 'remonty_plus' AND lm.new_id = re.id;


-- ---- Планы ППР (TBL_PPR, maintenance_plan) -------------------------
CREATE VIEW IF NOT EXISTS TBL_PPR AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS id,
    mp.id                          AS UUID,
    mp.equipment_id                AS ID_COMP,
    mp.tip_cab                     AS TIP_CAB,
    mp.tip_to                      AS TIP_TO,
    mp.kvartal                     AS KVARTAL_TO,
    mp.year                        AS YEAR_TO
FROM maintenance_plan mp
LEFT JOIN legacy_id_map lm ON lm.entity = 'TBL_PPR' AND lm.new_id = mp.id;

-- ---- Паспорт/обследование помещения (SES_Pass, locations) ----------
-- Строка появляется для локаций, получивших данные из SES_Pass.
CREATE VIEW IF NOT EXISTS SES_Pass AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS Id,
    l.id                           AS UUID,
    l.id                           AS id_OF,
    l.area                         AS Ploshad,
    l.height                       AS visota,
    NULL                           AS Pl1Pk,   -- не маппится в натив (значение в notes)
    NULL                           AS ob1Pk,   -- не маппится в натив (значение в notes)
    NULL                           AS nalpom,  -- не маппится в натив (значение в notes)
    l.has_ventilation              AS vent,
    NULL                           AS teplo,   -- не маппится в натив (значение в notes)
    l.has_water_supply             AS voda,
    l.has_sewer                    AS kanal,
    l.finish_notes                 AS otdelka,
    l.furniture_notes              AS mebel
FROM locations l
JOIN legacy_id_map lm ON lm.entity = 'SES_Pass' AND lm.new_id = l.id;

-- ---- Доп. данные отделов (OTD_O, locations) ------------------------
CREATE VIEW IF NOT EXISTS OTD_O AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS ID,
    l.id                           AS UUID,
    l.id                           AS Id_OTD,
    l.phone                        AS Phone,
    p.name                         AS OTV,
    l.address                      AS ADRESS,
    l.notes                        AS Prim
FROM locations l
JOIN legacy_id_map lm ON lm.entity = 'OTD_O' AND lm.new_id = l.id
LEFT JOIN responsible_persons p ON l.responsible_id = p.id;


-- ---- Настройки (CONFIGURE) ----------------------------------------
CREATE VIEW IF NOT EXISTS CONFIGURE AS
SELECT 'BKO.NET' AS Name_Prog, 'SISADM' AS SISADM,
       COALESCE((SELECT value FROM app_config WHERE key='org'),'') AS ORG,
       'Yes' AS NR, NULL AS Nomer_Compa, 0 AS asc, '1.7' AS access, 1 AS id;

-- ---- Пользователи (T_User) ----------------------------------------
CREATE VIEW IF NOT EXISTS T_User AS
SELECT id AS ID, login AS "User", full_name AS Name, is_admin AS Levl
FROM users;

-- ---- Журнал действий (T_Log) --------------------------------------
CREATE VIEW IF NOT EXISTS T_Log AS
SELECT id AS ID, user_login AS "User", ts AS "Date", action AS Action, details AS Comment
FROM action_log;
)BASESCHEMA";
    return QByteArray(sql);   // strlen по ' ' (sql - const char*)
}

} // namespace base_schema
