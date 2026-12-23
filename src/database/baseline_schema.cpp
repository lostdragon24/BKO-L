#include "baseline_schema.h"

namespace baseline_schema {

QByteArray schemaSql()
{
    static const char* sql = R"BASELINE35(
PRAGMA foreign_keys = ON;

-- Таблицы (финальная схема, версия 35)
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

CREATE TABLE IF NOT EXISTS app_config (
    key   TEXT PRIMARY KEY,
    value TEXT
);

CREATE TABLE IF NOT EXISTS cable_journal (
    id               TEXT PRIMARY KEY,
    line_id          TEXT,              cable_type       TEXT,              cable_length     INTEGER DEFAULT 0,
    panel_type       TEXT,              equipment_id     TEXT,              port             TEXT,              phone            TEXT,
    equipment_note   TEXT,              commutator_id    TEXT,
    commutator_port  TEXT,              commutator_note  TEXT,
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

CREATE TABLE IF NOT EXISTS containers (
    id                  TEXT PRIMARY KEY,
    name                TEXT NOT NULL,
    type                TEXT NOT NULL,               location_id         TEXT NOT NULL,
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
, code TEXT, sort_order INTEGER DEFAULT 0);

CREATE TABLE IF NOT EXISTS document_templates (
    id          TEXT PRIMARY KEY,
    code        TEXT UNIQUE NOT NULL,
    name        TEXT NOT NULL,
    body_html   TEXT,
    is_active   BOOLEAN DEFAULT 1,
    updated_at  TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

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
    alias                TEXT,
    legacy_type_tag      TEXT,
    telephone            TEXT,
    socket               TEXT,
    system_model         TEXT,
    system_manufacturer  TEXT,
    invoice_date         DATE,
    request_ref          TEXT,
    nds_rate             REAL DEFAULT 0,
    is_off_balance       INTEGER DEFAULT 0,
    is_not_working       INTEGER DEFAULT 0,
    warranty_scope       TEXT DEFAULT 'system',
    bios_version         TEXT,
    bios_date            DATE,
    width_mm             INTEGER DEFAULT 0,
    height_mm            INTEGER DEFAULT 0,
    depth_mm             INTEGER DEFAULT 0,
    mount_type           TEXT DEFAULT '',
    created_at           TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at           TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (type_id) REFERENCES equipment_types(id) ON DELETE SET NULL,
    FOREIGN KEY (location_id) REFERENCES locations(id) ON DELETE SET NULL,
    FOREIGN KEY (container_id) REFERENCES containers(id) ON DELETE SET NULL,
    FOREIGN KEY (parent_equipment_id) REFERENCES equipment(id) ON DELETE SET NULL
);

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

CREATE TABLE IF NOT EXISTS equipment_components (
    id              TEXT PRIMARY KEY,
    equipment_id    TEXT NOT NULL,
    component_type  TEXT NOT NULL,                                                                                 model           TEXT,
    manufacturer_id TEXT,
    serial_number   TEXT,
    position        INTEGER DEFAULT 1,
    spec1           TEXT,       spec2           TEXT,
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
    port            TEXT,                                     slot            TEXT,                                     legacy_id       TEXT,                                     created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);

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

CREATE TABLE IF NOT EXISTS equipment_types (
    id         TEXT PRIMARY KEY,
    name       TEXT NOT NULL UNIQUE,
    icon_emoji TEXT,
    category   TEXT DEFAULT 'other',       sort_order INTEGER DEFAULT 0
);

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

CREATE TABLE IF NOT EXISTS inventory_lines (
    id                    TEXT PRIMARY KEY,
    session_id            TEXT NOT NULL,
    equipment_id          TEXT,
    expected_location_id  TEXT,
    actual_location_id    TEXT,
    expected_container_id TEXT,
    actual_container_id   TEXT,
    presence              TEXT DEFAULT 'unknown',      condition             TEXT,
    notes                 TEXT,
    checked_at            TIMESTAMP,
    FOREIGN KEY (session_id) REFERENCES inventory_sessions(id) ON DELETE CASCADE
);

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

CREATE TABLE IF NOT EXISTS legacy_id_map (
    entity    TEXT NOT NULL,       legacy_id TEXT NOT NULL,
    new_id    TEXT NOT NULL,
    PRIMARY KEY (entity, legacy_id)
);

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
    updated_at         TIMESTAMP DEFAULT CURRENT_TIMESTAMP, code TEXT, email TEXT,
    FOREIGN KEY (parent_id) REFERENCES locations(id) ON DELETE SET NULL
);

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
, plan_date DATE);

CREATE TABLE IF NOT EXISTS manufacturers (
    id         TEXT PRIMARY KEY,
    name       TEXT NOT NULL UNIQUE,
    country    TEXT,
    website    TEXT,
    notes      TEXT,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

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

CREATE TABLE IF NOT EXISTS printer_supplies (
    id              TEXT PRIMARY KEY,
    equipment_id    TEXT NOT NULL,
    index_suffix    TEXT NOT NULL,           marker_index    INTEGER DEFAULT 0,
    colorant_index  INTEGER DEFAULT 0,
    supply_class    INTEGER DEFAULT 0,       supply_type     INTEGER DEFAULT 0,       description     TEXT,
    unit            INTEGER DEFAULT 0,       max_capacity    INTEGER DEFAULT 0,
    level           INTEGER DEFAULT 0,
    percent         REAL,                    status          TEXT DEFAULT 'unknown',     last_polled_at  TIMESTAMP,
    created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE,
    UNIQUE(equipment_id, index_suffix)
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

CREATE TABLE IF NOT EXISTS repair_parts (
    id        TEXT PRIMARY KEY,
    repair_id TEXT NOT NULL,
    part      TEXT,
    quantity  REAL DEFAULT 1,
    price     REAL DEFAULT 0,
    notes     TEXT,
    FOREIGN KEY (repair_id) REFERENCES repairs(id) ON DELETE CASCADE
);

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

CREATE TABLE IF NOT EXISTS schema_migrations (
    version    INTEGER PRIMARY KEY,
    applied_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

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

CREATE TABLE IF NOT EXISTS ups_status (
    equipment_id        TEXT PRIMARY KEY,
    manufacturer        TEXT,
    model               TEXT,
    name                TEXT,
    battery_status      INTEGER,            charge_percent      INTEGER,            runtime_minutes     INTEGER,            seconds_on_battery  INTEGER,            battery_voltage     REAL,               battery_temperature REAL,               input_line_bads     INTEGER,            input_voltage       REAL,               input_frequency     REAL,               input_present       INTEGER,            output_source       INTEGER,            output_voltage      REAL,               output_frequency    REAL,               output_load_percent INTEGER,            alarms              INTEGER,            last_polled_at      TIMESTAMP,
    FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS user_permissions (
    user_id        TEXT NOT NULL,
    permission_key TEXT NOT NULL,
    PRIMARY KEY (user_id, permission_key),
    FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS users (
    id            TEXT PRIMARY KEY,
    login         TEXT UNIQUE NOT NULL,
    password_hash TEXT NOT NULL,
    full_name     TEXT,
    is_admin      BOOLEAN DEFAULT 0,
    is_active     BOOLEAN DEFAULT 1,
    created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    updated_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP
, email TEXT, phone TEXT, last_login TIMESTAMP);

CREATE TABLE IF NOT EXISTS zi_cartridge_ledger (id                 INTEGER PRIMARY KEY AUTOINCREMENT, cartridge_model_id INTEGER NOT NULL, operation          TEXT NOT NULL   CHECK (operation IN ('receipt','issue','refill')), qty                INTEGER NOT NULL DEFAULT 1, d_date             DATE NOT NULL, equipment_id       TEXT, comments           TEXT, created_at         TIMESTAMP DEFAULT CURRENT_TIMESTAMP, FOREIGN KEY (cartridge_model_id)   REFERENCES zi_cartridge_models(id) ON DELETE CASCADE, FOREIGN KEY (equipment_id) REFERENCES equipment(id)   ON DELETE SET NULL);

CREATE TABLE IF NOT EXISTS zi_cartridge_models (id              INTEGER PRIMARY KEY AUTOINCREMENT, manufacturer    TEXT, name            TEXT UNIQUE NOT NULL, color           TEXT DEFAULT 'black', yield_pages     INTEGER DEFAULT 0, is_refillable   INTEGER DEFAULT 1, notes           TEXT, created_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP, cartridge_type TEXT);

CREATE TABLE IF NOT EXISTS zi_device_history(  id           INTEGER PRIMARY KEY AUTOINCREMENT,  item_id      INTEGER,  equipment_id TEXT,  event        TEXT NOT NULL,  status       TEXT,  user_login   TEXT,  comment      TEXT,  created_at   TIMESTAMP DEFAULT CURRENT_TIMESTAMP);

CREATE TABLE IF NOT EXISTS zi_items (id                INTEGER PRIMARY KEY AUTOINCREMENT, material_type_id  INTEGER NOT NULL, manufacturer_id   INTEGER NOT NULL, model_id          INTEGER NOT NULL, part_number       TEXT, serial_number     TEXT, capacity          TEXT, interface_type    TEXT, notes             TEXT, arrival_date      DATE NOT NULL, invoice_number    TEXT, created_at        TIMESTAMP DEFAULT CURRENT_TIMESTAMP, updated_at        TIMESTAMP DEFAULT CURRENT_TIMESTAMP, status            TEXT DEFAULT 'available', equipment_id TEXT, item_kind TEXT NOT NULL DEFAULT 'component', return_status TEXT, FOREIGN KEY (material_type_id) REFERENCES zi_material_types(id), FOREIGN KEY (manufacturer_id)  REFERENCES zi_manufacturers(id), FOREIGN KEY (model_id)         REFERENCES zi_models(id));

CREATE TABLE IF NOT EXISTS zi_manufacturers (id   INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT UNIQUE NOT NULL);

CREATE TABLE IF NOT EXISTS zi_material_types (id   INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT UNIQUE NOT NULL);

CREATE TABLE IF NOT EXISTS zi_models (id                INTEGER PRIMARY KEY AUTOINCREMENT, material_type_id  INTEGER NOT NULL, manufacturer_id   INTEGER NOT NULL, name              TEXT NOT NULL, UNIQUE(material_type_id, manufacturer_id, name), FOREIGN KEY (material_type_id) REFERENCES zi_material_types(id), FOREIGN KEY (manufacturer_id)  REFERENCES zi_manufacturers(id));

CREATE TABLE IF NOT EXISTS zi_printer_cartridges (id                 INTEGER PRIMARY KEY AUTOINCREMENT, printer_model      TEXT NOT NULL, cartridge_model_id INTEGER NOT NULL, UNIQUE(printer_model, cartridge_model_id), FOREIGN KEY (cartridge_model_id)   REFERENCES zi_cartridge_models(id) ON DELETE CASCADE);

CREATE TABLE IF NOT EXISTS zi_write_offs (id            INTEGER PRIMARY KEY AUTOINCREMENT, item_id       INTEGER NOT NULL, issued_to     TEXT NOT NULL, issue_date    DATE NOT NULL, comments      TEXT, equipment_id  TEXT, created_at    TIMESTAMP DEFAULT CURRENT_TIMESTAMP, FOREIGN KEY (item_id)      REFERENCES zi_items(id) ON DELETE CASCADE, FOREIGN KEY (equipment_id) REFERENCES equipment(id) ON DELETE SET NULL);

-- Индексы
CREATE INDEX IF NOT EXISTS idx_attachments_entity ON equipment_attachments(entity_type, entity_id);
CREATE INDEX IF NOT EXISTS idx_components_equipment ON equipment_components(equipment_id);
CREATE INDEX IF NOT EXISTS idx_components_equipment_type ON equipment_components(equipment_id, component_type);
CREATE INDEX IF NOT EXISTS idx_components_type ON equipment_components(component_type);
CREATE INDEX IF NOT EXISTS idx_dictionaries_type ON dictionaries(dict_type);
CREATE INDEX IF NOT EXISTS idx_equipment_barcode ON equipment(barcode);
CREATE INDEX IF NOT EXISTS idx_equipment_container ON equipment(container_id);
CREATE INDEX IF NOT EXISTS idx_equipment_inventory ON equipment(inventory_number);
CREATE INDEX IF NOT EXISTS idx_equipment_legacy_tag ON equipment(legacy_type_tag);
CREATE INDEX IF NOT EXISTS idx_equipment_location ON equipment(location_id);
CREATE INDEX IF NOT EXISTS idx_equipment_network_name ON equipment(network_name);
CREATE INDEX IF NOT EXISTS idx_equipment_parent ON equipment(parent_equipment_id);
CREATE INDEX IF NOT EXISTS idx_equipment_pci_equipment ON equipment_pci(equipment_id);
CREATE INDEX IF NOT EXISTS idx_equipment_purpose ON equipment(purpose);
CREATE INDEX IF NOT EXISTS idx_equipment_serial ON equipment(serial_number);
CREATE INDEX IF NOT EXISTS idx_equipment_status ON equipment(status);
CREATE INDEX IF NOT EXISTS idx_equipment_type ON equipment(type_id);
CREATE INDEX IF NOT EXISTS idx_equipment_users_equipment ON equipment_users(equipment_id);
CREATE INDEX IF NOT EXISTS idx_equipment_written_off ON equipment(is_written_off);
CREATE INDEX IF NOT EXISTS idx_guarantees_equipment ON guarantees(equipment_id);
CREATE INDEX IF NOT EXISTS idx_inventory_lines_session ON inventory_lines(session_id);
CREATE INDEX IF NOT EXISTS idx_legacy_map_new ON legacy_id_map(entity, new_id);
CREATE INDEX IF NOT EXISTS idx_locations_parent_id ON locations(parent_id);
CREATE INDEX IF NOT EXISTS idx_locations_type ON locations(type);
CREATE INDEX IF NOT EXISTS idx_maintenance_equipment ON maintenance(equipment_id);
CREATE INDEX IF NOT EXISTS idx_movements_equipment ON movements(equipment_id);
CREATE INDEX IF NOT EXISTS idx_network_interfaces_equipment ON network_interfaces(equipment_id);
CREATE INDEX IF NOT EXISTS idx_network_ports_equipment ON network_ports(equipment_id);
CREATE INDEX IF NOT EXISTS idx_notes_equipment ON notes(equipment_id);
CREATE INDEX IF NOT EXISTS idx_printer_oid_rules_equipment
ON printer_oid_rules(equipment_id, sort_order);
CREATE INDEX IF NOT EXISTS idx_printer_supplies_equipment
ON printer_supplies(equipment_id);
CREATE INDEX IF NOT EXISTS idx_repair_events_repair ON repair_events(repair_id);
CREATE INDEX IF NOT EXISTS idx_repairs_equipment ON repairs(equipment_id);
CREATE INDEX IF NOT EXISTS idx_repairs_tip ON repairs(tip);
CREATE INDEX IF NOT EXISTS idx_software_equipment ON software_installations(equipment_id);
CREATE INDEX IF NOT EXISTS idx_zi_cl_model_date ON zi_cartridge_ledger(cartridge_model_id, d_date);
CREATE INDEX IF NOT EXISTS idx_zi_cm_name ON zi_cartridge_models(name);
CREATE INDEX IF NOT EXISTS idx_zi_device_history_equipment ON zi_device_history(equipment_id, created_at);
CREATE INDEX IF NOT EXISTS idx_zi_device_history_item ON zi_device_history(item_id, created_at);
CREATE INDEX IF NOT EXISTS idx_zi_items_arrival     ON zi_items(arrival_date);
CREATE INDEX IF NOT EXISTS idx_zi_items_equipment ON zi_items(equipment_id);
CREATE INDEX IF NOT EXISTS idx_zi_items_kind ON zi_items(item_kind, status);
CREATE INDEX IF NOT EXISTS idx_zi_items_part_number ON zi_items(part_number);
CREATE INDEX IF NOT EXISTS idx_zi_items_serial      ON zi_items(serial_number);
CREATE INDEX IF NOT EXISTS idx_zi_models_composite ON zi_models(material_type_id, manufacturer_id);
CREATE INDEX IF NOT EXISTS idx_zi_pc_printer ON zi_printer_cartridges(printer_model);

)BASELINE35";
    return QByteArray(sql);
}

QByteArray seedSql()
{
    static const char* sql = R"BASELINE35(
PRAGMA foreign_keys = OFF;

-- Эталонные данные (версия 35). Только для новой БД.
-- app_config: 19 строк
INSERT OR IGNORE INTO "app_config" VALUES('db_version','35');
INSERT OR IGNORE INTO "app_config" VALUES('organization_name','Организация');
INSERT OR IGNORE INTO "app_config" VALUES('organization_address','');
INSERT OR IGNORE INTO "app_config" VALUES('organization_phone','');
INSERT OR IGNORE INTO "app_config" VALUES('organization_email','');
INSERT OR IGNORE INTO "app_config" VALUES('inventory_prefix','ИНВ-');
INSERT OR IGNORE INTO "app_config" VALUES('act_prefix','АКТ-');
INSERT OR IGNORE INTO "app_config" VALUES('request_prefix','ЗАЯВ-');
INSERT OR IGNORE INTO "app_config" VALUES('responsible_default','');
INSERT OR IGNORE INTO "app_config" VALUES('report_page_size','A4');
INSERT OR IGNORE INTO "app_config" VALUES('report_orientation','portrait');
INSERT OR IGNORE INTO "app_config" VALUES('label_width_mm','60');
INSERT OR IGNORE INTO "app_config" VALUES('label_height_mm','40');
INSERT OR IGNORE INTO "app_config" VALUES('theme','light');
INSERT OR IGNORE INTO "app_config" VALUES('language','ru');
INSERT OR IGNORE INTO "app_config" VALUES('app_name','EquipmentAccounting');
INSERT OR IGNORE INTO "app_config" VALUES('org','Организация');
INSERT OR IGNORE INTO "app_config" VALUES('company_name','Организация');
INSERT OR IGNORE INTO "app_config" VALUES('password_policy','min6');

-- equipment_types: 35 строк
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000001','АРМ (Рабочая станция)','💻','pc',10);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000002','Сервер','🖥️','server',20);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000003','Ноутбук','💻','pc',30);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000004','Принтер','🖨️','printer',40);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000005','МФУ','📠','printer',50);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000006','Копир','🖨️','printer',60);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000007','Сканер','📷','scaner',70);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000008','Монитор','🖥️','monitor',80);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000009','Коммутатор','🌐','network',90);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-00000000000a','Маршрутизатор','🌐','network',100);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-00000000000b','ИБП','🔋','ups',110);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-00000000000c','Телефон','☎️','peripheral',120);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-00000000000d','Факс','📠','peripheral',130);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-00000000000e','Клавиатура','⌨️','peripheral',140);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-00000000000f','Мышь','🖱️','peripheral',150);
INSERT OR IGNORE INTO "equipment_types" VALUES('00000000-0000-0000-0000-000000000010','Прочее оборудование','📦','other',999);

