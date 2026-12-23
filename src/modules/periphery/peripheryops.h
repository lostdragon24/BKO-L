#ifndef PERIPHERYOPS_H
#define PERIPHERYOPS_H

// Этап 4: операции с периферией - порт Re_PRN / under_prn legacy-BKO
// (MOD_INF_TECH_SAVE, spec frmComputers §23, ini-ключ RAZDEL) и
// инфраструктура DnD-подключения техники к ПК (spec §21, SAVE_DRAG_DROP).
//
// Отделить периферию (split): строки equipment_components выбранных
// периферийных типов (monitor/printer/scanner/ups/keyboard/mouse/other)
// превращаются в отдельные записи-дети (equipment.parent_equipment_id =
// родитель, legacy PCL). Ребёнок наследует место (location/container),
// ответственного и МОЛ, статус родителя; модель/производитель/SN/инв.№
// берутся из строки компоненты. У родителя обработанная строка компоненты
// удаляется (VB очищает PRINTER_NAME_x и т.д.). Ремонты и заметки при
// split НЕ переносятся - как в VB (Remont/Zametki остаются у родителя).
//
// Объединить периферию (merge): записи-дети возвращаются в родителя -
// их строки equipment_components создаются у родителя, ремонты и заметки
// перепривязываются (UPDATE ... SET equipment_id = родитель, как
// under_prn в VB), записи детей удаляются.
//
// Соответствие component_type ↔ legacy-тег (TipTehn):
//   monitor->MONITOR, printer->Printer, scanner->SCANER, ups->IBP,
//   keyboard->KEYB, mouse->MOUSE, sound->SOUND, other->OT.
//
// Все операции выполняются в транзакции: ошибка на любом шаге откатывает
// изменения целиком. Модуль не зависит от UI: отчёты возвращаются
// структурами с полями ok/created/errors, сообщения формирует вызывающий.

#include <QHash>
#include <QString>
#include <QStringList>

class QWidget;

namespace PeripheryOps {

/** Отчёт операции Отделить периферию (аналог Re_PRN). */
struct SplitResult {
    bool ok = false;
    int created = 0;           // создано записей-детей
    int skipped = 0;           // пустых строк компонентов пропущено
    QHash<QString, int> byType; // component_type -> создано шт.
    QStringList types;         // теги созданных устройств (MONITOR, Printer...)
    QStringList errors;        // QSqlError/логические тексты
    QString report() const;
};

/** Отчёт операции Объединить периферию (аналог under_prn). */
struct MergeResult {
    bool ok = false;
    int merged = 0;            // детей возвращено в родителя
    int repairsMoved = 0;      // ремонтов перепривязано на родителя
    int notesMoved = 0;        // заметок перепривязано на родителя
    QStringList errors;
    QString report() const;
};

/**
 * Отделить периферию (Re_PRN). @param componentTypes - коды
 * equipment_components.component_type (monitor/printer/scanner/ups/
 * keyboard/mouse/other); по каждому типу обрабатываются ВСЕ строки
 * родителя. @param msgParent зарезервирован для UI-подсказок (модуль
 * UI не трогает). Вся операция - в единой транзакции.
 */
SplitResult split(const QString &parentId, const QStringList &componentTypes,
                  QWidget *msgParent = nullptr);

/**
 * Объединить периферию (under_prn): все записи-дети
 * (parent_equipment_id = parentId) возвращаются в родителя.
 */
MergeResult merge(const QString &parentId, QWidget *msgParent = nullptr);

/**
 * Каскад наследования места детьми-периферией (VB: при перемещении
 * родителя подставляется место у его детей WHERE PCL = sCOUNT).
 * Выполняется одним UPDATE; вызывается из модели дерева после DnD либо
 * внутри внешней транзакции.
 * @return true при успехе (это может быть и детей нет).
 */
bool cascadeMove(const QString &parentId, const QString &newLocationId,
                 const QString &newContainerId = QString(),
                 int *affected = nullptr);

/**
 * id ПК места с учётом вложенных локаций (для массовых операций
 * MassRazdelPerf / MassObedPerf узлов-мест). ПК-критерий тот же, что в
 * дереве/подключении: category (pc,server) или legacy_type_tag=PC.
 */
QStringList pcIdsForLocation(const QString &locationId, QString *errorOut = nullptr);

// ------------------------------------------------------------------
// Слой перевода legacy-BKO -> новая парадигма типов (канонический
// справочник equipment_types). Legacy-теги (TipTehn: KEYB/MOUSE/
// MONITOR/Printer/SCANER/IBP/SOUND/OT) сохраняются в
// equipment.legacy_type_tag для совместимости, но тип техники и
// человекочитаемые подписи всегда берутся из канонического словаря.
// ------------------------------------------------------------------

/** component_type -> legacy-тег (TipTehn), как в Re_PRN. */
QString legacyTagForComponent(const QString &componentType);

/** legacy-тег (TipTehn) -> component_type (прочие теги -> other). */
QString componentTypeForLegacyTag(const QString &legacyTag);

/** legacy-тег -> человекочитаемое название (KEYB -> Клавиатура). */
QString titleForLegacyTag(const QString &legacyTag);

/** component_type -> имя типа в справочнике equipment_types
 *  (новая парадигма): keyboard -> Клавиатура, mouse -> Мышь,
 *  monitor -> Монитор, printer -> Принтер, scanner -> Сканер,
 *  ups -> ИБП, sound/other -> Прочее оборудование. */
QString typeNameForComponent(const QString &componentType);

} // namespace PeripheryOps

#endif // PERIPHERYOPS_H
