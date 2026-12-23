#ifndef EQUIPMENTOPS_H
#define EQUIPMENTOPS_H

// Этап 5: операции на записи техники - порт legacy BKO (MOD_REMOVE /
// MOD_INF_TECH_SAVE, spec frmComputers):
//   §22 Копия техники    (CopyToolStripMenuItem)  -> cloneEquipment();
//   §20 Полное удаление  (Delete -> REMOVE_TEHN)   -> deepDelete();
//   §20 массовое удаление  (mnuDeltoBranch)         -> equipmentIdsForLocation();
//   §20 удаление узла      (DeleteBranche -> RemoveBrainch/RemoveDepartment/
//                           RemoveOffice)           -> deleteEmptyLocation().
//
// Связи записи (схема database/schema_sqlite.sql), критично для REMOVE_TEHN:
//  - FK с ON DELETE CASCADE на equipment(id): equipment_components,
//    network_interfaces, network_ports, equipment_pci, maintenance,
//    movements, software_installations, equipment_users. Они гибнут
//    каскадом, НО для надёжности (PRAGMA foreign_keys может быть off в
//    старой БД) удаляются и явно;
//  - FK НЕТ - подчистка выполняется вручную:
//      * repairs (repair_parts / repair_events по repairs тоже без прямой
//        связи с equipment - каскад только через repairs);
//      * guarantees (в т.ч. по component_id записей компонентов);
//      * notes, maintenance_plan, reminders;
//      * inventory_lines, equipment_attachments
//      (этап 21 п.7: legacy cartridges/acts удалены миграцией 17)
//        (entity_type='equipment', entity_id), legacy_id_map;
//      * cable_journal: svt = equipment_id, коммутатор = commutator_id /
//        commutator_equipment_id - ссылки ОБНУЛЯЮТСЯ, линия кабельного
//        журнала остаётся (кабель физически существует и после списания
//        техники).
//
// Политики (наследие VB RemoveProyzv/REMOVE_TEHN):
//  - истории-документы (акты, строки инвентаризаций, кабельный журнал)
//    НЕ удаляются - теряется связь (NULL);
//  - операции в транзакции: любая ошибка -> полный rollback;
//  - модуль UI не показывает: отчёты возвращаются структурами с полями
//    ok/errors/report(), подтверждения строит вызывающий (/mainwindow).

#include <QString>
#include <QStringList>