-- manufacturers: 26 строк
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000001','Intel','США','www.intel.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000002','AMD','США','www.amd.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000003','NVIDIA','США','www.nvidia.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000004','HP','США','www.hp.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000005','Dell','США','www.dell.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000006','Lenovo','Китай','www.lenovo.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000007','ASUS','Тайвань','www.asus.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000008','Acer','Тайвань','www.acer.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000009','Canon','Япония','www.canon.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000000a','Epson','Япония','www.epson.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000000b','Kyocera','Япония','www.kyocera.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000000c','Samsung','Корея','www.samsung.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000000d','Xerox','США','www.xerox.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000000e','Brother','Япония','www.brother.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000000f','APC','США','www.apc.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000010','Eaton','Ирландия','www.eaton.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000011','Cisco','США','www.cisco.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000012','D-Link','Тайвань','www.dlink.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000013','TP-Link','Китай','www.tp-link.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000014','MikroTik','Латвия','www.mikrotik.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000015','Kingston','США','www.kingston.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000016','Seagate','США','www.seagate.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000017','Western Digital','США','www.wdc.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000018','Gigabyte','Тайвань','www.gigabyte.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-000000000019','MSI','Тайвань','www.msi.com',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "manufacturers" VALUES('10000000-0000-0000-0000-00000000001a','NoName','','',NULL,'2026-12-05 05:11:33');

-- suppliers: 2 строк
INSERT OR IGNORE INTO "suppliers" VALUES('60000000-0000-0000-0000-000000000001','ООО "ТехноПоставка"','Сидоров Сидор Сидорович','+7 (123) 456-78-92','info@techno.ru','г. Москва, ул. Техническая, д. 1',NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "suppliers" VALUES('60000000-0000-0000-0000-000000000002','АО "Компьютерный мир"','Смирнов Алексей Алексеевич','+7 (123) 456-78-93','sales@compworld.ru','г. Москва, ул. Цифровая, д. 42',NULL,'2026-12-05 05:11:33');

-- responsible_persons: 2 строк
INSERT OR IGNORE INTO "responsible_persons" VALUES('50000000-0000-0000-0000-000000000001','Иванов Иван Иванович','+7 (123) 456-78-90','Отдел ИТ','Системный администратор',NULL,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "responsible_persons" VALUES('50000000-0000-0000-0000-000000000002','Петров Пётр Петрович','+7 (123) 456-78-91','Администрация','Начальник отдела',NULL,NULL,'2026-12-05 05:11:33');

-- locations: 5 строк
INSERT OR IGNORE INTO "locations" VALUES('40000000-0000-0000-0000-000000000001',NULL,'Главный офис','building','ул. Ленина, 1',NULL,NULL,NULL,NULL,0,0,0,0,NULL,0,0,NULL,NULL,NULL,0,0,NULL,NULL,NULL,'2026-12-05 05:11:33','2026-12-05 05:11:33',NULL,NULL);
INSERT OR IGNORE INTO "locations" VALUES('40000000-0000-0000-0000-000000000002','40000000-0000-0000-0000-000000000001','Отдел ИТ','department',NULL,NULL,NULL,NULL,NULL,0,0,0,0,NULL,0,0,NULL,NULL,NULL,0,0,NULL,NULL,NULL,'2026-12-05 05:11:33','2026-12-05 05:11:33',NULL,NULL);
INSERT OR IGNORE INTO "locations" VALUES('40000000-0000-0000-0000-000000000003','40000000-0000-0000-0000-000000000001','2-й этаж','floor',NULL,NULL,NULL,NULL,NULL,0,0,0,0,NULL,0,0,NULL,NULL,NULL,0,0,NULL,NULL,NULL,'2026-12-05 05:11:33','2026-12-05 05:11:33',NULL,NULL);
INSERT OR IGNORE INTO "locations" VALUES('40000000-0000-0000-0000-000000000004','40000000-0000-0000-0000-000000000003','Кабинет 201','room',NULL,NULL,NULL,NULL,NULL,0,0,0,0,NULL,0,0,NULL,NULL,NULL,0,0,NULL,NULL,NULL,'2026-12-05 05:11:33','2026-12-05 05:11:33',NULL,NULL);
INSERT OR IGNORE INTO "locations" VALUES('40000000-0000-0000-0000-000000000005','40000000-0000-0000-0000-000000000003','Серверная','room',NULL,NULL,NULL,NULL,NULL,0,0,0,0,NULL,0,0,NULL,NULL,NULL,0,0,NULL,NULL,NULL,'2026-12-05 05:11:33','2026-12-05 05:11:33',NULL,NULL);

-- component_models: 20 строк
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000001','cpu','Core i5-12400','10000000-0000-0000-0000-000000000001','LGA1700','6C/12T',NULL,NULL,2500.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000002','cpu','Core i7-12700K','10000000-0000-0000-0000-000000000001','LGA1700','12C/20T',NULL,NULL,3600.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000003','cpu','Ryzen 5 5600X','10000000-0000-0000-0000-000000000002','AM4','6C/12T',NULL,NULL,3700.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000004','motherboard','B660M DS3H','10000000-0000-0000-0000-000000000018','LGA1700','B660',NULL,NULL,0.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000005','ram','DDR4-3200 16GB','10000000-0000-0000-0000-000000000015','DDR4','3200',NULL,NULL,16.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000006','storage','ST1000DM010','10000000-0000-0000-0000-000000000016','SATA','HDD',NULL,NULL,1000.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000007','storage','WD Blue SN570 500GB','10000000-0000-0000-0000-000000000017','NVMe','SSD',NULL,NULL,500.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000008','gpu','GeForce GT 1030','10000000-0000-0000-0000-000000000003','GDDR5','PCIe',NULL,NULL,2048.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000009','monitor','Dell P2419H','10000000-0000-0000-0000-000000000005','1920x1080','IPS',NULL,NULL,24.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-00000000000a','printer','LaserJet Pro M404dn','10000000-0000-0000-0000-000000000004','Лазерный','A4',NULL,NULL,0.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-00000000000b','mfu','i-SENSYS MF643Cdw','10000000-0000-0000-0000-000000000009','Лазерный','A4',NULL,NULL,0.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-00000000000c','network_device','Catalyst 3750','10000000-0000-0000-0000-000000000011','Коммутатор','48 портов',NULL,NULL,48.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-00000000000d','ups','Smart-UPS 3000','10000000-0000-0000-0000-00000000000f','Online','3000VA',NULL,NULL,3000.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-00000000000e','cartridge','HP 79A','10000000-0000-0000-0000-000000000004','Лазерный','Чёрный',NULL,NULL,3000.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-00000000000f','network','Realtek RTL8168','10000000-0000-0000-0000-00000000001a','Ethernet','1000',NULL,NULL,1000.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000010','optical','DVD-RW GH24','10000000-0000-0000-0000-00000000001a','DVD-RW','SATA',NULL,NULL,24.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000011','psu','БП 500W','10000000-0000-0000-0000-00000000001a','ATX','500W',NULL,NULL,500.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000012','case','ATX Mid Tower','10000000-0000-0000-0000-00000000001a','ATX','',NULL,NULL,0.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000013','keyboard','Enhanced 101','10000000-0000-0000-0000-00000000001a','USB','',NULL,NULL,0.0,NULL,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "component_models" VALUES('20000000-0000-0000-0000-000000000014','mouse','Optical Mouse','10000000-0000-0000-0000-00000000001a','USB','',NULL,NULL,0.0,NULL,'2026-12-05 05:11:33');

-- dictionaries: 917 строк
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000001','tip','Системный блок',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000002','tip','Ноутбук',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000003','tip','Сервер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000004','tip','Принтер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000005','tip','МФУ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000006','tip','Копир',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000007','tip','Сканер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000008','tip','Монитор',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000009','tip','Сетевое оборудование',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-00000000000a','tip','ИБП',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-00000000000b','tip','Телефон',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-00000000000c','tip','Факс',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-00000000000d','tip','Фототехника',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-00000000000e','tip','Периферия',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-00000000000f','tip','Прочее',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000020','os','Windows 10 Pro',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000021','os','Windows 11 Pro',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000022','os','Astra Linux SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000023','os','Debian GNU/Linux',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000024','os','Ubuntu',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000030','master','Сервисный инженер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000031','uroven','Низкий',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000032','uroven','Средний',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000033','uroven','Высокий',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000034','uroven','Критический',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000040','cartridge_color','Чёрный',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000041','cartridge_color','Голубой',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000042','cartridge_color','Пурпурный',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000043','cartridge_color','Жёлтый',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000044','cartridge_type','Лазерный',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000045','cartridge_type','Струйный',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000046','cartridge_type','Матричный',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000050','tip_to','Регламентное ТО',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000051','tip_to','Чистка от пыли',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000052','tip_to','Замена комплектующих',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000060','software_type','Офисный пакет',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000061','software_type','Антивирус',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000062','software_type','Операционная система',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000063','software_type','Средство разработки',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000070','license_type','Бессрочная',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000071','license_type','Подписка',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000072','license_type','OEM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000073','license_type','Freeware',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000080','repair_source','Телефон',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000081','repair_source','E-mail',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000082','repair_source','Лично',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41000000-0000-0000-0000-000000000083','repair_source','Система заявок',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000011','cable','UTP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000012','cable','FTP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000013','cable','STP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000014','cable','оптика',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000015','cable','витая пара',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000016','cable','телефонный',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000017','cable_category','Cat3',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000018','cable_category','Cat5e',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-000000000019','cable_category','Cat6',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-00000000001a','cable_category','Cat6a',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-00000000001b','cable_category','оптика',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-00000000001c','cable_panel','патч-панель',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-00000000001d','cable_panel','кросс',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-00000000001e','cable_panel','розетка',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30000000-0000-0000-0000-00000000001f','cable_panel','магистраль',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3eb9565f-ce48-45c8-9992-3273f5d0bc34','printer','Canon LaserBase MF3228',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fb0c3015-7322-4469-9c61-5dc7dc58153a','printer','Canon LBP-810',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('78d0db93-2269-483d-90a3-12c8a5405c7b','printer','Epson FX-1000',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cab893df-017b-4473-af33-318a2c15c590','printer','Epson FX-1050',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d88e78ee-6a10-4780-83fd-cecf90adc870','printer','Epson FX-1050+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4802c619-b52d-48f2-af92-fe2d78755866','printer','EPSON LQ-2180 ESC/P 2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8ec72a06-7c96-455a-b24c-cc02be38405d','printer','Epson LX-300',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1fa1ce33-9a9c-4ff4-8319-2253215a7806','printer','Epson Stylus 460',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c4520283-1a6e-46a9-a9e3-8554c09fc2e8','printer','HP Color LaserJet 3500s',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('da5da1b6-bbc2-47e3-bcc2-42c50216d00c','printer','hp deskjet 3600 series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('58b1ed7d-437c-4b97-befa-73a2b8607a58','printer','HP DeskJet 640 C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c3331983-2e71-489f-95f8-796a4c41145a','printer','hp LaserJet 1010 Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('63b54220-4135-4ca6-aedf-2075b2377d81','printer','HP LaserJet 1018',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('42f6c5e1-39d6-4375-832a-e85887245043','printer','HP LaserJet 1020',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4670f426-adba-479c-a158-f92e7546c1b8','printer','HP LaserJet 1200 Series PCL',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3f9b5344-0b8c-4c0f-88de-6fb693dd57f8','printer','HP LaserJet 1300',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3ead3bbc-1ef8-4edb-8746-27735819aa59','printer','HP LaserJet 1320',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f3a64eb3-c9c2-4b8c-918d-31de0c7bee94','printer','HP LaserJet 2420',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1c58d648-34e0-4338-9168-c100c85a4591','printer','HP LaserJet 3500s',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f213e295-8c3a-4ffb-bcf8-e00b5900344c','printer','HP LaserJet P3005DN',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30b1b120-1038-4463-b362-27fd871f2ef9','printer','LaserJet 1200',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('98a4a03d-3733-4a5b-af42-df0625197d1f','printer','LaserJet 2100',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9dec3e73-d33d-430b-aad5-27f3601c7e58','printer','Minolta PageWorks/Pro 1100L',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3d791685-c43a-452a-82dd-ca942bb9c141','printer','Oki ML 182 Elite (IBM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6f4f1fd0-3c3d-40c6-b39f-cf84c1b78954','printer','SCX-4100 SAMSUNG',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e69d077b-df76-4d52-baa4-c54845fa3f1b','printer','Xerox DocuPrint P8ex PCL 5e',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3cfe8d8e-27fe-4bd3-8517-fc64b6736133','mfu','HP LaserJet 3055',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('853a02de-d9f6-4c69-9f64-0eca81776150','mfu','SCX-4100 SAMSUNG',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e31f9795-6c14-4491-98eb-80e6fa9166c5','mfu','SCX-4200 SAMSUNG',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('205c6304-01d8-48e3-8e7a-478816ab46fc','mfu','SCX-5315F SAMSUNG',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('724ab3c3-f596-4267-88a0-98a864711c20','kopir','Canon FC-108',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('29b4ea82-c789-44b6-8f10-5862ef4a1220','kopir','Canon FC-128',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9a3b636b-01b9-4154-ac33-19dc63c11847','kopir','Canon FC-208',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d7da5d1b-cecc-4b92-a423-b8264be9a50a','kopir','Canon IR 2016J',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30aabee7-407b-4032-bd32-7291af52d979','kopir','Canon iR-1510',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f2f19edc-7592-4f86-a7bc-77fd00584f75','kopir','Canon iR-1600',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('686c3f60-b87c-423f-826d-22c2f25cdb76','kopir','Canon NP-6512',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('790caeef-0cdf-44e6-a0c5-4a6741e14426','kopir','Canon NP-7161 +Platen Cover',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9db54c23-407f-47c0-a688-b02e0c85e897','kopir','KONICA Minolta 7115',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e9c4a4be-9779-4a05-8225-41ba31526141','kopir','MITA-KYOCERA KM-1620',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('48e7ae75-daba-443b-ae5a-6030c233f909','kopir','Nashuatec CP450+
( RICOH JP 5500 )',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4f679824-69ac-4d0e-8d13-f8047c729bca','kopir','Nashuatec CP490+
( RICOH JP 8500 )',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1377fb03-b2c9-4035-b5dd-0b5e2a437841','kopir','NASHUATEC DSM516f.',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f5fc2440-92c6-4be5-99b8-9eb527f28506','kopir','PANASONIC DP-1510P/1810P',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7e4b7a66-86f5-4ea2-995a-dfa4c9048d9b','kopir','PANASONIC DP-1810F',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1b7e4800-c1ac-4284-a018-d9ffa9bd28d1','kopir','PANASONIC FP-7813P',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('86eeb2ed-1435-4446-a107-c448ab840a32','kopir','RICOH JP 1215',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8839c2f7-27dd-4795-bcf1-23acdf7f4cd9','kopir','RICOH JP 4500',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1f2c8f6f-96d3-4f00-a79d-d197a8febfa4','kopir','RICOH JP 750',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a6c65cb1-d1ae-4848-8ad0-bc830106ff29','kopir','XEROX RX-5921',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d53d328b-8e08-4744-8e84-e75dda8cbd3e','kopir','XEROX WorkCentre M15',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('186ebf2e-1b76-4bbc-9b60-405f3de44b13','kopir','Xerox WorkCentre M15i',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('63cc6668-62b3-4bd0-9916-c60abf19255a','scaner','EPSON Perfection1240i',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('80e120bc-911d-4d75-87c0-e3e8fc336bbd','monitor','Acer AL1716',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e267d7be-345b-47f7-887f-842926501da7','monitor','Acer V173',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('eca5038b-f7df-4309-a6c1-b1664c61d238','monitor','AL1716',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ac0899c4-91aa-4a6d-b39e-0074f1b46aa0','monitor','AOC 919',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('915f1357-c5b6-4600-b610-6e2ce629ba2b','monitor','Asus VB171',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('60df5a7c-f184-42d5-a039-9668c990c12b','monitor','BenQ FP72E (Analog)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('91a26ea9-7cc3-4bca-8038-c76c98349a14','monitor','BenQ G700 (Analog)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('06d96824-ae81-4d4f-a4a8-7f5c7718f0b2','monitor','BenQ G702AD',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dda05a09-630a-4520-af85-1462ddfa69b7','monitor','Compaq 7500',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41688827-1cbb-4e03-b769-943a9a6f6c49','monitor','CTX PR705F Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('31d22327-8c1c-44ed-a8c5-54af334b66c5','monitor','Default Monitor',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bf9aab99-899e-47c1-b5e9-0c481e5d5cb5','monitor','Dell 828fi',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('720e03bd-31ae-4b34-8e79-aa6a75736682','monitor','Generic Non-PnP Monitor',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2425b75f-e9c8-4a29-9ff3-ab3a6ce99ea7','monitor','Hannstar HQ171',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('91b9a11b-0bbe-49c2-a802-88248f1d3286','monitor','Hannstar JC199D',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b34138d0-a963-44ca-9cc3-441afc5f5763','monitor','HP LE1901w',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f2e5999d-e33e-4ccb-a6e9-9eb3b3f13442','monitor','ImageQuest V570',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8edc1432-c7fa-4e7b-8ac4-6d2496ccf9bf','monitor','ImageQuest V570 (12082349)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b4380087-9fc6-4dac-8325-937bbbc288fa','monitor','Intel(r) AIM External TV Encoder Driver 4 [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('96d58dab-e555-4eb3-bb0c-99d2ff136fc3','monitor','KVM4308',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ac382ddd-1bf3-4a13-b1cc-bf8f4e83dba3','monitor','LG Flatron ez T710BH',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c8d32a77-5d42-4481-9766-b5db33c56e92','monitor','LG Flatron ez T710MH',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7db29151-2c16-4622-b0b1-9cd2b780ccf1','monitor','LG Flatron ez T710PH',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('921fd77d-0d42-4c7d-9bc8-de19a30a7fe6','monitor','LG Flatron L1730SF',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d6d73b8b-98e5-471b-84af-605067506135','monitor','LG L1952S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b7a13940-0772-4f50-b763-12db095c524b','monitor','LG StudioWorks 575N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2b34c58a-3c50-40c5-babc-9a219f3bfe36','monitor','LG StudioWorks 775C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c51f4a58-338d-4286-a9a3-76be387fda11','monitor','Lite-On/Litronic B1570MNST',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b8cc7be8-b122-4cb2-ad79-f3c298e27137','monitor','Lite-On/Litronic C1570MNSL/T',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3c713e2f-180a-4fbc-b1c2-bf4c8687a3cc','monitor','Philips 107P5 (LF3)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e6f09663-0c32-440a-b226-57fa012fd959','monitor','PHL091B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2fcb1e93-1346-4161-8448-251115169f6b','monitor','Plug and Play Monitor [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('85bce9e2-ed26-47bd-8979-c8cc850c04dc','monitor','Plug and Play монитор [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ee4b4282-a422-429e-8063-ee4a0ca92e40','monitor','Power Cyber Prestigio P151',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ff39524e-3005-44aa-a101-aec04b8c4b1d','monitor','Proview 17''',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a025ec13-3697-4e40-b005-4f87c5cd8203','monitor','Proview 777(N) / 786(N)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9c3bd013-d52a-4fb2-ae7a-d4595baffe17','monitor','Rolsen',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7454fb39-0628-43c8-bf7a-ba1d9f200cbc','monitor','Sampo AlphaScan 15',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('69c4e120-1458-480a-a31a-586116527d3c','monitor','Samsung LTN154XA-L01',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('488a9cdc-b098-4e7b-9f0d-31e44d00c9dd','monitor','Samsung SAMTRON 55(M)E (Plus)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5a44342b-cf76-41d2-bf43-9fc27e29d397','monitor','Samsung SyncMaster 501s/551s/551v/MagicSyncMaster CM151A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('983298e5-2466-4661-9c04-443c71735c7d','monitor','Samsung SyncMaster 550b',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d76365c0-e8ac-441a-b505-09c39f48b036','monitor','Samsung SyncMaster 700NF/707NF/757NF(T)/MagicSyncMaster CN177A(P)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ed4b6263-07d3-447a-9abf-74c77700b8fd','monitor','Samsung SyncMaster 703DF(X)/753DF(X)/783DF(X)/MagicSyncMaster CD173A(T)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('68bac09a-e048-4827-8e72-b8096797a0fd','monitor','Samsung SyncMaster 713MB/763MB/MagicSyncMaster CD173D(P)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('29e76204-1669-4bf8-a5b6-0944b42cb505','monitor','Samsung SyncMaster 740N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d48be97c-286f-47a0-87b4-896256981791','monitor','Samsung SyncMaster 788DF/793DF(X)/793MB',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f28be824-5f20-43ce-8063-f07330954483','monitor','Samsung SyncMaster 795DF/795MB/MagicSyncMaster CD175GP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('45ee419f-d3f6-4892-9472-ebe8bc114226','monitor','Samtron 56E/56V/57E',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('55bbb619-821b-43e2-9e91-42f01668c874','monitor','SyncMaster 943 N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('035a33a1-5c7d-44e7-9498-92d8b9b0447f','monitor','SyncMasterHMDQ862649 [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bdfe9ede-7fac-4c2a-8cd7-853930e62c4e','monitor','ViewSonic VA702b',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('711eabb4-b654-45c9-849c-c57e1d8ccd70','monitor','ViewSonic VA703-3 Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dcf03b5f-df5c-405c-b625-65fd51581dfc','monitor','ViewSonic VE510',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('588be4ed-bee7-456b-ba94-6a3e9e606d25','monitor','ViewSonic VE510b-4/VE510s-4 [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('942e83a0-d0f3-415f-b646-315ecaec0a36','monitor','ViewSonic VE510s-4',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3297d999-8ff8-4cee-825c-775f267451aa','monitor','ViewSonic VG721m',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cfa2f14e-05d2-4cf4-97e8-619afb0828f2','monitor','Модуль подключения монитора [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('03fa495b-9909-4b46-8b4b-2906b124dd7a','monitor','Монитор по умолчанию',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b71bcc79-9470-4d7a-824d-95baca4f7ae4','monitor','Универсальный монитор PnP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('461683ae-1982-4aac-964a-6968c47dc31c','monitor','Универсальный монитор PnP [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0def69b3-167a-4a1b-8cbc-caed4af3169b','ibp','APC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e60f28f4-f6c3-47ef-afd4-1e3a6fdd071e','mouse','Genius NetScroll+ Optical',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('afa4978f-1fe7-4ea2-a581-6052766eb20c','mouse','HID-compliant mouse',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('08f10866-205d-42e8-9228-da0f08865aa7','mouse','HID-совместимая мышь',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0dac1f52-30d4-4970-b4e3-5fd5b9a1bb6c','mouse','Microsoft PS/2 Mouse',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('13177160-fcbf-4d41-a017-ce5e5e0610eb','mouse','Microsoft PS/2 Port Mouse (IntelliPoint)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3d49c606-3512-41a5-bf00-653ec181f2d9','mouse','Microsoft PS/2 мышь',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c18a8836-7497-4400-b8ea-4cbeab4e07bc','mouse','Mouse Genius NetScroll+ / Power Scroll+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7928d39b-1d96-4c1e-9a6c-f4c100f62ea7','mouse','PS/2 Compatible Mouse',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f20b5f64-8492-4d39-a9d7-fa58113027e2','mouse','PS/2-совместимая мышь',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('081f0384-d285-4b8c-87e7-bef817f11633','mouse','PS/2-совместимый порт для мыши',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5cf7c971-e68f-4d18-94ef-402b7e5445a9','mouse','USB-устройство ввода',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0d231628-5d30-4138-b0dd-e5dad6e8ec5b','mouse','Мышь Logitech для порта PS/2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('21068ff6-72b8-4405-92fe-f5c6a0e423cb','mouse','Мышь Microsoft IntelliMouse для посл. порта',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c59037d2-9aec-4afa-9da0-ad7fcc325078','mouse','Мышь PS/2-совместимая',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ecfa24cc-321c-4080-9a52-44392e099f97','mouse','Стандартная мышь для COM-порта',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('05f57012-5017-45e6-9299-a80fc66d2bab','mouse','Стандартная мышь для порта PS/2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d77b3a50-3702-42d9-8ec1-67d32a286486','keyboard','Chicony',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e2663260-fb1e-4733-8bfd-17dd09c1b87d','keyboard','Enhanced (101- or 102-key)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7cc5a0ea-5e96-45e7-9fa9-e0f7c0e9c6ca','keyboard','HID Keyboard Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0fa25be2-a62f-450e-9a6a-4a549d0d67f4','keyboard','Keyboard Device Filter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4edf3070-9c18-4170-bbfe-1cb8fa9c21c1','keyboard','PC/AT Enhanced PS/2 Keyboard (101/102-Key)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f3058008-0d88-4374-a9ce-cf2583d4e28a','keyboard','Standard 101/102-Key or Microsoft Natural PS/2 Keyboard',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8b530446-038b-4c6e-80d1-03d98eb306fd','keyboard','Клавиатура HID',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5bc9c605-2ebf-4e52-be77-d2cd5abca5e7','keyboard','Расширенная клавиатура PS/2 PC/AT (101/102 клавиши)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d0ab98a4-4406-44a6-9325-0d826cdb037e','keyboard','Стандартная (101/102 клавиши) или клавиатура PS/2 Microsoft Natural',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('65084a23-8a0b-4518-b086-c1e3a89eb598','keyboard','Стандартная клавиатура 101/102 или Microsoft Natural',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7e3fbc16-24d1-4ddd-84b5-c518a519ae53','keyboard','Стандартная клавиатура PS/2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('125d8b93-b50f-437b-b207-78f246e9379a','phone','Siemens Gigaset',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('702fb959-79a5-4538-b9b7-3ce5ce262692','fax','fax',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('648dab3d-7cef-4a00-be36-4730f1fa9058','photo','Canon PowerShot A520',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c903eec1-3652-4a3e-a979-291219c7a80c','photo','Canon PowerShot A630',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bb0823f6-e20f-4fa6-b0dd-e69a5d919edd','sound','Analog Devices AD1888 @ Intel 82801FB ICH6 - AC''97 Audio Controller [C-0]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5880e7bf-b5dc-4c66-bdc3-100ec5ef78fb','sound','Analog Devices AD1888 @ SiS 7012 Audio Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('97ef79eb-be64-4021-bc88-450410e34cbb','sound','Analog Devices AD1888 @ VIA AC 97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('66114429-babc-420f-83f6-8d980a8ffa46','sound','Analog Devices AD1888 @ VIA AC''97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9ff04de1-db1d-4ef0-9582-0e582003bd36','sound','Analog Devices AD1986A @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('298b584c-dc2f-4019-8580-9e28dcda478e','sound','Analog Devices AD1986A @ nVIDIA MCP51 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2a83f67a-b017-4ad5-9934-40ccdede6857','sound','Analog Devices AD1986A @ nVIDIA nForce 410 (MCP51) - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7dbe9f0e-7ece-47cb-9b1f-934c4b645145','sound','Analog Devices AD1986A @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('04bbcd86-003b-4467-b143-ef295503bdb8','sound','Analog Devices AD1986A @ VIA VT8237A High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('40b60d3a-9866-4e49-bb0d-c8d1c1c03478','sound','Analog Devices AD1986A @ VIA VT8237A/8251 High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6eb4d1ad-ff66-4187-9d6a-33ae3086db53','sound','AVerMedia TV Series Device - Bt878 Audio Section',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('87028a01-4b39-4dea-b669-26e5fd102696','sound','C-Media CMI8738/C3DX Audio Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4f7a4cb4-9005-48cc-b901-e9bfa27fa2b3','sound','C-Media CMI9739(A) @ SiS 7012 Audio Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9d881c27-d937-44cb-9114-45d3fc3aa061','sound','C-Media CMI9739A/9761 @ nVIDIA MCP2 - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3882e576-f832-471e-9e34-c06f01eaf2ca','sound','C-Media CMI9739A/9761 @ VIA AC''97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b0514c85-a611-4a46-80a0-f32f134de87a','sound','Cirrus Logic CS4614/22/24 CrystalClear SoundFusion Audio Accelerator',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5f40164f-0e4e-4e31-8178-92180ff1426d','sound','Creative 128  4810',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cb2411bf-c9ca-4a51-836b-34f447290ac6','sound','Creative Audigy  5.1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('18fc0a11-34f6-4449-a8a8-ae95e368b477','sound','Creative Audigy 2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('903a74d3-77e1-4880-bdf3-5d63f7560a27','sound','Creative Live 5.1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0633b554-6bb2-4396-a821-4c7f45d1dc43','sound','Creative SB PCI128 (Ensoniq ES1370) Sound Card',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('798377ea-a297-495d-92fc-ed0a0db58a7a','sound','Creative SB PCI128 (Ensoniq ES5880) Sound Card',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a7cb2b7b-5b22-4c94-a974-0aef4e1e6b19','sound','ESS 1930 / 1938 / C-Media 8738-SX 4 channels',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e81e5b34-4129-47b3-88ae-091f6ad87a0e','sound','Genius Live 5.1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('722ae46d-7861-4a58-83aa-483a76171985','sound','Genius Live 5.1 6c DVD',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f4c0ab31-8501-445c-abe3-1e8cbed28f3c','sound','ICEnsemble ICE1232 / VIA VT1611A @ VIA AC 97 Audio Controller [H]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fc4717c4-057b-41e8-aa5e-c24b7d5cdc72','sound','ICEnsemble ICE1232 / VIA VT1611A @ VIA AC''97 Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('75a2954e-7e19-41fb-8ada-19fcd4b2e018','sound','ICEnsemble ICE1232 / VIA VT1611A @ VIA AC''97 Audio Controller [H]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bfb1613e-51c0-4e88-8760-99f8dab7580a','sound','Intel 82801BA(M) ICH2 - AC''97 Audio Controller [B-5]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bf668b44-0137-4f40-af54-af054bf11691','sound','Intel 82801DB(M) ICH4(-M) - AC''97 Audio Controller [A-1]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4ce0ec7f-1831-4486-a837-b35152e9144e','sound','Intel 82801DB(M) ICH4(-M) - AC''97 Audio Controller [B-0]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9124e05b-7f7a-4518-87bf-0dc97f36a874','sound','Intel 82801EB ICH5 - AC 97 Audio Controller [A-2/A-3]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('594095b4-5893-4e1c-9cc2-72bdcdd71cf7','sound','Intel 82801EB ICH5 - AC''97 Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c94123bd-a2ce-49a2-928d-5840a134bb9d','sound','Intel 82801EB ICH5 - AC''97 Audio Controller [A-2/A-3]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4a7b7786-ec19-49cd-a7d9-3006d098aa3d','sound','Intel 82801JB ICH10 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c26ec52f-199c-4e74-9250-3bcb510e6c27','sound','nVIDIA GP107 HDMI/DP @ nVIDIA GP107 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2f15c194-1145-4a14-befb-fb6b0ec4cb79','sound','nVIDIA HDMI @ nVIDIA MCP78 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5c622ada-cdbb-4df5-b011-2085dbc6629a','sound','NVIDIA High Definition Audio Wa',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cf61d1dd-7fdb-4752-a839-79fd269f9135','sound','nVIDIA MCP2 - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1f5b7ae5-5774-4b63-a793-1671e1bff28a','sound','nVIDIA MCP2-S - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b1acbeb4-5b66-4d48-9b36-54e807a765dc','sound','nVIDIA MCP2-S - Audio Processing Unit (Dolby Digital)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7a0b1e83-eaf2-4703-a8fb-4f37d6c09149','sound','Realtek AC''97 Audio [NoDB]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aacfa89e-9f41-483d-a893-f24b1583f46b','sound','Realtek ALC200(P)/ALC201(A) @ Intel 82801BA ICH2 - AC 97 Audio Controller [B-5]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5ecc9861-c550-459c-8621-3ec5ff765187','sound','Realtek ALC200(P)/ALC201(A) @ Intel 82801BA ICH2 - AC''97 Audio Controller [B-5]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d4cd620c-d34c-455e-a8e3-e02bd9fb92d3','sound','Realtek ALC650 @ Intel 82801DB ICH4 - AC 97 Audio Controller [B-0]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('03ce0bf4-2d38-4c6e-ba95-494a03a7c034','sound','Realtek ALC650 @ Intel 82801DB ICH4 - AC''97 Audio Controller [B-0]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('04d949a2-079d-4adc-b40a-28121fa68133','sound','Realtek ALC650 @ SiS 7012 Audio Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1f4341a8-4f26-472d-8903-9ddb038c7a54','sound','Realtek ALC655 @ Intel 82801DB ICH4 - AC''97 Audio Controller [B-0]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4befabb0-f8aa-47bb-b409-1d6d262ec111','sound','Realtek ALC655 @ Intel 82801EB ICH5 - AC 97 Audio Controller [A-2/A-3]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('04359b88-b22d-46a1-adea-b58045dc2cf1','sound','Realtek ALC655 @ Intel 82801EB ICH5 - AC''97 Audio Controller [A-2/A-3]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e4121ede-5d78-4cd5-beda-c98c9e4abac4','sound','Realtek ALC655 @ nVIDIA MCP2 - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e1b4dc7d-6b0b-4cf1-a953-24c8a7e4fc15','sound','Realtek ALC655 @ nVIDIA MCP51 - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1e6e8fe7-d936-4117-b9bf-47ab26ae79fd','sound','Realtek ALC655 @ nVIDIA nForce 410 (MCP51) - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e0105238-01a3-47ba-bea7-80f3d082078a','sound','Realtek ALC655 @ nVIDIA nForce3 250 (CK8S) - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b2ffd30e-fd84-411e-b0f4-4b0d43a86b8e','sound','Realtek ALC655 @ SiS 7012 Audio Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b3109f0f-1db3-449a-bbc6-5e3e41009b98','sound','Realtek ALC655 @ VIA AC 97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('53dc2049-b1ef-4f52-bfd8-2ad66f018466','sound','Realtek ALC655 @ VIA AC''97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5322709b-39b6-4736-894e-3db481058828','sound','Realtek ALC660 @ Intel 82801HBM ICH8M - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d2e0621a-0d7d-4b12-900d-9058d77bc474','sound','Realtek ALC662 @ ATI SB600 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1dd8669d-5e8a-4853-b43f-54ab3fa65b1d','sound','Realtek ALC662 @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f2e32b88-87ae-4058-9e72-8f50747e94c5','sound','Realtek ALC662 @ Intel 82801JB ICH10 - High Definition Audio Controller [B-0]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3e081160-1f26-4355-b4e6-ace52f0fc613','sound','Realtek ALC662 @ nVIDIA MCP68 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('96d886fb-148c-44c5-9d0a-a399ce679c9a','sound','Realtek ALC662 @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('53df556c-9563-4d55-a09f-fa784cbcd61f','sound','Realtek ALC662 @ SiS High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('45b68290-0389-4842-b3b4-5cdcded07075','sound','Realtek ALC850 @ nVIDIA nForce4 SLI (CK8-04) - Audio Codec Interface',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('03f73778-43eb-4607-9f50-abf56420fb4b','sound','Realtek ALC850 @ VIA AC''97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ad8c1bf9-9dc4-4fe6-b150-632c732dc2a1','sound','Realtek ALC861 @ Intel 82801GB ICH7 - High Definition Audio Controller [A-1]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('924ea459-350c-42a5-aa14-a3eba71c6eee','sound','Realtek ALC880(D) @ nVIDIA MCP51 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('71005107-ef8a-4daa-a9b1-be5d5a739fad','sound','Realtek ALC880(D) @ nVIDIA nForce 430 (MCP51) - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d94648d0-cf1a-417b-af0f-34b9ab118798','sound','Realtek ALC883 @ ATI SB600 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('17a23f9b-d407-4215-a7f7-3014d885aac1','sound','Realtek ALC883 @ nVIDIA nForce 6100-430 (MCP61P) - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f4796ef4-f5f0-40de-ac18-737c0b1316ed','sound','Realtek ALC883 @ Unknown',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cd081110-c801-4f89-b278-5b93a1fd6cd5','sound','Realtek ALC887 @ Intel Ibex Peak PCH - High Definition Audio Controller [B3]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c8b4dbfa-6706-4b04-bb72-53db908b2a1d','sound','Realtek HD Audio output',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aa919308-5b54-4dd4-8f33-ddaeaec7b2c7','sound','Realtek RL5383/ALC100(P) @ Intel 82801AA I/O Controller Hub - AC 97 Audio Controller [B-1]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cadbff84-2b82-481d-bf1b-e53c9d396bc4','sound','Realtek RL5383/ALC100(P) @ Intel 82801AA I/O Controller Hub - AC''97 Audio Adapter [B-1]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('73fb4d39-9a7e-4435-9cf6-d9236eff716a','sound','Realtek RL5383/ALC100(P) @ Intel 82801BA ICH2 - AC''97 Audio Controller [B-5]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9241e35b-6c45-4622-924b-715276bf07b2','sound','Realtek RL5383/ALC100(P) @ VIA AC 97 Audio Controller [H]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('280baf8e-8227-4a93-a5fa-c21b82e48843','sound','Realtek RL5383/ALC100(P) @ VIA AC''97 Audio Controller [H]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aa5174ce-6b17-446d-830f-ed156eaba43b','sound','Realtek Unknown @ ATI SB600 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('29423f8c-8551-45cc-9dd8-b1ea053509fa','sound','Realtek Unknown @ nVIDIA MCP61 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c654d6dd-aca5-4f7d-ab88-0dd8fc1031bc','sound','SiS 7012 Audio Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5032af0d-31e6-4c13-812f-38cdebde7263','sound','VIA AC''97 Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('23b87d27-1def-4ca7-b932-bd071b173dd4','sound','VIA AC''97 Audio Controller [H]',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('716f7bcd-cc38-45a2-97b3-92906aec1e49','sound','VIA AC''97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4f835db2-49c5-4f86-b2fd-26383b73b795','sound','VIA VT1617(A) @ VIA AC''97 Enhanced Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0fa4e3ee-ef0b-4bb7-a234-a93e4dfe5924','sound','VIA VT1708B @ Intel 82801JB ICH10 - High Definition Audio Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ca842ff3-1fe0-4c25-a2ba-bed9872987de','sound','Voice Modem Wave #00 Handset',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ec6faeda-4c1e-4c93-b077-b3b6645b1650','sound','Аудио устройства USB',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d7bcc857-ad2a-45db-8b4a-fd2a7c7c148b','optical','_NEC CD-ROM CD-3002A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7a86d4e5-8e96-41f3-8faa-dabe68dae00d','optical','_NEC DV-5800E',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d7781605-240d-4f8b-8660-42a3cc12a6d7','optical','_NEC DVD_RW ND-3550A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('77e821cc-5a31-4ab2-945e-0248e656d68f','optical','_NEC DVD_RW ND-3570A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ae4bb9a0-9c5f-4e76-a1cf-c1894b24b758','optical','_PEEONEER',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2c6bac11-3821-4733-9242-184151c12bff','optical','AOPEN COM5232/AAH PRO',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('90719666-b2ab-483b-bdf1-e7f6e71ac6da','optical','ASUS CRW-5232AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('496a4bf7-681e-45d6-94a4-f4fa639855a1','optical','ASUS DVD-E616A3',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e96c0364-e734-49af-9e9c-c067c3c9abf6','optical','ATAPI iHAS124 F',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9f2723cb-bf7b-40f4-b73e-5e32ac9fcb67','optical','ATAPI-CD ROM-DRIVE-52MAX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cea41705-78e2-4847-980b-44522eb8eaff','optical','BENQ COMBO CB523C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('91e8a519-0f28-42e4-a44e-74e606414ae2','optical','CD 52x ASUStec',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4214999a-54d7-4b9d-946a-10e3cc8d5db3','optical','CD 52x LG',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('409fc473-bde8-4ccb-9f04-0eb9ceaa3d65','optical','CD 52x MSI',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3c114a54-8f6a-4f52-9b1d-f60205d24aaf','optical','CD 52x Nec',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2f7b29d1-4759-4c78-939e-23247afd71ae','optical','CD 52x Sony',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cad53206-e1ab-40b6-b62f-66f2106ff671','optical','CD 52x Teac',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2d06729e-1c67-40a4-ab1a-16941f1f587b','optical','COMBO IDE5232CO',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('224ccae7-7f7e-43e0-a50a-2525c992010e','optical','COMPAQ CRD-8402B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1c7edc74-847e-4b93-be9d-9094496d1cff','optical','DVD',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b9c88336-85b7-4d32-9dec-0f25954023f9','optical','FREECOM_ DVD+/-RW16B6',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7ffca133-4d9e-4575-935d-d1e37868a3a9','optical','GBOX GP67SPQ3W SCSI CdRom Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8e44ec19-ce76-4672-bff6-5f54f2a9080b','optical','HL-DT-ST CD-ROM GCR-8520B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('10eae3f5-f739-406c-96f7-b11bc5b7c5da','optical','HL-DT-ST CD-ROM GCR-8522B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a2041ec0-9c5b-42f8-8a68-609f497034d0','optical','HL-DT-ST CD-ROM GCR-8523B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('487ae3ee-d956-46b5-9399-64109f0695d1','optical','HL-DT-ST DVD-RAM GSA-H20L',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ee2766fe-3659-4444-9280-770a6e14f59a','optical','HL-DT-ST DVDRAM GH22NS50',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5c259321-5c01-4145-9497-041deb517100','optical','HL-DT-ST DVDRAM GSA-H42L',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fbadeab4-c7c4-4f06-857e-ffbbb0353f07','optical','HL-DT-ST DVDRAM GT20N USB Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cdb9328f-a737-4076-8a27-c6631cd76ce5','optical','hp CDDVDW TS-H653R ATA Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e808600c-6e14-4f4d-9c62-a6f131770841','optical','hp DVD RAM UJ892',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('28a6edf4-2c3f-4226-afad-d5ba6eb3f174','optical','LG CD-ROM CRD-8521B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b97a88f4-f2f1-4528-9283-b0ae5857faf7','optical','LG CD-ROM CRD-8522B',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('beec019d-536e-41e1-bb92-6e2bd6ca6cec','optical','LITE-ON CD-ROM LTN-529S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7f1aec38-4a14-4e1b-b888-b8a24650b448','optical','LITE-ON CD-RW SOHR-5238S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('56d78947-ec23-431b-a490-6f1bd028eabb','optical','LITEON CD-ROM LTN526',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1e9bc6d1-7bd5-45d7-b64c-bd615ba2c55b','optical','MATSHITA CD-RW CW-7586',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('009309f4-f398-493a-8a63-609d85ff0e76','optical','MATSHITA DVD-RAM UJ880AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('df58b4eb-d36a-462c-bbf7-8a0037fef6cc','optical','MITSUMI CD-ROM FX54++M',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0b654ac0-10ec-4430-a82e-4685f3b12ec5','optical','NEC CD-ROM CD-3002A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('150ae96b-d13b-44fa-98c3-bcf3613beb7d','optical','NERO IMAGEDRIVE2 SCSI CdRom Device (Virtual CD-ROM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5b6ec209-be8b-40ba-900b-0bfbe5af8ba3','optical','Optiarc DVD RW AD-5170A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7d88f7c7-043d-4ce4-bdf1-0055487e81c3','optical','Optiarc DVD RW AD-5200A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7ff3c7bb-4a6b-4d55-9d9e-d788720524dd','optical','Optiarc DVD RW AD-5240S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ca527f58-556a-4bed-9603-adcc2875da31','optical','Optiarc DVD RW AD-7170A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('51a54f26-3f0c-446b-a8c6-218486ffae63','optical','Optiarc DVD RW AD-7191A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a5624ea4-f113-4080-98ef-7728000195d1','optical','Optiarc DVD RW AD-7201S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('59f9fb59-72aa-4212-aa9e-6da025ac784b','optical','Optiarc DVD RW AD-7243S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('47b6eed5-4fc3-49da-bcb6-06e15834818d','optical','Optiarc DVD RW AD-7640S USB Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('347df656-4eaa-47e6-9527-f955788de601','optical','Optiarc DVD RW AD-7700S USB Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8272659f-9250-4b0e-9818-bcc2b430d0f1','optical','Optiarc DVD-ROM DDU1671S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6e615bfd-e698-4ff8-8842-85415ebe873c','optical','Optiarc DVD-ROM DDU1675S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fe7bf09e-a6d7-4b63-b4c4-d6c7cab7706c','optical','PIONEER DVD-RW  DVR-111D ATA Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ef1f8ee5-ca3a-4db3-b52c-2e6702491925','optical','PIONEER DVD-RW DVR-212D',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a566109e-a36e-49a5-b996-55fc05395aff','optical','PIONEER DVD-RW DVR-212D SCSI CdRom Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4db31561-d1f9-417b-b9c7-21114dc63035','optical','RW8314B IMV135U SCSI CdRom Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('99635455-eea0-45df-89f5-431f57b33db5','optical','SAMSUNG CD-ROM SC-148S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('221442a5-5b07-47f0-92bc-1fa6181ebb15','optical','SAMSUNG CD-ROM SC-152G',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ec1d1852-8f35-4b41-a39a-78426cf445bc','optical','SAMSUNG CD-ROM SC-152L',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('819d2632-df06-4ff1-bcd5-12adfb47bbd6','optical','SCSIVAX DVD/CD-ROM SCSI CdRom Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8ddd4d66-a189-40c8-ad7d-c7c5bcde86d5','optical','SONY CD-ROM CDU4821',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('21415d9e-b182-4b8b-b348-6cd6a76edd09','optical','SONY CD-ROM CDU5211',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ff086da7-7b8a-4758-9b25-19d26b8e2c1e','optical','SONY CD-ROM CDU5221',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4008aec4-b1a5-404d-9618-d87a68d89017','optical','SONY CD-ROM CDU5261',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ff140f52-e271-4b0d-a30f-86d3ca696acd','optical','SONY CD-RW CRX175E',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e54cb972-dea1-4c39-bf28-057c51e979b4','optical','SONY CD-RW CRX230ED',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6c49d043-2b8d-440a-885a-9cabc88bc3fb','optical','SONY CD-RW CRX230EE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f683d77f-cabf-41fb-801f-f67f195adc92','optical','SONY DVD-ROM DDU1615',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('95b99841-0662-44f3-8405-fd89b5c93ea3','optical','SONY DVD-ROM DDU1615S',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9a57ca5c-906d-49e9-adc7-a138f957411f','optical','SONY DVD-ROM DDU1622',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('77234c75-5264-4bad-9058-d169fd8b8bee','optical','TEAC CD-W552G',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('13b45350-d036-4e4a-8103-b6822fd8ae16','optical','TEAC DV-28S-V USB Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9f86af5a-4e49-4e51-9009-1a16f3f89397','optical','TEAC DV-516GA',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('38d7cde1-018d-46a7-a995-3f7a5a51b2ba','optical','TEAC DV-516GB',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1045439c-3c7f-45d7-8757-d78f66af937a','optical','TSSTcorp CD-R/RW TS-H292A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9a6c53c8-8aa2-43ef-856e-44c47dbd1326','optical','TSSTcorp CD/DVDW SH-S162A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0e676385-12c6-480a-93f1-29d74e4f7551','optical','TSSTcorp CD/DVDW SH-S182M',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6e645c31-95de-4afe-983f-541dfd37ff0b','optical','TSSTcorp CDDVDW SH-S223C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b2b88073-b721-475f-9818-a081090ff717','optical','TSSTcorp CDDVDW SH-S223F',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('738145dd-396d-4a61-8bb8-e72fe43dd494','optical','TSSTcorp CDDVDW TS-L632H',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('22fbad5e-02af-4a7a-b734-31e7f6e0cda5','optical','TSSTcorp CDW/DVD SH-M522C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a85c38c8-f46d-4062-b1ca-fe0245258bd2','optical','TSSTcorp DVD-ROM SH-D162C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('792ea024-764a-495b-ba4e-51645e20b7f8','optical','XEJ XYZO9Q74 SCSI CdRom Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0d1b5e9f-1717-44bb-bd41-e1406120ce5c','modem','Acorp - 56 K',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c55aa7f7-c19d-4d5c-afe5-16136e12f683','modem','Bluetooth DUN Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e6d8c45a-1a03-44d0-b907-0e6c1dd99841','modem','Courier V.Everything EXT PnP (V90-x2)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('90340dee-9ffe-4806-be14-94c91eac0e31','modem','D-Link DFM-562IS HSFi PCI Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('06adc2f3-57da-4482-9caa-614d1439ff42','modem','D-Link DSL-200 USB ADSL Modem (WAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a1246092-f234-4418-9074-58bc3ddd8b6e','modem','D-Link DU-562M External Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7d4280a4-97cb-4b46-b860-2f58d063662f','modem','Motorola SM56 Speakerphone Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('059e00f7-79f6-44c4-ad86-2fdac8536c45','modem','Rockwell 56000 External Modem PnP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('34e95746-0917-4e2b-9831-0191a5ed5a2c','modem','Rockwell External V.90 K56 Voice Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bdced29d-1880-42da-aa63-3180d9718ae3','modem','USR Sportster 14400',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('baa98592-75a7-47e0-9083-12aa13a4a2fd','modem','VoiceView 9600 bps Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8f5a3d55-cfb8-4eff-adb7-af0127baf764','modem','ZyXEL Omni56K NEO, Plug&Play',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f8ac646b-db2d-4bdc-981a-e0f17f2d61e7','modem','ZyXEL Omni56K NEO, Plug&Play #2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('328c8a54-8947-4693-abe5-00aeafe9d900','modem','ZyXEL U-336E Plus, Plug&Play',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('85591f38-6a54-4c69-a2f5-90b78dd73bc4','modem','Отсутствует',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1da5f3b7-8603-4727-883c-7f54037a0728','usb','Aladdin USB Keys',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3582533b-55ee-4c77-82f7-758ff690c0c0','usb','American Power Conversion USB UPS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('07c09e86-ecb0-44c1-9acb-2a78fd621655','usb','American Power Conversion USB ИБП',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('75e8e8bc-f93b-4c72-a9a3-25c9f6fa2373','usb','ASUS USB2.0 UVC VGA WebCam',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('df47e6c2-07a5-48d2-b35c-ec9667df6ca2','usb','Canon MF3110',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('40d1402c-47c9-4c56-bbfa-9d767fe9035b','usb','Canon MF3200 Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('92557a9b-e3d6-4730-b790-e0d0592aa0bc','usb','D-Link DSL-200 USB ADSL Modem (WAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ff5c96b8-c8a8-416d-af15-d4f2cc6c4b2b','usb','D-Link DU-562M External Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4a9935a6-55ba-49ec-b8c8-172540ed5776','usb','DOT4 USB Printing Support',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1bb7efb0-0b50-482a-a313-d469c7b06843','usb','DOT4 USB поддержка печати',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1968ad8f-ec6a-49ee-abfa-2124915a0054','usb','EPSON Perfection1240',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9e7fe39e-26b2-49cd-979b-9e87fa761b63','usb','EPSON Perfection1240 #2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fae52fc6-4073-4b60-8751-0e50531639ba','usb','Guardant Stealth/Net II USB dongle',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('83ada596-6ee8-488b-9721-cb28c20334ef','usb','Guardant Stealth/Net II USB Key',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d2c46925-2bd7-47fb-819e-bfe96ac7092e','usb','Guardant Stealth/Net USB Key',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('490e148e-e57b-495c-b556-42cff2f70833','usb','hp LaserJet 1010 (DOT4)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0f1e63e4-3628-468f-afff-2a9e87209de9','usb','hp LaserJet 1300 (DOT4)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2c9d2fa2-f326-42c3-a7a4-d3f90dc197db','usb','Perfection1240',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c69b0960-11a1-44cd-8f1b-30b264fc0273','usb','USB',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('675cfd4f-2b64-4653-b1e2-50840c2355dc','usb','USB Bluetooth Wireless Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c190f155-50ad-458d-9081-b7ea188dfd0a','usb','USB Data Cable (COM4)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d2c7f008-4ffc-41bb-ae8b-167feeb71acc','usb','USB HID-совместимое устройство',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('37c5ad08-5de2-4791-add5-2582d0029ebb','usb','USB Mass Storage Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('180d94aa-46ff-44ad-b8b3-aa1c90b1722c','usb','USB Printing Support',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a2724d69-dec2-41e7-8996-7e62a8abace8','usb','USB Scanner',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('125c715e-ea01-439f-9f7c-ecbb00bc0841','usb','USB-ADSL Modem',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5013a6a6-1858-4ba4-a843-e606bdc16e70','usb','Запоминающее устройство для USB',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('407080ae-46d0-4600-832f-889d62accde5','usb','Неизвестное устройство',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41efd180-6df9-4adf-99c1-5a8e8f160b1e','usb','Нет',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('12ada152-6342-4f2f-b868-4b4e4de9b3fb','usb','Отсутствует',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('60d45ab9-d1c3-4996-9d6d-44c3dc8cf71f','usb','Поддержка USB принтера',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9fb2e0ad-ba64-4601-bec7-ba766879ac5c','net','3Com',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('001e2b3c-4eec-4762-b829-054e20413c64','net','3Com 3C905TX-based Ethernet Adapter (Generic)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8cc0374-cff6-4fd2-abd7-a5488d67fa79','net','3Com 3C905TX-based Ethernet адаптер (универсальный)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cca43a4a-15c1-480f-aec7-4197e9c150d0','net','3Com 3C90x Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f3c58707-8e4e-4ad3-adc6-68816136beaa','net','3Com EtherLink 10/100 PCI For Complete PC Management NIC (3C905C-TX)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6f7436d6-bba7-4ea6-a8da-be903f794d7d','net','3Com EtherLink XL 10/100 PCI For Complete PC Management NIC (3C905C-TX)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2cb356a9-1ebe-4db7-9591-5ed31c0ba186','net','3Com EtherLink XL 10/100 PCI TX ??????? (3C905B-TX)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('35eb727c-cc4c-4eb9-b8c6-31ba155b6194','net','3Com EtherLink XL 10/100 PCI TX NIC (3C905B-TX)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('15e05852-be69-475c-b296-f72c6a84f24c','net','3Com EtherLink XL 10/100 PCI TX адаптер (3C905B-TX)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b04a7ef3-0c0f-4dc6-8290-9d0854655efb','net','3Com PCI 3c905B Cyclone 100baseTx',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('396b4bb3-7a8b-4ca4-9b45-74a389684fa2','net','ASUS NX1101 Gigabit Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('47827541-40b3-4f04-a1d6-2fc3875eb255','net','Atheros AR9285 Wireless Network Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d0d25a9b-c4c6-47f1-8ac0-b2978f3eecad','net','Atheros L1 Gigabit Ethernet 10/100/1000Base-T Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2b460a0d-e252-4b89-bbb9-ecb185c71157','net','Atheros L1 Gigabit Ethernet 10/100/1000Base-T Controller - Минипорт планировщика пакетов',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d706bc21-29bf-42d1-a2ba-0edd73b8fad0','net','Attansic L1 Gigabit Ethernet 10/100/1000Base-T Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8f64bbb-0de1-4807-af73-2504420273e1','net','Bluetooth Device (Personal Area Network)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('117bd585-eeec-45df-b806-455ca6c16dd4','net','Bluetooth PAN Network Adapter - Минипорт планировщика пакетов',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d4443d1d-922d-4c08-a568-072308ec5131','net','Broadcom NetXtreme Gigabit Ethernet',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('21bebbe2-6ed8-4aab-a3d5-44acb59488f8','net','CNet PRO200 PCI Fast Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e2c83979-fd0b-4366-be0e-e8664dd426b0','net','D-Link DFE-538TX 10/100 Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('15a15edc-cbfb-40d9-b526-c1a53ae3ea56','net','eth0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1eb80e94-ce74-4742-956f-078e9a61bd6a','net','Intel 8255x-based PCI Ethernet Adapter (10/100)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d1b9d433-bf44-434c-bad6-1cf0e779d5af','net','Intel(R) 82559 Fast Ethernet LAN on Motherboard',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f0a5a3a5-4a09-4796-b05d-dcb3bd1e0563','net','Intel(R) 82566DC Gigabit Network Connection',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d4385a54-17d7-49f3-8984-f63126c0c624','net','Intel(R) 82567LM-3 Gigabit Network Connection',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('de5b2d11-dbea-4938-9485-0303f50255c6','net','Intel(R) 82574L Gigabit Network Connection',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a01a6768-debb-40bb-af37-8ffcbc5bab4e','net','Intel(R) 82575EB Gigabit Network Connection',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a7b501be-bd0a-401b-9535-bff212b6b84c','net','Intel(R) Ethernet Server Adapter I350-T2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e75ddc8e-cb6c-4b64-ae9b-e06d04948ac2','net','Intel(R) Gigabit CT Desktop Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f647bf3f-7839-4b25-bba1-82a5a2aff76c','net','Intel(R) PRO Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('31f72d39-3162-465f-8ca0-877643e47ae3','net','Intel(R) PRO/100 M Network Connection',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('73024ff6-0577-49c1-b864-6b6b38c50230','net','Intel(R) PRO/1000 PL сетевое подключение',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('58805f4d-ef34-4ef6-bac9-10a2a4a07c55','net','Intel(R) PRO/1000 PM сетевое подключение',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('01a4c86b-eb81-4321-858d-c717547d989a','net','NVIDIA nForce 10/100 Mbps Ethernet',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('667f97a7-f554-4ed2-9c18-b395cac81148','net','NVIDIA nForce 10/100/1000 Mbps Ethernet',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9a041a9a-3207-4a84-9724-5fe192b9d7d1','net','NVIDIA nForce MCP Networking Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('67afcd17-44cd-4851-b23b-6eb70f42569b','net','NVIDIA nForce Networking Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('000fe5cc-6808-475d-a3cc-b13a8b241a27','net','NVIDIA nForce Networking Controller - Network Load Balancing Filter Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e599122e-712c-42d7-812c-6c6a40929350','net','NVIDIA nForce Networking Controller - Packet Scheduler Miniport',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b0cbc422-54dd-4290-98c2-83e470665522','net','PPP Adapter.',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e2f8fd92-9c24-4a9c-aa17-1192937da9b5','net','Realtek 8139-series PCI NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41fe7a7f-dbdb-4d0f-874d-5933feb41087','net','Realtek PCIe GBE Family Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('14f89788-1e37-4b48-9351-89805623e28f','net','Realtek RTL8139 Family PCI Fast Ethernet NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('214fe1d7-e563-4aff-be6b-1bbedec0eb85','net','Realtek RTL8139/810x Family Fast Ethernet NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fef400e3-766a-4b09-8b5e-046eb4094cb5','net','Realtek RTL8139/810X Family PCI Fast Ethernet NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('facd0303-bb17-4f46-bfd7-4c3bc12b610b','net','Realtek RTL8168/8111 PCI-E Gigabit Ethernet NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7c371780-06d7-4828-80e8-083c0e87a3d4','net','Realtek RTL8168B/8111B Family PCI-E GBE NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8b8a3af5-4011-41ef-83b2-6dc049936d67','net','Realtek RTL8168C/8111C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c84235cf-3a3d-44e7-b2cb-ec6ee635aa8f','net','Realtek RTL8168D/8111D Family PCI-E GBE NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f4506cab-2f8a-4a14-9540-acb3d1ba0468','net','Realtek RTL8169/8110 Family Gigabit Ethernet NIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2982863a-ff50-49cc-b74b-9c1ebf58396f','net','RSPD:HP Network Team #1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('eaf887c4-45c8-4a55-bfab-b7ec5e2f566b','net','SIMATIC Miniport CP1623 PCIe Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('092bfaa0-ac62-4265-9039-47ef45d62060','net','SiS 900-Based PCI Fast Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('113d9b3e-fa60-4374-824f-1c88f5dcec57','net','SiS 900-Based PCI Fast Ethernet адаптер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ea122b4a-a53e-4dda-b01d-95363e33ad0c','net','SiS NIC SISNIC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c6e02062-aed4-4713-9f16-dccaf8c96c87','net','Unknown',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('378eee6a-4e4f-4ba5-86d1-379e99a0cf14','net','VIA Compatable Fast Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9003791c-105e-4e56-bac1-1989e0d538d9','net','VIA Compatable Fast Ethernet адаптер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7025eb54-0c64-44a7-9ed5-3b5d6abe5ec2','net','VIA PCI 10/100Mb Fast Ethernet адаптер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('64dbdc0e-8430-4336-8182-df62c3a33113','net','VIA Rhine II Fast Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6808e74d-68e8-41fe-bbd8-3a9995958f75','net','VIA VT6105 Rhine III Fast Ethernet Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c62e141f-44d9-4c32-b26a-2a86d4885ff5','net','VMware Virtual Ethernet Adapter for VMnet1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2369d71c-1b81-45b5-9657-c651f159ace1','net','Адаптер Realtek RTL8139(A) PCI Fast Ethernet',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4346166a-c06d-44e5-ad79-ebc76411e6c1','net','Неизвесно',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('53a6d2a7-8926-4960-b6de-2933fc23c7dd','net','Нет',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b4fd54a8-a315-4b97-a4c3-cd29ad1f3544','net','Сетевая карта Realtek RTL8168C(P)/8111C(P) Family PCI-E Gigabit Ethernet NIC (NDIS 6.20)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('430361b1-a070-4993-bcaf-31cf50b59d25','net_dev','Cетевой адаптер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e0331225-31c1-4fae-b0cd-f43e78f60b86','net_dev','Беспроводные устройства',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('926eef5e-e15d-4a93-8425-d2f15be72c16','net_dev','Коммутатор',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('353a4abc-5527-4092-84ad-133ed9c244fd','net_dev','Конвертор',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ff0cf539-0b00-4721-b4a8-51665f8a6495','net_dev','Концентратор',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('381544e7-c394-4667-8717-6e08eb79a2d3','net_dev','Маршрутизатор',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5eba914d-360f-4c16-8fd6-21fbd3cded51','net_dev','Мост',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1c058a91-bbb9-4a4a-b636-c797bc36db34','net_dev','Переключатель',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('22d384d4-2406-4522-8eb9-60056f5c0e10','net_dev','Принт-сервер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a4b7cd79-9478-4d59-98cd-e561077b95a1','net_dev','Репитер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('af6a329b-5660-45b4-a6e3-d7c5b458a1e1','net_dev','Сплиттер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d0a51527-3189-4a51-8937-15eeaba3cc52','net_dev','Трансивер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9b707155-bc1c-462c-bd6f-49f4506cba63','net_dev','Файервол',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('173e9995-9d60-48a7-b73c-20bd9d33ce40','dev_net','3COM 3C16754',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('61f2332d-ffba-4d9a-ad59-3f2011168815','dev_net','D-Link <DES-10024D>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f91e091f-67f1-47fc-b39b-9b25a5fa0322','dev_net','D-Link <DES-1008D>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('27f451d5-a4ec-46a5-8dd1-269f11dd0a7c','dev_net','D-Link <DES-1016D>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4867c810-bf74-4529-8031-087df8071480','dev_net','D-Link <DGS-1008D>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e271afc3-7307-41c2-86a7-59ab1da2c617','dev_net','D-Link <DWL 2100AP>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8d379aed-eefc-47ca-9175-8039e7d8ad25','dev_net','D-Link <DWL-2100AP>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1a8267fe-7373-4e6a-9878-2b418370c44a','dev_net','D-Link <DWL-900AP+>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aebe28a8-cc9e-4cad-aeae-7fa7f6f65def','dev_net','D-Link <DWL2100AP>',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('42d904ee-f3c7-4114-ae94-dfd7bf65d256','dev_net','Surecom EP-808SX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ab7dbb23-5b77-408c-a58c-d776c22fba8b','other','Контейнер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2ea5256b-a309-4044-a296-661ad29f2aa5','other','Корпус',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9f1c2a10-7c4b-4a9e-8f2a-3b6d5e7c9011','other','Ленточная библиотека',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a3d84b20-1e6f-4c7a-b8d9-2f4a6c8e0122','other','Преобразователь интерфейсов',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b7e93c40-2f7a-4d8b-c9ea-3a5b7d9f0133','other','Контроллер',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cea32f3e-db97-4679-af93-ec6111fcd8a7','mb','Abit SL30(T)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e566fc7f-63c6-490e-ad37-569deb558f58','mb','Abit VL6',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1ce804b8-c6eb-4fd7-9555-bfce5548b901','mb','Abit VL6 (1 ISA, 5 PCI, 1 AGP, 1 AMR, 3 DIMM, Audio)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('197c4c18-de6d-4604-88d1-417da7739764','mb','Acorp 6A815E1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('eab78595-b20c-4878-862b-5f25af1fcddb','mb','Albatron PX845E/PX845E Pro/PX845E Pro II/PX845EV1/PX845EV1 Pro',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('39ed73cc-92e7-465a-b21e-595ddadd5d54','mb','ASRock 775VM8',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('23df8a3c-7c6d-4187-bb95-cb214ec47d81','mb','Asus A8N-SLI',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9526b9c4-8b99-41e4-bbfa-ed4ee2cd6f03','mb','Asus A8N-SLI SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('55500e92-76d8-48b7-9db8-1cbd36803cf7','mb','Asus A8N-SLI SE (3 PCI, 1 PCI-E x1, 1 PCI-E x4, 2 PCI-E x16, 4 DDR DIMM, Audio, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b150a0f2-1697-4ccb-a906-f529a5cebfaa','mb','Asus A8N-VM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1ab1dbaa-efb0-45fc-b666-3bb908cdbb79','mb','Asus A8N-VM (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f0325a8a-f969-4001-adf7-96eb4a73b7b3','mb','Asus F3000L Series Notebook',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('461f71b3-f07c-494e-a8ab-3a430d340b2a','mb','Asus K8V-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('df787c94-6436-4b55-8d17-e313122adfaf','mb','Asus K8V-MX (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7aed2123-6ab9-4e39-a68c-192fa835dcef','mb','Asus M2A-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('83ad86d1-6f3e-4367-b104-80c549cf8b40','mb','Asus M2A-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR2 DIMM, Audio, Video, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5f19eaf3-06ec-4d74-8a9d-9c3f45bddea6','mb','Asus M2A-VM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fd144c36-2641-496a-bcc9-377a677ba66c','mb','Asus M2A-VM (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dd34072f-d160-474f-850d-0d6b1718c043','mb','Asus M2N-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2a7ffc11-13b0-4d96-9ca1-684c85818854','mb','Asus M2N-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1f3031b7-6afc-4422-86e3-df6ec25faf03','mb','Asus M2N-MX SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1b814dfb-081b-4d53-8254-8f1f4c43e4aa','mb','Asus M2N-MX SE Plus',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d3e39c03-b9ec-49e7-8f7a-21d3dcbe06bb','mb','Asus M2N68-AM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e3437ba1-32be-436b-a791-cc6316147b5e','mb','Asus M2N8-VMX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4ce6d4c0-725e-4c9e-9a1f-3e43e37aa087','mb','Asus M3A78-CM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c6ae65bc-3d14-4076-a27e-8d2ce797f8e3','mb','Asus M3N78-EM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('eff07c57-de29-4e18-ad8e-71159bc81aab','mb','Asus M3N78-VM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5d306c2b-542c-4b68-b241-33049ea12e28','mb','Asus P4P800-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f69a75e3-5c2b-48d9-9913-70a3addf385e','mb','Asus P4PE-X/SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0f3f4f8c-fc99-43d8-af00-0befaa64057c','mb','Asus P4S800-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5e7518f8-4a35-4962-be27-748293a60a39','mb','Asus P4SP-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('df05f3fe-5cd9-4154-871d-43c784e45baa','mb','Asus P5LD2 SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('db75180b-9f14-4645-bf3f-92e94a7fd953','mb','Asus P5LD2 SE (3 PCI, 2 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8632e91e-3895-4c7b-940c-489066d8a4b7','mb','Asus P5PL2-E',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aa1fcba3-5d63-42a2-8b64-fd480b1c83ad','mb','Asus P5QL-CM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('66560769-cdc1-4c55-af22-795bd46de7de','mb','Asus P5VD2-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bf2df530-6a2c-47b1-93bf-6be437202a35','mb','Asus P5VD2-MX (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR2 DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c452d474-d272-4c07-b9a7-ddff36859775','mb','Asus P5VD2-VM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ff05ed8b-8990-4bd1-9b0b-c68fa9111894','mb','ASUSTeK Computer INC. M2A-VM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('74ed7f67-b850-47de-9afc-3926f3ccd6ca','mb','Chaintech 6OIA3T',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c957c5e6-1538-4745-9e7c-8bbb5c333982','mb','Chaintech 6OJA3T',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c4653754-2505-46f4-98f5-6d22468a96ae','mb','Dell OptiPlex G1 400MTbr+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3dfd9bfa-ca07-44ea-904f-f7ac80f78e89','mb','DFI CS35-TC/TL',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('be75087d-cbd5-4ddd-a6a7-a00607caa6b3','mb','DFI CS35-TC/TL (3 PCI, 1 AGP, 1 CNR, 2 DIMM, Audio, Video)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a13b2154-f490-4e4a-a0fa-6a8602b593bc','mb','ECS 865PE-A v2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6554a360-807f-4e91-834b-632892ca01de','mb','ECS 865PE-A v2 (5 PCI, 1 AGP, 4 DDR DIMM, Audio, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ec08bec8-5f14-4bba-9689-169e5cbd44e0','mb','ECS C51G-M754',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aebd499a-9d38-4438-81a9-ab993f0c484f','mb','ECS C51G-M754 (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f6f7ffed-69da-4e3b-9117-7d0c1989ca14','mb','ECS K8M800-M2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3c933d32-f367-4b57-bef0-e7410d59262c','mb','ECS L4S5MG3/GX+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('66b34574-cc1c-497d-ae65-8d723d84ecf6','mb','ECS L4S5MG3/GX+ (2 PCI, 1 AGP, 1 CNR, 2 DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('194429f8-3100-486b-99ad-09514bd25ccc','mb','ECS N2U400-A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ddf23895-0990-4aeb-aca5-50e7fc7d46da','mb','ECS N2U400-A (5 PCI, 1 AGP, 3 DDR DIMM, Audio)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b8e0c1fb-d140-45df-a801-565f6f3f35c2','mb','Epox EP-4GEM800(I)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b7a64e61-841c-450c-924f-b749cb67683c','mb','Epox EP-8HMMI-A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('888aa443-060b-4369-94f6-73f45ba05109','mb','Epox EP-8HMMI-A (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('164503c9-c1c5-4287-afe0-fc98ff64f6a1','mb','Epox EP-8K9A(I)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('87b70255-3b4a-43d6-953e-36ba4e6eb7db','mb','Epox EP-8KDA7I',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b44291f8-5299-4bf3-8443-aaaea5e4f53c','mb','Epox EP-8KDA7I (5 PCI, 1 AGP, 2 DDR DIMM, Audio, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('be689ef9-29de-4d13-9546-89dccbff68f8','mb','Epox EP-8RDA3+ Pro / 8RDA6+ Pro',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e344fb46-b135-4dd8-9673-e234180153c4','mb','Epox EP-8RDA3+ Pro / 8RDA6+ Pro (6 PCI, 1 AGP, 3 DDR DIMM, Audio, Gigabit LAN, IEEE-1394)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30654147-d1c4-4d5a-bd9e-eaac1a97586f','mb','Epox EP-9NPAJ / 9NPA+ / 9NPA+ Ultra',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('07a00196-60ce-47a0-8e2b-15be621eb43d','mb','Epox EP-9NPAJ / 9NPA+ / 9NPA+ Ultra (3 PCI, 3 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('849e429f-fc09-4aeb-b48d-8bda01c57281','mb','Epox EP-9NPAJ / 9NPA+ Ultra',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b4936235-b6a1-4c5d-abe8-204a605ac562','mb','F3L',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bbff6208-4949-4052-8c82-7e16b7a95ab8','mb','Foxconn 6100K8MA-RS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('65379cd3-7e67-4b30-a8dd-cc6b3f055ac4','mb','Foxconn 6100M2MA Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4ad23f07-7c00-4e3b-b4ad-012effce1ed2','mb','Foxconn 6100M2MA Series (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f9878ae6-d6a2-49bd-97df-7c9040847644','mb','Foxconn 915 Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('972c5b3f-ca39-474c-a51c-a5d2919b54e8','mb','Foxconn 945G7AD/945G7MC/945GC7MC/945GZ7MC/945P7AD/945P7MC/945PL7MC Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e3f116dd-5cbf-49ea-a001-a4ddef6b89f9','mb','Foxconn 945G7AD/945G7MC/945GZ7MC/945P7AD/945P7MC/945PL7MC Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('24d5e93e-9a9f-4638-8294-ab3069cd23ef','mb','G41M-GS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('071a345f-eb9a-4365-b421-1f9ab1831a00','mb','Gigabyte B365 HD3',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('961b45e2-5967-4e6f-915f-72fdf8b2595d','mb','Gigabyte GA-586T2/TX2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('608fba42-704d-467b-9b73-2121ef247626','mb','Gigabyte GA-6IEM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f730fbea-bfc8-4123-b203-24e0dd57dfbb','mb','Gigabyte GA-7NF-RZ(C)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cef5111a-f4df-4bd5-8191-7fa9a0baf08f','mb','Gigabyte GA-7VA',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2677d3cd-6d86-48d6-93cf-33e08cfa09c8','mb','Gigabyte GA-8I845GVM-RZ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('163db091-11c2-46b9-b4f6-3a63d717f5e6','mb','Gigabyte GA-8I865GVMK',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8ab6ab0c-77a5-481f-8fc1-f84142711755','mb','Gigabyte GA-8PE800',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fcefb510-7124-45e8-abc1-a0edf08b0c8b','mb','Gigabyte GA-8S648FX(-L)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2f1f7e4c-4627-4dd0-a554-3d5e222573f2','mb','Gigabyte GA-8SIMLH',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ea62086e-7f2d-4ff4-88d4-d9c90c5bb171','mb','Gigabyte GA-K8N51GMF-9',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('20442329-c45b-4cd9-a3db-a82eadbd7f0f','mb','Gigabyte GA-K8N51GMF-9(-RH)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1d29ead4-111c-476a-ade7-412346965c96','mb','Gigabyte GA-K8N51GMF-9(-RH) (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 4 DDR DIMM, Audio, Video, Gigabit LAN, IEEE-1394)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c11b9de5-618c-4349-8623-cd916d4e87af','mb','Gigabyte GA-K8VT800 v2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c64861b7-0f10-4e86-8b20-53bf0abdb1c3','mb','Gigabyte GA-K8VT800 v2 / K8VT800-RH',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('11784810-7ff2-4f93-a244-7127e44fcd32','mb','Gigabyte GA-K8VT800 v2 / K8VT800-RH (5 PCI, 1 AGP, 3 DDR DIMM, Audio, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b7535e48-09e3-458c-847c-e38de44e96c6','mb','Gigabyte GA-M61PM-S2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b3a2d282-ff35-4b0a-b21d-888e2efd13ff','mb','Gigabyte GA-P55M-UD2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d5b12a73-25ea-4306-afe3-4e9c23d0a0c9','mb','Hewlett-Packard HP Compaq 6000 Pro SFF PC',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8aa5326-6b1f-4445-bced-2908ced5925b','mb','HP ProLiant DL320 G6',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9fa5b5ef-42db-4e5a-8961-0f3ab5022574','mb','HP ProLiant DL360 Gen9',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f00dff79-6e3b-43e8-ab77-ee413e2a5d4e','mb','Intel Clearwater 2 SE7501CW2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('972ab40e-d02f-49fa-ab00-4a05da95a892','mb','Intel Clearwater 2 SE7501CW2 (2 PCI, 3 PCI-X, 4 DIMM, Video, Gigabit LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('34f37cc2-231a-4f3a-bbdf-d388d6e19779','mb','Intel Rock Lake D865PERL',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ac86d6eb-6792-41d7-aaf2-21f24807b512','mb','Intel Rock Lake D865PERL (5 PCI, 1 AGP, 4 DDR DIMM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f6a451f4-e68c-45c5-8abe-d08f13292d27','mb','Intel Rogers City DG965RY',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('25c8d7d0-cfd9-4f20-a233-49eba148722d','mb','Intel Rogers City DG965RY (3 PCI, 3 PCI-E x1, 1 PCI-E x16, 4 DDR2 DIMM, Audio, Video, Gigabit LAN, IEEE-1394)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bb4000fe-9eb1-450e-bc7d-da8d928c9b65','mb','Intel STL2',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('353be217-fa40-4cd1-be23-9092323939cd','mb','Intel Torrey Pines SE7210TP1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f466ae93-2744-45e4-8085-07b3088daf5a','mb','Intel Urbanna S5520UR',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('616c71c0-3d8f-4b79-adfa-c6e607e1cf88','mb','K50C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('12068c2f-1b9f-4ff5-a28b-f3e0874a2240','mb','Kraftway GEG',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5fa3d353-0d38-43aa-88ae-b3b1e36fe274','mb','M2A-MX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4c3f2842-faad-4d98-a3b9-3aec00f60557','mb','M2N-MX SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4064c7be-51b1-42b9-8ed2-c9ed307567c6','mb','M2N-MX SE Plus',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('74ca44d3-32bd-4f8a-8a43-4a0c620d2e22','mb','M3A78',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b73680d6-d2a0-4a5a-9e7d-14eb87808bc8','mb','M3N78-EM',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f036290a-35cd-4cd3-83f4-41a84fc4e1ac','mb','MICRO-STAR',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3b6bda43-32c1-4218-bc09-d3ec924e8146','mb','MS-7242',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('92d6d0ad-1067-4da0-ac77-ebba4a7a65ef','mb','MSI 651M-V (MS-7005 v2.0)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('eae1bcb8-2989-4c7b-8d37-d1892380c3a4','mb','MSI 651M-V (MS-7005 v2.0) (3 PCI, 1 AGP, 2 DDR DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d4fa47c7-803b-4d8a-9d14-17303d401785','mb','MSI 815EM Pro (MS-6315)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7f2071fd-3682-49db-85b5-d86d8cf3d02f','mb','MSI K8MM-V (MS-7142)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f0dd1e08-c06f-4403-9f0d-b2c9f0d32424','mb','MSI K8NGM-V (MS-7228)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8c0d2cc6-5b1e-4033-a62d-15aed52a97a9','mb','MSI K8NGM-V (MS-7228) (2 PCI, 1 PCI-E x1, 1 PCI-E x16, 2 DDR DIMM, Audio, Video, LAN)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3dec1c82-a7f8-4fd5-a842-70bbf96f871d','mb','P5E-VM HDMI',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('111921bd-130d-46f4-94a3-f238bb40d3cd','mb','PCPartner 815AS3/815MS3/815PAS3/815PMS3',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3cd6ba08-4de4-4820-8ed4-471d1699cfcb','mb','Soltek SL-65KIV/KV(B)/67KV',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('25371e22-36a7-4df2-ab79-6224b0fe1701','mb','Supermicro X11DDW-L',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8736638-54d1-4118-9824-aef84983a7e8','mb','Supermicro X7SB4/E',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dd6b7a50-0aa4-4069-8ba9-6e168738e136','mb','TOSHIBA Satellite L20',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e3e48c26-e8c7-4e81-904c-649e41a1240e','mb','X200CA',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b9a02179-ac70-4a76-b90d-27799661241f','mb','Неизвестно',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6d13c210-cdc4-4c56-9834-8701fd84c417','cpu','AMD Athlon(tm) 64 Processor 3000+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d27cde02-51d1-400b-a6b8-8f706c8b8cc7','cpu','AMD Athlon(tm) 64 Processor 3200+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('01124b79-b25a-45ec-a67a-4aaa599dc462','cpu','AMD Athlon(tm) 64 Processor 3800+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('43479908-31c5-4f96-a3b6-143266a5265c','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 3600+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('88b4f12f-b767-40bc-8f44-3b15c76ef5f9','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 3800+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('252ae632-2949-4513-b56e-6006b2b3b835','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 4000+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('41f52b7d-bb3f-40b6-89a5-e3572d3a7ca5','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 4200+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1a70911e-11b0-4bf2-bef6-dda666ecbc21','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 4400+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2e27aa43-f44a-430e-8b30-0700c43be17c','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 4800+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('17ae19a6-c57b-4129-9f7e-a35909643212','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 5200+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4f08cd58-633c-4f12-b3db-cdc45d74baac','cpu','AMD Athlon(tm) 64 X2 Dual Core Processor 6000+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2b8fdaab-be7e-4a57-bfd2-2458f182a909','cpu','AMD Athlon(tm) XP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('21321556-7395-402e-8e0e-129c7545ce95','cpu','AMD Phenom(tm) 8450 Triple-Core Processor',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0f67f59b-1cc2-44cd-b8bd-0a45f162c9cc','cpu','AMD Phenom(tm) 8650 Triple-Core Processor',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('547d5eb3-2a0c-4292-a710-55b097f89dac','cpu','AMD Sempron',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4c55ca6b-a41a-4ffd-b23f-aa89b070f441','cpu','AMD Sempron(tm)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4710a8c9-878a-4f40-ae60-10e376d1c3a0','cpu','AMD Sempron(tm) Processor 2600+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4f0c5912-480d-4051-924a-04443a4068a9','cpu','AMD Sempron(tm) Processor 2800+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3b5a8cba-372b-42a8-acc6-7d4bf1a4c769','cpu','AMD Sempron(tm) Processor 3000+',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2c470c77-cc4b-4736-88df-df74c74a18fe','cpu','C1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a5d8e20f-1269-4afe-a908-31b961be27eb','cpu','CELERON(TM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bce59ed9-bd64-4483-af70-e730b1f80952','cpu','Intel Celeron(R)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b056de71-eb3f-4ef3-8779-0573efa4191f','cpu','Intel Celeron(TM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('168fd8a5-0b24-481f-8027-fa97576fd969','cpu','Intel Celeron, 733 MHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('75cd0353-1649-4ff6-973e-7cf253a2fa7a','cpu','Intel Celeron-A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0802e365-13c4-4ae2-938b-5200e9b650c8','cpu','Intel Celeron-A, 400 MHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d1f2e3d2-b5dc-4ce4-9cfd-5923d5a4180d','cpu','Intel Pentium III',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('add40374-bf28-46ec-bdf1-447617d88ef5','cpu','Intel Pentium(R) 4',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('74ba12ff-c830-40d9-b37b-54691284149f','cpu','Intel(R) Celeron(R)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1a372278-c30b-4174-8ff5-692707b363a6','cpu','Intel(R) Celeron(R) CPU',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e5e6acca-7c02-47ef-9586-48aa35c6152f','cpu','Intel(R) Celeron(R) CPU 1007U @ 1.50GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('104b61e0-d4c6-4f96-9edd-ee8109ac26ee','cpu','Intel(R) Celeron(R) CPU 2.66GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a54d6b68-a74b-4823-a7bf-ebb19e67ac10','cpu','Intel(R) Celeron(R) CPU 2.80GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('813f7cc3-37d3-4d9e-8667-0fe9da64540c','cpu','Intel(R) Celeron(R) CPU E3200 @ 2.40GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('06b8985e-f7e0-43a7-92ca-f2a52a8dea3a','cpu','Intel(R) Celeron(R) D CPU 220 @ 1.20GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ccce2da1-1e7b-4055-90f2-be708635ab98','cpu','Intel(R) Celeron(R) D CPU 3.06GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a51b2bfc-32f6-4f9c-ad4e-bb629253743b','cpu','Intel(R) Celeron(R) D CPU 3.33GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8117bc3f-4e50-404b-8ddf-1286283982e8','cpu','Intel(R) Core(TM) i3 CPU',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1e3b0e3c-8bbd-4237-85e9-7bc249615645','cpu','Intel(R) Core(TM) i5-9400 CPU @ 2.90GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('afa5a717-5a25-4f8b-869f-74d85794227d','cpu','Intel(R) Core(TM)2 Quad CPU Q8400 @ 2.66GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('857c82af-3b99-43f8-91a6-99ed8a34f667','cpu','Intel(R) Core(TM)2 Quad CPU Q9400 @ 2.66GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('308b5b05-7a6d-4996-b829-9bf29d1f9563','cpu','Intel(R) Pentium(R) 4 CPU',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1ab195cd-c9d8-4e19-9d37-389905211540','cpu','Intel(R) Pentium(R) 4 CPU 2.80GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('23b7d2e4-1657-42c1-bec4-ef41f014cf8c','cpu','Intel(R) Pentium(R) 4 CPU 3.00GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f5a25f9c-58b0-42ba-9060-fd242452ddab','cpu','Intel(R) Pentium(R) 4 processor',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ed7ac945-eb92-4fe7-b379-31af59429584','cpu','Intel(R) Pentium(R) D CPU 2.66GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0dda91b2-93d4-4536-b6e1-2dccaa847fd2','cpu','Intel(R) Pentium(R) Dual CPU T2390 @ 1.86GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8aa6b46-4329-472a-953d-abf108fd93d0','cpu','Intel(R) Pentium(R) III processor',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('170a886a-5770-4d81-b7d1-34b566bd8b9b','cpu','Intel(R) Pentium(R) M processor 1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6930d0ee-9ee8-44b1-ae26-4dd047887121','cpu','Intel(R) Xeon(R) CPU E5-2630 v3 @ 2.40GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a2b6a939-e41c-47e0-af74-0510d7d33576','cpu','Intel(R) Xeon(R) CPU E5504 @ 2.00GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aaa653ed-2325-4d81-bd68-d7ea52fb8d3f','cpu','Intel(R) Xeon(R) CPU E5506 @ 2.13GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f6a91a9f-1508-4242-946e-5e95f3df7668','cpu','Intel(R) Xeon(R) CPU E5630 @ 2.53GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aba5e2cc-0359-4b2c-a41b-5b12d1fe3b0a','cpu','Intel(R) Xeon(R) Silver 4110 CPU @ 2.10GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4ef7bcd3-6821-4a21-a760-f51fd4fa363d','cpu','Intel(R) Xeon(TM) Processor 2.80GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8148c8b-27f5-45e8-87c8-77966725e417','cpu','Null',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a80d8c06-42c4-4533-954e-5bc4f8229800','cpu','Pentium',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('cb679c7b-290c-48ee-9cda-2ac5653fbbd9','cpu','PENTIUM III',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('245501c9-2011-42a7-aed3-d6232de51330','cpu','Pentium(R) Dual-Core CPU E6300 @ 2.80GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2b364fd5-50ac-4da0-99fe-b4dc7a943fad','cpu','Pentium(R) Dual-Core CPU E6500 @ 2.93GHz',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fd5d232e-6b22-4e01-8a45-ec3d87ee19a5','cpu','Pentium-IV',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b42c29e4-0ffe-4c1c-81c7-b55c4d2be005','hdd','FUJITSU MBA3147RC SCSI Disk Device (147 ГБ, 15000 RPM, Serial Attached SCSI)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4d21fbf7-48e4-4e7a-a985-9ed4e91270c9','hdd','FUJITSU MHV2040BH',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d5fd5e9a-bd75-437d-85c5-b40f4fc4f70a','hdd','FUJITSU MPE3064AT',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a6951bfc-96b1-47ef-aaf4-181ac77e2ccf','hdd','FUJITSU MPE3084AE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('37150db2-e95f-44c3-994f-5c4fed272d5e','hdd','FUJITSU MPG3204AH E',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('477103d0-8310-4055-9836-5f6b8e1a481b','hdd','GB0160EAPRR SCSI Disk Device (149 ГБ)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1480dab0-de77-47a0-9f3c-99574cdaed89','hdd','GENERIC IDE DISK TYPE47',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('728f44cb-081d-4e03-b8c4-d41ed36f0181','hdd','GENERIC IDE DISK TYPE55',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2dfc9b81-f42e-4f79-b86d-b81cb0ef3d6c','hdd','HDS728080PLA380',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('74156c13-e916-4016-a3cd-f8723e653c95','hdd','HGST HUS722T1TALA604',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('76d52493-eb33-4134-ae76-4bf047a5bdd3','hdd','HGST HUS722T1TALA604 (1 ТБ, 7200 RPM, SATA-III)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('824e452e-a0bc-4a02-8e4e-c401f32b5048','hdd','HP LOGICAL VOLUME SCSI Disk Device (558 ГБ)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('55d95d1d-0fe6-418f-a632-8a32e28a25bc','hdd','IFT A12E-G2121-2 SCSI Disk Device (1862 ГБ)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('052a3545-90b8-4e14-94ed-ee7f825a2b9a','hdd','Intel Raid 1 Volume SCSI Disk Device (884 ГБ)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('878567af-9acd-4977-9331-b3da386b12e4','hdd','Maxtor 2B010H1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9e5ed309-1892-4b85-b7a6-57a09002fa06','hdd','Maxtor 2B010H1 (10 Гб, 5400 RPM, Ultra-ATA/100)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0c3f472d-5e8f-4eaf-9e72-c701772c2e09','hdd','Maxtor 2B020H1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('52669f97-83c3-4d35-a2e9-e8440ca27cb2','hdd','Maxtor 2R010H1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('56af7955-d6da-43a3-aceb-cb93acb19ae2','hdd','Maxtor 6E020L0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('099d4546-0d65-439d-b905-331381bc19f6','hdd','Maxtor 6E030L0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0c8a522e-d4e2-4816-b0bb-7fa41b390fa2','hdd','Maxtor 6E040L0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6d21a4e8-e4fb-49a8-8955-9e8fdd214912','hdd','MAXTOR 6L020J1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('84c1f0d1-91c3-4801-8990-00b9a9b65d08','hdd','MAXTOR STM3160811AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('76fd5329-78b9-4292-88b2-20f7bb6e735a','hdd','MAXTOR STM3500320AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('50df9bc9-e9ef-4f84-8480-09744bb519b6','hdd','MAXTOR STM380815AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6f8c702b-5391-4132-8d3f-1ef3122a9db1','hdd','MEGARAID LD 0 MEGARAID SCSI Disk Device (34 Гб)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5b53a809-2ff0-4915-a69a-cd7f02af5607','hdd','r1 (233 ГБ, IDE)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f4a2781f-4098-43e1-a6a7-57d45a0c8b22','hdd','SAMSUNG HD080HJ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ad7b6266-c942-4df9-9718-01024768db4a','hdd','SAMSUNG HD160HJ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('402a4717-37d4-428d-ab24-33ddfc6761ba','hdd','SAMSUNG HD321HJ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4ee85c31-9e15-4883-a3e9-50bbd58b3ce6','hdd','SAMSUNG HD322HJ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a1b07abd-ebfa-4415-b6a8-1694bdd6c73f','hdd','SAMSUNG SP0401N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('09555f49-2042-4dc1-a31f-8896b217a28e','hdd','SAMSUNG SP0411N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6f8c2487-12ef-4af0-9a86-b79dc4d3a3eb','hdd','SAMSUNG SP0802N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('17f95c99-64dc-49e9-a877-c90094720d52','hdd','SAMSUNG SP0822N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a894fc5d-85f9-4929-949a-ddc02f05b1fb','hdd','SAMSUNG SP0842N',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8c2c3df8-1e7b-4dc4-a3fc-393d40f9b13f','hdd','SAMSUNG SP2504C',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f9574bac-389f-4b04-ab13-c15e4038419a','hdd','SAMSUNG SV1021H',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c511c3c1-0a79-4f32-a103-87445cb973c5','hdd','SEAGATE ST3146356SS SCSI Disk Device (146 ГБ, 15000 RPM, Serial Attached SCSI)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5a055c0a-65e9-4cbb-b63d-507030d36b47','hdd','SEAGATE ST3146755SS SCSI Disk Device (136 ГБ)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4248d235-8126-43bd-b533-5b1edafa1165','hdd','SEAGATE ST336607LW',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9d175701-3ad7-4c69-bc04-39bbfce2e3dc','hdd','SEAGATE ST336607LW SCSI Disk Device (36 Гб, 10000 RPM, Ultra320 SCSI)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('13517f2e-63aa-4866-b345-3dfef988b26f','hdd','ST3120022A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7e194603-528a-4952-852b-1c09cb38f808','hdd','ST3120026A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2fa0778a-337a-4453-bfd9-1dc83c2214a7','hdd','ST3120026AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('aa5bc3c8-814e-481f-947b-cff357c74f29','hdd','ST3120813AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e485542d-e2f7-49fd-889c-3aa0dcf40ad8','hdd','ST3120827AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8e96ea76-9a6d-4a7d-bd19-682b4e692cdb','hdd','ST3160811AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bbd76f08-bc86-4d5c-b918-d658eb52cfe3','hdd','ST3160813AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('755ac639-bff2-419d-a9a5-b656b74e41a1','hdd','ST3160815AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('93d6f99c-bc12-47c0-9b26-dc91568554a4','hdd','ST3160815SV',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a13e9e35-564b-415a-a671-b18638a38f97','hdd','ST320011A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f01afd57-92a8-4804-b48c-4a68ff08fc99','hdd','ST3200826AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7f30802d-58d4-496d-a951-007460cc5eb1','hdd','ST3200827AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e36e5841-0038-4ce2-ab1b-2fe1e6f1ef16','hdd','ST320410A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('eb7808d8-131a-46a3-9bce-18a6f0a4dcb7','hdd','ST320413A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c680402e-2c62-4ece-b96c-ff29c2705237','hdd','ST3250410AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c8f92314-9ba4-4420-a584-30f7fc7203aa','hdd','ST3320418AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1adc8c25-cb24-4eaf-818b-c9a72a0b2bbe','hdd','ST3320613AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('93d36dc3-a73c-42a3-82a0-8e9c570e2550','hdd','ST340014A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f96a9170-69e4-44a9-943d-e16ae33f9ffa','hdd','ST340016A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('abc310bf-4401-420f-a906-16afc996114c','hdd','ST3500320AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e0be1037-34f1-4e01-a4ca-8ee8017cd0d3','hdd','ST3500410AS ATA Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3d47eda0-cbc0-4cb1-81c0-b7e8810d636a','hdd','ST3500418AS ATA Device (500 ГБ, 7200 RPM, SATA-II)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('983cfbf6-c842-4921-8ee2-4e8c0b45e313','hdd','ST360015A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ef650251-41d8-4b3e-b79f-3a9d8483ed7f','hdd','ST3750528AS ATA Device',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0dfa2c94-8377-4e6f-9e9f-bb585c3a0a4d','hdd','ST380011A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('12a773f3-724f-44b3-9965-6f2f8e819c72','hdd','ST3802110A',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('049a06e6-9395-4dc3-815d-88a14c2fec40','hdd','ST3808110AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d90f3d7f-c4e9-4073-8f37-09f12fc7bc85','hdd','ST380811AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('926f0147-601a-4be2-86df-27306f8dfb22','hdd','ST380815AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5f52d056-1ae3-4e5d-8325-f1a782e7f6d7','hdd','ST500DM002-1BD142 (500 ГБ, 7200 RPM, SATA-III)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b815b3c1-2eb1-448d-b949-203a62422b33','hdd','ST9250315AS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d2b2fd71-8da7-4b97-8a6a-ff27f2ab6b21','hdd','TSSTcorp CDDVDW SH-S223F',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ba601f90-33af-4aec-b939-0f31a5a8203a','hdd','WDC WD1003FZEX-00MK2A0 (1 ТБ, 7200 RPM, SATA-III)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('20365997-26ca-4a4f-bc50-55fc6ba25713','hdd','WDC WD10EZEX-08WN4A0 (1 ТБ, 7200 RPM, SATA-III)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('93d4a743-635d-4a54-b26c-3ed94a76f04a','hdd','WDC WD1200JS-00MHB1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4c32d969-4519-471f-8852-824c609c8e4f','hdd','WDC WD1600AAJS-61M0A0 (160 ГБ, 7200 RPM, SATA-II)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('500b2a96-071f-4b05-93e1-7712e2e52e22','hdd','WDC WD1600AVJS-63WNA0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a82caeaa-b1a1-4df5-bfe6-e1937058492f','hdd','WDC WD1600BEVT-22ZCT0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a7798c06-08e4-4c3f-8948-a56b4329a52f','hdd','WDC WD2500JS-22NCB1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c3feccaa-dec7-45e9-8701-24cd1b84997e','hdd','WDC WD2502ABYS-02B7A0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('110cac05-ee1d-4c44-a1af-9160e27c6ad3','hdd','WDC WD400BB-00GFA0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('74a17bab-485b-4a90-a54a-aa6e208ed033','hdd','WDC WD400BB-00JHA0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a9fe5da1-6b87-43f0-a1f3-5cca4bb03e8f','hdd','WDC WD5002ABYS-02B1B0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fd2e3bd1-4a24-45b7-81d6-68e93d08cbfa','hdd','WDC WD800BB-00JHC0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f3b53e5e-abc2-4b64-a41f-c8bf12ab38fa','hdd','WDC WD800BB-00JKA0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fe86112c-f285-4bf8-8888-efd3f23903df','hdd','WDC WD800BB-08JHC0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('03174130-867c-4e10-96fd-2ecda3f0be96','hdd','WDC WD800JD-19MSA1',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0bf826a5-6a73-42d6-9211-b43f840799e5','hdd','Wine Disk Drive',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('95f54676-f7e7-4c5b-a2d7-bec74d409d22','ram','1 ГБ (2 ranks, 8 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8afa7230-dd11-4b88-a0d3-31698471a1ab','ram','1 Гб (1 rank, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d51e22f6-7db6-4ceb-a5b3-f347c810f830','ram','1 Гб (1 rank, 8 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c105766d-3564-4ae9-8b91-e775538b3210','ram','1 Гб (2 ranks, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6cbd0529-0201-4cc5-b6e2-4113f6fc4fca','ram','1024 Мб (1 rank, 8 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dfa9ae1d-e1fb-4e38-aa11-28e79348bec7','ram','1024 Мб (2 ranks, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9a43bcb6-40e0-43fe-be20-0c3228626692','ram','128 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ece64faf-86b5-48d7-bb7b-e8081c0ee4d7','ram','128 Мб (1 rank, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('22d62af3-8da4-47bd-a211-81c81f98e72c','ram','128 Мб (1 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7e66a18d-3a65-4213-8ed4-766c9a5fa694','ram','16 ГБ (2 ranks, 16 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('484bbb04-a490-4f9f-aaf0-1cf5bd118412','ram','2 Гб (2 ranks, 8 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d705e456-6eae-4d96-a4b2-65581962b7d7','ram','253 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2452aa95-0f42-4ded-808c-68885f0cf101','ram','256 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b977001e-81b7-40cd-8c5d-54cc3393e209','ram','256 Мб (1 rank, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('99a8f976-69d4-49f6-93b8-b99617a4039d','ram','256 Мб (1 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e305b5c8-8ce2-4648-b69f-b9940d9cdf73','ram','256 Мб (2 ranks, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e6de0ac4-8619-4ddc-9279-e61fe600771a','ram','256 Мб (2 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dd439a08-a31c-47ef-a0b3-e05abd77281b','ram','256 Мб (SDRAM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0ae9d9c9-1171-4eb5-aac4-f475376a31a7','ram','32 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('611ddc49-df0e-4c7e-ad44-d6caa9146d8c','ram','32 Мб (1 rank, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('947d1734-6dfe-408d-a35e-fc80f260f1d6','ram','32 Мб (1 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d1fb26f5-7a86-4a96-9ff8-14a70fadb6c9','ram','4 ГБ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f8155c26-cdfd-490d-b4b8-161096ed1a01','ram','4 ГБ (1 rank, 8 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('053fc6d7-f769-4084-a38c-d231e6975860','ram','448 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6d16a3ec-2b5e-4c1e-a448-906deea52c82','ram','448 Мб (DDR2 SDRAM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e92b65b1-45b3-48ab-9b8a-35b31e70cfc3','ram','480 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('08d5cad2-74a7-4d99-998c-277302e08b8b','ram','512 Mb',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f9734fc2-82da-46e5-896d-407f952ded5b','ram','512 Мб (1 rank, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ef325a5e-dd1b-4137-b2c3-746e5ff028e0','ram','512 Мб (1 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dd9569e4-a045-463b-9003-f5ce8822f5de','ram','512 Мб (2 ranks, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3bf48d33-1734-4883-9edd-ab7d109ef8f5','ram','512 Мб (2 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a8fb9b0b-e2d3-42ec-85c3-f4e14bdd75a0','ram','64 Мб',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0a3cc99f-4d57-4e2a-a6f0-86162caf2027','ram','64 Мб (1 rank, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bc87b9dd-283c-4ce4-a1a1-4d7e1c990862','ram','64 Мб (1 rows, 4 banks)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('de02d3fc-88ce-4805-a5be-35651fbb14f4','ram','8 ГБ',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b4bec164-4707-40f8-b079-4600333736ab','svga','()',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('9c017e51-2518-4b6a-b873-8d155eeb5c46','svga','ASPEED Graphics Family(WDDM)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d40d2e40-b246-422d-90b1-e2118f07ad9d','svga','ATI ES1000',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('80596e1f-3059-45fc-bbea-48dfc14bb292','svga','ATI Radeon  HD310',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0f62f4f2-cb8f-4975-b350-20dba149a3e9','svga','ATI Radeon X1200 Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('573d24d1-dfce-4feb-81ce-2256599776cb','svga','ATI Radeon Xpress 1250',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('921cc16e-b134-43e8-8d20-df9db009997a','svga','ATI RADEON XPRESS 200 Series',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4d0dcb7e-1dca-4d25-a114-fd1fc03c75c2','svga','ATI RAGE Mobility',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d2ea4181-db63-4fe2-b845-53cb450bed08','svga','ATI RS690',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2162179c-de05-4296-ad28-0ef871193406','svga','ATI Technologies Inc. 3D RAGE IIC PCI',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3ea63dce-94c2-4ae5-8851-9a2ec870203a','svga','ATI Technologies Inc. RAGE P/M Mobility AGP 2X',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('418c8696-db66-4621-ad7b-8a6bb10c0e13','svga','ATI Technologies Inc. RAGE XL AGP 2X',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6a49c017-ceba-4bcc-ae8f-fb18ecbf2afc','svga','ATI Technologies, Inc. 3D RAGE PRO AGP 2X',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e7168496-a884-4a2b-bf01-c9df493f354c','svga','ATI Technologies, Inc. RAGE XL PCI',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('76206a05-0a47-41d9-af43-556d90f40bca','svga','GeForce FX 5200',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c4cbe8f2-f704-4575-a54c-b4c35f58cb52','svga','GeForce4 MX 440 with AGP8X',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('00b7f9b3-3db6-4c0c-9475-0c9c9f81fdea','svga','Intel(r) 82815 Graphics Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3de0e469-86f5-416e-8b4c-08d599a45d42','svga','Intel(R) 82815 Graphics Controller (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e73e2d87-edda-44b6-ae79-ee3a420f9fb5','svga','Intel(R) 82845G Graphics Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dd2741f9-90ac-4e2b-8fa1-56de8de33e50','svga','Intel(R) 82845G/GL/GE/PE/GV Graphics Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('83373487-8bbe-4c30-817b-a90bf22b474d','svga','Intel(R) 82865G Graphics Controller',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('74f23b1d-91a5-4f3a-ba92-db31654b64a0','svga','Intel(R) 82915G/GV/910GL Express Chipset Family',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c1b2afba-27cc-4901-9793-86d3217e8d74','svga','Intel(R) 82945G Express Chipset Family',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('750f31bc-1548-42fe-977f-6120a6695009','svga','Intel(R) G35 Express Chipset Family',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('135057c0-e7ac-4df3-b95a-a6f64c2fdd78','svga','Intel(R) G41 Express Chipset',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('0d8c68f9-7c3f-45ee-aadf-d81235adb8a4','svga','Intel(R) G45/G43 Express Chipset',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('8755687c-75bf-41ee-b091-b401f92289ad','svga','Intel(R) HD Graphics 4000',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dd582484-2c62-4b50-a5af-dfa81fb261d1','svga','Intel(R) Q45/Q43 Express Chipset',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('6e0ac0cb-fb24-44b0-9f2d-4cb9dee91d42','svga','Matrox G200eh (HP) WDDM 2.0',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('d6580353-df4f-42ef-899e-d228b38df1a3','svga','Matrox Graphics G200e (ServerEngines)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a1b77907-4ed6-42c5-b827-5e01b70dfc8c','svga','Matrox Graphics G200eW (Nuvoton)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1325eb1d-4f08-43b2-bdb5-22451cd0d9a5','svga','Mobile Intel(R) 915GM/GMS,910GML Express Chipset Family',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a9d8d7d5-6ee1-48a0-b7fa-0d2e71165ac1','svga','Mobile Intel(R) 965 Express Chipset Family',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('19bc3513-d261-4d6a-80d9-8faebd8096cf','svga','NVIDIA GeForce 6100',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('de315ac3-9932-4d5a-aba6-0874d7fcce52','svga','NVIDIA GeForce 6100 nForce 405',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('35c7d705-a76a-41da-acea-5dea6e0cb672','svga','NVIDIA GeForce 6100 nForce 430',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('dde71061-96c2-495f-ac33-23ed28f23fec','svga','NVIDIA GeForce 6150SE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('905b5cd3-5460-4bef-bdba-a5d035ec4c02','svga','NVIDIA GeForce 6150SE nForce 430',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('770d06fb-b2ea-47ef-aa0d-0c3e39a5168f','svga','NVIDIA GeForce 6600 GT',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('660f6a9c-a22c-4c01-8db6-07f2dd558579','svga','NVIDIA GeForce 6600 LE',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('84af275d-5ace-4eb4-8f11-8c72a0697b13','svga','NVIDIA GeForce 7050 PV / NVIDIA nForce 630a',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c3b24057-8378-4582-9706-0861d8e1393b','svga','NVIDIA GeForce 7300 GS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('1bbf65a6-4d71-4f3a-9fec-baa017bbaf0d','svga','NVIDIA GeForce 8200',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a5075a57-a36d-4c73-8d4f-552442da4010','svga','NVIDIA GeForce 8300',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('3c0d4e3e-5b09-4cd8-a10d-9f864fb35664','svga','nVIDIA GeForce 8400 GS',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('5a426485-a17a-4ce2-8b60-afa59bceb533','svga','NVIDIA GeForce 9600 GT',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('acec57fb-75fe-4f33-82f2-290fb2087b3c','svga','NVIDIA GeForce FX 5200',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('30282edc-d4f9-4678-a0b9-72a2a6d605ee','svga','NVIDIA GeForce FX 5200 (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('89abe98b-917d-4da5-b071-ba06d02d80ef','svga','NVIDIA GeForce FX 5500',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('da4e7ad8-f46f-4563-b315-7adf7b4e4565','svga','NVIDIA GeForce2 MX 100/200',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ec724eb6-07af-4074-a29a-eaf3c112f30d','svga','NVIDIA GeForce2 MX/MX 400',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('58188423-4148-4253-a31c-7cfcb3b802a6','svga','NVIDIA GeForce2 MX/MX 400 (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a5605df7-1360-4435-a5ab-a5b774a8266a','svga','NVIDIA GeForce4 MX 4000',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8db5e44-6a5b-41ad-afd1-78b4a7852d51','svga','NVIDIA GeForce4 MX 440 with AGP8X',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('19576a8c-49ee-4fc8-b716-f63b85703f68','svga','NVIDIA Quadro FX 380',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('770da54a-e671-4610-8a58-b286e2a0e588','svga','NVIDIA RIVA TNT',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('842d9edb-e99a-40c6-80f7-2db34dcd0ef2','svga','NVIDIA RIVA TNT (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('96eebce6-6d2b-479f-8600-1b4dc690350a','svga','NVIDIA RIVA TNT2 Model 64/Model 64 Pro',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c076d309-3f1a-458c-b59b-dc571e29c6b4','svga','NVIDIA RIVA TNT2 Model 64/Model 64 Pro (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('246c2b0f-847f-43ad-a549-16ef4f54280a','svga','NVIDIA RIVA TNT2/TNT2 Pro',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7b53a4ea-fbaf-4432-ab66-2aeadc9f4713','svga','NVIDIA RIVA TNT2/TNT2 Pro (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c8d718d8-1fee-4a13-8e3c-45b2ae0558a6','svga','NVIDIA Vanta/Vanta LT (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fa64af4e-21ed-4f6f-bc5d-f8d34e3c625d','svga','Quadro P620',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2b0e64f0-851a-46e5-b5b7-4b8b81a82755','svga','RADEON 9200 PRO Family (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('48ca30f2-2935-4cf2-954e-85cb6c910fb6','svga','RADEON 9250 - Secondary',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b2be10cf-0300-4484-999c-61847febb96a','svga','RADEON 9550 Secondary',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('bdd94ad9-93f0-455f-8270-3b0b202a6e48','svga','Radeon X1300 Series Secondary',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2fe1cd14-7571-4a0e-bc2d-0462e7e7567f','svga','RAGE XL PCI',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('2e015b57-62e2-487f-b196-92d4a5d0b3f9','svga','RAGE XL PCI Family (Microsoft Corporation)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('e8aea966-146b-413e-a29d-1e2865c2d619','svga','S3 Graphics Inc. Savage4',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('576dcbe8-0539-4ad3-ac88-8ed049bee9e9','svga','S3 Trio64V2-DX/GX (775/785)',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7552f8e0-c5e8-4b9d-9b14-7317fe93acc5','svga','SAPPHIRE RADEON 9250',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('66283781-003b-4fdf-bbe9-49f6c3473aeb','svga','SiS 5598/6326',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('7089f37d-eb7a-4e80-ba50-8a178601d2de','svga','SiS 650_651_M650_740',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('b4c06f1d-3fb8-4459-851f-04eb1fc9f276','svga','SiS 650_651_M650_M652_740',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('704fece4-d004-4aa4-ac8e-b35a55f99270','svga','SiS 651',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fffd7aaa-7e74-41c6-9208-94b3c97af0f0','svga','SiS 651_661FX_741_760_760GX_M661FX_M661MX_M741_M760_M760GX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('c3bde61a-2bd9-47b8-9453-20566c0a5265','svga','SiS 651_661FX_741_760_M661FX_M661MX_M741_M760',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('fbcb5609-8e81-480a-ab4d-aaa2e6e65632','svga','SiS 661FX',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('a3e8c757-417f-425b-b42b-b2858d45df4c','svga','SiS Mirage 3 Graphics',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('4c5db261-ab85-427d-8c91-85765e4adca6','svga','SiS Mirage Graphics',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('48930499-0cc3-432e-b34a-bd904ee50291','svga','Standard VGA Graphics Adapter',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('61da3e67-fd64-4496-9e08-ffcdcb4b4bf1','svga','VGA',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('ddee9c8d-1d6c-4b58-b50d-a82787cc086c','svga','VIA Chrome9 HC IGP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('291ac51c-7266-4a95-ad2f-8455799f8daf','svga','VIA/S3G UniChrome Pro IGP',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);
INSERT OR IGNORE INTO "dictionaries" VALUES('f1b5cd68-11d7-41a6-8db8-e3faec35688d','svga','VIA/S3G UniChromeII Graphics',NULL,NULL,NULL,NULL,NULL,0,'2026-12-05 05:11:33',NULL,0);

-- document_templates: 10 строк
INSERT OR IGNORE INTO "document_templates" VALUES('00cd573f-0a3c-4380-82b6-35061a4578ae','passport','Паспорт компьютера','<h1>Паспорт оборудования</h1><p>{{type}} {{model}}</p>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('febd17b6-1455-4b0b-ae6b-2362dee01d01','act_commission','Акт ввода в эксплуатацию','<h1>Акт ввода в эксплуатацию № {{number}}</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('bc19ea04-35e6-41fc-9c3e-82240907dd2f','act_writeoff','Акт списания','<h1>Акт списания № {{number}}</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('e598a51f-68a4-43f0-b334-da63d4706c04','requirement','Требование-накладная','<h1>Требование-накладная № {{number}}</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('6c7e89f7-110c-4e04-8997-6d88918a8636','repair_request','Акт-заявка на ремонт','<h1>Акт-заявка № {{number}}</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('bc902369-adcb-4e50-aca9-af81f1b98633','repair_order','Наряд на выполнение работ','<h1>Наряд № {{number}}</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('1293d261-eb30-4d03-b570-9ba49b49d7f8','receipt','Расписка','<h1>Расписка</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('34119433-ed4d-453e-aa02-1dd9afdb3561','pass','Материальный пропуск','<h1>Материальный пропуск № {{number}}</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('cb544d3c-de71-4b5d-a650-f03662e4f178','inventory_act','Инвентаризационная опись','<h1>Инвентаризационная опись</h1>',1,'2026-12-05 05:11:33');
INSERT OR IGNORE INTO "document_templates" VALUES('9843da5c-4bd4-4ef9-8920-2aedaf0b2432','label','Инвентарная этикетка','<div class="label"><b>{{inventory_number}}</b><br>{{model}}</div>',1,'2026-12-05 05:11:33');

-- zi_manufacturers: 34 строк
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(1,'Intel');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(2,'AMD');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(3,'ASUS');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(4,'Gigabyte');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(5,'MSI');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(6,'ASRock');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(7,'Seagate');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(8,'Western Digital');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(9,'Toshiba');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(10,'Hitachi');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(11,'Kingston');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(12,'Crucial');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(13,'Samsung');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(14,'Corsair');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(15,'ADATA');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(16,'Thermaltake');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(17,'Cooler Master');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(18,'Deepcool');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(19,'Noctua');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(20,'Acer');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(21,'Dell');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(22,'HP');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(23,'Lenovo');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(24,'BenQ');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(25,'Logitech');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(26,'Microsoft');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(27,'Razer');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(28,'SteelSeries');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(29,'D-Link');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(30,'TP-Link');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(31,'Cisco');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(32,'Synology');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(33,'QNAP');
INSERT OR IGNORE INTO "zi_manufacturers" VALUES(34,'Не указан');

-- zi_material_types: 22 строк
INSERT OR IGNORE INTO "zi_material_types" VALUES(1,'Блок питания');
INSERT OR IGNORE INTO "zi_material_types" VALUES(2,'Жесткий диск');
INSERT OR IGNORE INTO "zi_material_types" VALUES(3,'SSD накопитель');
INSERT OR IGNORE INTO "zi_material_types" VALUES(4,'Оперативная память');
INSERT OR IGNORE INTO "zi_material_types" VALUES(5,'Материнская плата');
INSERT OR IGNORE INTO "zi_material_types" VALUES(6,'Процессор');
INSERT OR IGNORE INTO "zi_material_types" VALUES(7,'Видеокарта');
INSERT OR IGNORE INTO "zi_material_types" VALUES(8,'Кулер');
INSERT OR IGNORE INTO "zi_material_types" VALUES(9,'Корпус');
INSERT OR IGNORE INTO "zi_material_types" VALUES(10,'Монитор');
INSERT OR IGNORE INTO "zi_material_types" VALUES(11,'Клавиатура');
INSERT OR IGNORE INTO "zi_material_types" VALUES(12,'Мышь');
INSERT OR IGNORE INTO "zi_material_types" VALUES(13,'Сетевая карта');
INSERT OR IGNORE INTO "zi_material_types" VALUES(14,'Звуковая карта');
INSERT OR IGNORE INTO "zi_material_types" VALUES(15,'Источник бесперебойного питания');
INSERT OR IGNORE INTO "zi_material_types" VALUES(16,'Кабель');
INSERT OR IGNORE INTO "zi_material_types" VALUES(17,'Разветвитель');
INSERT OR IGNORE INTO "zi_material_types" VALUES(18,'Контроллер');
INSERT OR IGNORE INTO "zi_material_types" VALUES(19,'Адаптер');
INSERT OR IGNORE INTO "zi_material_types" VALUES(20,'Оптический привод');
INSERT OR IGNORE INTO "zi_material_types" VALUES(21,'Вентилятор');
INSERT OR IGNORE INTO "zi_material_types" VALUES(22,'Термопаста');

-- Базовая версия схемы
INSERT OR IGNORE INTO schema_migrations(version, applied_at) VALUES(35, CURRENT_TIMESTAMP);
PRAGMA foreign_keys = ON;

)BASELINE35";
    return QByteArray(sql);
}

QByteArray viewsSql()
{
    static const char* sql = R"BASELINE35(
-- Представления совместимости BKO (финальные, версия 35)
CREATE VIEW IF NOT EXISTS CONFIGURE AS
SELECT 'BKO.NET' AS Name_Prog, 'SISADM' AS SISADM,
       COALESCE((SELECT value FROM app_config WHERE key='org'),'') AS ORG,
       'Yes' AS NR, NULL AS Nomer_Compa, 0 AS asc, '1.7' AS access, 1 AS id;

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

CREATE VIEW IF NOT EXISTS Remont AS
SELECT r.id AS Id, r.request_date AS "Date", r.equipment_id AS Id_Comp,
       r.description AS Remont, r.level AS Uroven, r.master AS Master,
       r.number AS NomerRemKomp, r.status AS status, r.reason AS istochnik,
       r.phone AS phone, r.deadline AS srok, r.close_date AS stopdate,
       r.cost AS Summ, r.is_closed AS zakryt, r.answer AS MeMo
FROM repairs r;

CREATE VIEW IF NOT EXISTS SES_Pass AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS Id,
    l.id                           AS UUID,
    l.id                           AS id_OF,
    l.area                         AS Ploshad,
    l.height                       AS visota,
    NULL                           AS Pl1Pk,       NULL                           AS ob1Pk,       NULL                           AS nalpom,      l.has_ventilation              AS vent,
    NULL                           AS teplo,       l.has_water_supply             AS voda,
    l.has_sewer                    AS kanal,
    l.finish_notes                 AS otdelka,
    l.furniture_notes              AS mebel
FROM locations l
JOIN legacy_id_map lm ON lm.entity = 'SES_Pass' AND lm.new_id = l.id;

CREATE VIEW IF NOT EXISTS SPR_BP AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='psu';

CREATE VIEW IF NOT EXISTS SPR_CART AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='cartridge';

CREATE VIEW IF NOT EXISTS SPR_CASE AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='case';

CREATE VIEW IF NOT EXISTS SPR_CPU AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='cpu';

CREATE VIEW IF NOT EXISTS SPR_FILIAL AS
SELECT id AS ID, name AS FILIAL, 0 AS Proizv, notes AS Prim,
       address AS A, phone AS B, NULL AS C, is_archived AS ARHIV
FROM locations WHERE type IN ('building', 'department');

CREATE VIEW IF NOT EXISTS SPR_HDD AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='storage';

CREATE VIEW IF NOT EXISTS SPR_IBP AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='ups';

CREATE VIEW IF NOT EXISTS SPR_KAB AS
SELECT id AS ID, name AS Name, NULL AS N_F, NULL AS N_M, 0 AS Proizv,
       notes AS Prim, address AS A, phone AS B, NULL AS C, is_archived AS ARHIV
FROM locations WHERE type = 'room';

CREATE VIEW IF NOT EXISTS SPR_KEYBOARD AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='keyboard';

CREATE VIEW IF NOT EXISTS SPR_LIC AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'lic';

CREATE VIEW IF NOT EXISTS SPR_MB AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='motherboard';

CREATE VIEW IF NOT EXISTS SPR_MESTO AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'mesto';

CREATE VIEW IF NOT EXISTS SPR_MFU AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='mfu';

CREATE VIEW IF NOT EXISTS SPR_MONITOR AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='monitor';

CREATE VIEW IF NOT EXISTS SPR_MOUSE AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='mouse';

CREATE VIEW IF NOT EXISTS SPR_Master AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'master';

CREATE VIEW IF NOT EXISTS SPR_NET AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='network';

CREATE VIEW IF NOT EXISTS SPR_NET_DEV AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='network_device';

CREATE VIEW IF NOT EXISTS SPR_OPTICAL AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='optical';

CREATE VIEW IF NOT EXISTS SPR_OS AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'os';

CREATE VIEW IF NOT EXISTS SPR_OTD_FILIAL AS
SELECT id AS ID, name AS FILIAL, 0 AS Proizv, notes AS Prim,
       address AS A, phone AS B, NULL AS C, is_archived AS ARHIV
FROM locations WHERE type IN ('floor', 'department');

CREATE VIEW IF NOT EXISTS SPR_OTHER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'other';

CREATE VIEW IF NOT EXISTS SPR_OTV AS
SELECT id AS ID, name AS Name, phone AS Phone, notes AS Prim,
       position AS A, department AS B, email AS C
FROM responsible_persons;

CREATE VIEW IF NOT EXISTS SPR_PO AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'po';

CREATE VIEW IF NOT EXISTS SPR_POSTAV AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'postav';

CREATE VIEW IF NOT EXISTS SPR_PRINTER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='printer';

CREATE VIEW IF NOT EXISTS SPR_PROIZV AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       NULL AS A, country AS B, website AS C
FROM manufacturers;

CREATE VIEW IF NOT EXISTS SPR_RAM AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='ram';

CREATE VIEW IF NOT EXISTS SPR_SCANER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='scanner';

CREATE VIEW IF NOT EXISTS SPR_SOUND AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='sound';

CREATE VIEW IF NOT EXISTS SPR_SVGA AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       spec1 AS A, spec2 AS B, spec3 AS C FROM component_models WHERE component_type='gpu';

CREATE VIEW IF NOT EXISTS SPR_TIP AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'tip';

CREATE VIEW IF NOT EXISTS SPR_TIP_PO AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'tip_po';

CREATE VIEW IF NOT EXISTS SPR_USER AS
SELECT id AS ID, name AS Name, 0 AS Proizv, notes AS Prim,
       position AS A, department AS B, email AS C
FROM responsible_persons;

CREATE VIEW IF NOT EXISTS SPR_Uroven AS
SELECT id AS ID, name AS Name, 0 AS Proizv, prim AS Prim, a AS A, b AS B, c AS C
FROM dictionaries WHERE dict_type = 'uroven';

CREATE VIEW IF NOT EXISTS TBL_NET_MAG AS
SELECT id AS id, line_id AS id_line, cable_type AS tip_cab,
       cable_length AS dlin_cab, panel_type AS tip_cab_line,
       0 AS svt, port AS net_port_svt, phone AS phone,
       equipment_note AS svt_memo, 0 AS commutator,
       commutator_port AS net_port_commutator, commutator_note AS commutator_memo,
       pref AS pref, sks_id AS sid
FROM cable_journal;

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

CREATE VIEW IF NOT EXISTS T_Log AS
SELECT id AS ID, user_login AS "User", ts AS "Date", action AS Action, details AS Comment
FROM action_log;

CREATE VIEW IF NOT EXISTS T_User AS
SELECT id AS ID, login AS "User", full_name AS Name, is_admin AS Levl
FROM users;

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
    NULL                           AS UMEMO        FROM equipment_users eu
LEFT JOIN legacy_id_map lm ON lm.entity = 'USER_COMP' AND lm.new_id = eu.id;

CREATE VIEW IF NOT EXISTS ZAM_OTD AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS ID,
    n.id                           AS UUID,
    n.location_id                  AS ID_OTD,
    n."date"                       AS D_T,
    n.text                         AS ZAMETKA,
    n.author                       AS Master,
    n.number                       AS NomerZamOtd,
    NULL                           AS ID_ZAM,          n.level                        AS uroven,
    n.vip                          AS vip
FROM notes n
LEFT JOIN legacy_id_map lm ON lm.entity = 'ZAM_OTD' AND lm.new_id = n.id
WHERE n.equipment_id IS NULL;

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

CREATE VIEW IF NOT EXISTS dvig AS
SELECT m.id AS ID, m.equipment_id AS ID_COMP,
       fl.name AS oldMesto, tl.name AS NewMesto,
       m.reason AS Prich, m.date AS data, m.created_at AS "time",
       m.user_login AS UserName
FROM movements m
LEFT JOIN locations fl ON m.from_location_id = fl.id
LEFT JOIN locations tl ON m.to_location_id = tl.id;

CREATE VIEW IF NOT EXISTS garant_comp AS
SELECT
    CAST(MIN(g.legacy_id) AS INTEGER) AS Id,            g.equipment_id                 AS Id_Comp,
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
    CAST(substr(MAX(CASE WHEN g.component_type='other'       THEN g.start_date END),9,2) AS INTEGER) AS AS_DP,       CAST(substr(MAX(CASE WHEN g.component_type='other'       THEN g.start_date END),6,2) AS INTEGER) AS AS_MP,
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
    CAST(substr(MAX(CASE WHEN g.component_type='filter'      THEN g.start_date END),9,2) AS INTEGER) AS FS_DP,        CAST(substr(MAX(CASE WHEN g.component_type='filter'      THEN g.start_date END),6,2) AS INTEGER) AS FS_MP,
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

CREATE VIEW IF NOT EXISTS net_port AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS Id,
    np.id                          AS UUID,
    np.equipment_id                AS id_net,          np.port                        AS port,
    np.net_name                    AS net_n,
    np.mac                         AS mac,
    (SELECT CAST(lm2.legacy_id AS INTEGER) FROM legacy_id_map lm2
      WHERE lm2.entity = 'kompy' AND lm2.new_id = np.equipment_id) AS id_net_num
FROM network_ports np
LEFT JOIN legacy_id_map lm ON lm.entity = 'net_port' AND lm.new_id = np.id;

CREATE VIEW IF NOT EXISTS remonty_plus AS
SELECT
    CAST(lm.legacy_id AS INTEGER)  AS id,
    re.id                          AS UUID,
    re.repair_id                   AS id_rem,          re.date                        AS data,
    re.author                      AS master,
    re.text                        AS otzyv
FROM repair_events re
LEFT JOIN legacy_id_map lm ON lm.entity = 'remonty_plus' AND lm.new_id = re.id;

)BASELINE35";
    return QByteArray(sql);
}

QStringList triggers()
{
    return QStringList{
        QString::fromUtf8(R"BASELINE35(CREATE TRIGGER IF NOT EXISTS trg_locations_hierarchy_check BEFORE INSERT ON locations BEGIN SELECT RAISE(ABORT, 'Ошибка иерархии: локация не может ссылаться сама на себя') WHERE NEW.parent_id IS NOT NULL AND NEW.parent_id = NEW.id; SELECT RAISE(ABORT, 'Ошибка иерархии: Территория не может иметь родителя') WHERE NEW.type = 'territory' AND NEW.parent_id IS NOT NULL; SELECT RAISE(ABORT, 'Ошибка иерархии: Здание должно находиться на Территории или в корне') WHERE NEW.type = 'building' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'territory'; SELECT RAISE(ABORT, 'Ошибка иерархии: Этаж должен находиться в Здании или в корне') WHERE NEW.type = 'floor' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; SELECT RAISE(ABORT, 'Ошибка иерархии: Отдел должен находиться в Здании или в корне') WHERE NEW.type = 'department' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; SELECT RAISE(ABORT, 'Ошибка иерархии: Склад должен находиться в Здании, на Территории или в корне') WHERE NEW.type = 'warehouse' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') NOT IN ('building', 'territory'); SELECT RAISE(ABORT, 'Ошибка иерархии: Кабинет может находиться в Здании, Этаже, Отделе или в корне') WHERE NEW.type = 'room' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') NOT IN ('building', 'floor', 'department'); END)BASELINE35"),
        QString::fromUtf8(R"BASELINE35(CREATE TRIGGER IF NOT EXISTS trg_locations_hierarchy_check_upd BEFORE UPDATE OF parent_id, type ON locations BEGIN SELECT RAISE(ABORT, 'Ошибка иерархии: локация не может ссылаться сама на себя') WHERE NEW.parent_id IS NOT NULL AND NEW.parent_id = NEW.id; SELECT RAISE(ABORT, 'Ошибка иерархии: Территория не может иметь родителя') WHERE NEW.type = 'territory' AND NEW.parent_id IS NOT NULL; SELECT RAISE(ABORT, 'Ошибка иерархии: Здание должно находиться на Территории или в корне') WHERE NEW.type = 'building' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'territory'; SELECT RAISE(ABORT, 'Ошибка иерархии: Этаж должен находиться в Здании или в корне') WHERE NEW.type = 'floor' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; SELECT RAISE(ABORT, 'Ошибка иерархии: Отдел должен находиться в Здании или в корне') WHERE NEW.type = 'department' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') != 'building'; SELECT RAISE(ABORT, 'Ошибка иерархии: Склад должен находиться в Здании, на Территории или в корне') WHERE NEW.type = 'warehouse' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') NOT IN ('building', 'territory'); SELECT RAISE(ABORT, 'Ошибка иерархии: Кабинет может находиться в Здании, Этаже, Отделе или в корне') WHERE NEW.type = 'room' AND NEW.parent_id IS NOT NULL AND COALESCE((SELECT type FROM locations WHERE id = NEW.parent_id), '') NOT IN ('building', 'floor', 'department'); END)BASELINE35"),
    };
}

} // namespace baseline_schema