namespace EquipmentOps {

// =====================================================================
// Копия техники (спека §22: INSERT-копия с очисткой полей)
// =====================================================================

struct CloneOptions {
    bool clearSerials    = true;  // серийники записи И строк комплектующих
    bool clearSeal       = true;  // №№ пломб/даты пломбировки (в legacy очищаются всегда)
    bool clearInventory  = false; // инвентарный № (в legacy НЕ очищается)
    bool cloneComponents = true;  // клонировать equipment_components
};

struct CloneResult {
    bool ok = false;
    QString newId;              // id клона (UUID)
    QString newAlias;           // псевдоним клона (… (копия))
    int componentsCloned = 0;   // строк equipment_components скопировано
    QStringList errors;
    QString report() const;
};

/**
 * Копия записи equipment: все поля источника, id - новый UUID,
 * alias +  (копия), parent_equipment_id = NULL (клон не привязывается
 * как периферия), flags списания сбрасываются, серийник/пломба/чеки -
 * по опциям (network_name остаётся, как в legacy).
 * НЕ копируются: ПО, движения, ремонты, заметки, гарантии, пользователи,
 * сетевые интерфейсы/порты/PCI, вложения (клон - пустая запись,
 * решение по спеке §22), комплектующие - согласно CloneOptions.
 * Запись журнализуется (copy / equipment / newId).
 */
CloneResult cloneEquipment(const QString &equipmentId,
                           const CloneOptions &options = CloneOptions());

// =====================================================================
// Полное удаление (REMOVE_TEHN, спека §20 п.4)
// =====================================================================

struct DeepDeleteCounts {
    int components        = 0; // equipment_components
    int networkInterfaces = 0; // network_interfaces
    int networkPorts      = 0; // network_ports
    int equipmentPci      = 0; // equipment_pci
    int software          = 0; // software_installations
    int users             = 0; // equipment_users
    int notes             = 0;
    int repairs           = 0; // repairs (+ запчасти/события ниже)
    int repairParts       = 0;
    int repairEvents      = 0;
    int movements         = 0;
    int guarantees        = 0;
    int maintenance       = 0;
    int maintenancePlan   = 0;
    int reminders         = 0;
    int attachments       = 0;
    int inventoryLines    = 0; // привязка обнуляется
    int cableLines        = 0; // ссылки обнуляются
    int children          = 0; // записи-дети (периферия, parent_equipment_id)
    /** Сумма всех связей (без записей-детей). */
    int total() const;
    /** Есть ли хоть какие-то связи (без детей). */
    bool any() const;
};

struct DeepDeleteOptions {
    bool deleteChildren = false; // Также удалить подключённую периферию
};

struct DeepDeleteResult {
    bool ok = false;
    bool alreadyGone = false;    // запись уже удалена (чужой шаг массовой операции)
    bool childrenRemoved = false;// дети удалялись вместе с записью
    int  childrenRemovedCount = 0;
    int  childrenDetached = 0;   // детей отвязано (остались на месте)
    int  rowsDeleted = 0;        // суммарно удалённых строк по всем таблицам
    QStringList errors;
    QString report() const;
};

/** Подсчёт всех ссылок на запись - для диалога подтверждения. */
DeepDeleteCounts countRefs(const QString &equipmentId, QString *errorOut = nullptr);

/**
 * Полное удаление техники REMOVE_TEHN: все связанные строки всех таблиц
 * (см. комментарии модуля) + сама запись equipment. Дети-периферия:
 * удаляются (deleteChildren=true, рекурсивно) или отвязываются -
 * parent_equipment_id = NULL, а при пустом собственном месте ребёнок
 * получает location_id бывшего родителя (периферия остаётся там же).
 * Отсутствие записи - норма для массовой операции (alreadyGone).
 */
DeepDeleteResult deepDelete(const QString &equipmentId,
                            const DeepDeleteOptions &options = DeepDeleteOptions());

// =====================================================================
// Массовые операции по месту (mnuDeltoBranch, DeleteBranche)
// =====================================================================

/**
 * id ВСЕЙ техники места: локация рекурсивно + контейнеры места
 * (включая списанную и записи-периферию без собственного места).
 * Порядок: сначала записи-дети (parent_equipment_id), затем родители -
 * массовые deepDelete с deleteChildren чистят поддерево ПК до того,
 * как сработает его собственная строка.
 */
QStringList equipmentIdsForLocation(const QString &locationId,
                                    QString *errorOut = nullptr);

/** Содержимое локации до удаления места (DeleteBranche). */
struct LocationContent {
    int equipment    = 0; // вся техника поддерева (через локации И контейнеры)
    int containers   = 0; // контейнеры поддерева
    int subLocations = 0; // вложенные локации (без самой себя)
};

LocationContent countLocationContent(const QString &locationId,
                                     QString *errorOut = nullptr);

/**
 * Удаление места (DeleteBranche): запрет при любой технике в поддереве
 * (проверяется рекурсивно через локации и контейнеры!). Пустые вложенные
 * локации удаляются каскадом (глубина↓), контейнеры места удаляются
 * явно (FK CASCADE не полагаемся). Технику НЕ трогает - вызывающий
 * обязан заранее убедиться, что place пуст (countLocationContent).
 */
bool deleteEmptyLocation(const QString &locationId, QString *errorOut = nullptr,
                         int *locationsDeleted = nullptr);

} // namespace EquipmentOps

#endif // EQUIPMENTOPS_H
