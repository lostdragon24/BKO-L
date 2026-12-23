// Этап 4: PeripheryOps - операции Отделить/Объединить периферию,
// порт Re_PRN (MOD_INF_TECH_SAVE:3787–3986) и under_prn (2954–3787)
// из legacy-BKO (spec frmComputers §23) + каскад DnD (spec §21).
//
// Принципы порта:
//  - только prepared SQL (bind-параметры);
//  - всё в транзакции, ошибка -> rollback;
//  - id - UUID (GENID() заменён на generateUuid, spec §32 п.2);
//  - модуль не показывает UI на ошибки: отчёты возвращаются структурами.
// ВАЖНО (спека §23 п.3d): при split ремонты и заметки НЕ трогаем -
// VB ни разу не переносит Remont/Zametki при Re_PRN.

#include "peripheryops.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDebug>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include "database/dbquery.h"

namespace PeripheryOps {

// ---------------------------------------------------------------------
// Отчёты
// ---------------------------------------------------------------------
QString SplitResult::report() const
{
    QStringList lines;
    if (ok)
        lines << QStringLiteral("Отделено периферии: создано записей - %1.").arg(created);
    else
        lines << QStringLiteral("Операция не выполнена.");
    if (skipped > 0)
        lines << QStringLiteral("Пропущено пустых строк комплектующих: %1 "
                                "(без модели/серийника/инв.№).").arg(skipped);
    if (!errors.isEmpty())
        lines << QStringLiteral("Ошибок: %1.").arg(errors.size());
    return lines.join(QLatin1Char('\n'));
}

QString MergeResult::report() const
{
    QStringList lines;
    if (ok)
        lines << QStringLiteral("Объединение выполнено: возвращено устройств - %1.").arg(merged);
    else
        lines << QStringLiteral("Операция не выполнена.");
    if (repairsMoved > 0 || notesMoved > 0)
        lines << QStringLiteral("Перепривязано: ремонтов - %1, заметок - %2.")
                     .arg(repairsMoved).arg(notesMoved);
    if (!errors.isEmpty())
        lines << QStringLiteral("Ошибок: %1.").arg(errors.size());
    return lines.join(QLatin1Char('\n'));
}

// ---------------------------------------------------------------------
// Соответствия component_type ↔ legacy-тег (TipTehn) ↔ категория
// (публичный слой перевода - см. peripheryops.h)
// ---------------------------------------------------------------------

QString legacyTagForComponent(const QString &componentType)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("monitor"),  QStringLiteral("MONITOR") },
        { QStringLiteral("printer"),  QStringLiteral("Printer") },
        { QStringLiteral("scanner"),  QStringLiteral("SCANER") },
        { QStringLiteral("ups"),      QStringLiteral("IBP") },
        { QStringLiteral("keyboard"), QStringLiteral("KEYB") },
        { QStringLiteral("mouse"),    QStringLiteral("MOUSE") },
        { QStringLiteral("sound"),    QStringLiteral("SOUND") },
        { QStringLiteral("other"),    QStringLiteral("OT") },
    };
    return map.value(componentType.trimmed().toLower());
}

QString componentTypeForLegacyTag(const QString &legacyTag)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("MONITOR"),  QStringLiteral("monitor") },
        { QStringLiteral("PRINTER"), QStringLiteral("printer") },
        { QStringLiteral("MFU"),     QStringLiteral("printer") },
        { QStringLiteral("KOPir"),   QStringLiteral("printer") },
        { QStringLiteral("SCANER"),  QStringLiteral("scanner") },
        { QStringLiteral("IBP"),     QStringLiteral("ups") },
        { QStringLiteral("KEYB"),    QStringLiteral("keyboard") },
        { QStringLiteral("MOUSE"),   QStringLiteral("mouse") },
        { QStringLiteral("SOUND"),   QStringLiteral("sound") },
        { QStringLiteral("OT"),      QStringLiteral("other") },
        { QStringLiteral("USB"),     QStringLiteral("other") },
        { QStringLiteral("FS"),      QStringLiteral("other") },
        { QStringLiteral("PHOTO"),   QStringLiteral("other") },
        { QStringLiteral("PHONE"),   QStringLiteral("other") },
        { QStringLiteral("FAX"),     QStringLiteral("other") },
        { QStringLiteral("ZIP"),     QStringLiteral("other") },
    };
    const QString hit = map.value(legacyTag.trimmed().toUpper());
    return hit.isEmpty() ? QStringLiteral("other") : hit;
}

QString titleForLegacyTag(const QString &legacyTag)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("MONITOR"),  QStringLiteral("Монитор") },
        { QStringLiteral("PRINTER"),  QStringLiteral("Принтер") },
        { QStringLiteral("MFU"),      QStringLiteral("МФУ") },
        { QStringLiteral("KOPIR"),    QStringLiteral("Копир") },
        { QStringLiteral("SCANER"),   QStringLiteral("Сканер") },
        { QStringLiteral("IBP"),      QStringLiteral("ИБП") },
        { QStringLiteral("KEYB"),     QStringLiteral("Клавиатура") },
        { QStringLiteral("MOUSE"),    QStringLiteral("Мышь") },
        { QStringLiteral("SOUND"),    QStringLiteral("Звуковая карта") },
        { QStringLiteral("OT"),       QStringLiteral("Прочее") },
        { QStringLiteral("USB"),      QStringLiteral("USB") },
        { QStringLiteral("FS"),       QStringLiteral("Фильтр") },
        { QStringLiteral("PHOTO"),    QStringLiteral("Фотоаппарат") },
        { QStringLiteral("PHONE"),    QStringLiteral("Телефон") },
        { QStringLiteral("FAX"),      QStringLiteral("Факс") },
        { QStringLiteral("ZIP"),      QStringLiteral("ZIP") },
        { QStringLiteral("PC"),       QStringLiteral("ПК") },
        { QStringLiteral("NET"),      QStringLiteral("Сетевое") },
    };
    const QString hit = map.value(legacyTag.trimmed().toUpper());
    return hit;
}

/** component_type -> имя типа в справочнике equipment_types
 *  (новая парадигма: канонический словарь; Звуковая карта отдельного
 *  типа техники не имеет - уходит в Прочее оборудование). */
QString typeNameForComponent(const QString &componentType)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("keyboard"), QStringLiteral("Клавиатура") },
        { QStringLiteral("mouse"),    QStringLiteral("Мышь") },
        { QStringLiteral("monitor"),  QStringLiteral("Монитор") },
        { QStringLiteral("printer"),  QStringLiteral("Принтер") },
        { QStringLiteral("scanner"),  QStringLiteral("Сканер") },
        { QStringLiteral("ups"),      QStringLiteral("ИБП") },
        { QStringLiteral("sound"),    QStringLiteral("Прочее оборудование") },
        { QStringLiteral("other"),    QStringLiteral("Прочее оборудование") },
    };
    return map.value(componentType.trimmed().toLower());
}

/** component_type -> equipment.category (откат, если имени типа нет
 *  в кастомном справочнике; совпадает с TypeNameForComponent). */
QString categoryForComponent(const QString &componentType)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("keyboard"), QStringLiteral("peripheral") },
        { QStringLiteral("mouse"),    QStringLiteral("peripheral") },
        { QStringLiteral("monitor"),  QStringLiteral("monitor") },
        { QStringLiteral("printer"),  QStringLiteral("printer") },
        { QStringLiteral("scanner"),  QStringLiteral("scaner") },
        { QStringLiteral("ups"),      QStringLiteral("ups") },
        { QStringLiteral("sound"),    QStringLiteral("other") },
        { QStringLiteral("other"),    QStringLiteral("other") },
    };
    return map.value(componentType.trimmed().toLower());
}

QString titleForComponent(const QString &componentType)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("monitor"),  QStringLiteral("Монитор") },
        { QStringLiteral("printer"),  QStringLiteral("Принтер") },
        { QStringLiteral("scanner"),  QStringLiteral("Сканер") },
        { QStringLiteral("ups"),      QStringLiteral("ИБП") },
        { QStringLiteral("keyboard"), QStringLiteral("Клавиатура") },
        { QStringLiteral("mouse"),    QStringLiteral("Мышь") },
        { QStringLiteral("sound"),    QStringLiteral("Звуковая карта") },
        { QStringLiteral("other"),    QStringLiteral("Прочее") },
    };
    const QString hit = map.value(componentType.trimmed().toLower());
    return hit.isEmpty() ? componentType : hit;
}

// ---------------------------------------------------------------------
// Внутренние помощники (file-local)
// ---------------------------------------------------------------------

namespace {

/** Канонические коды component_type (equipment_components). */
bool isCanonicalComponentType(const QString &code)
{
    static const QSet<QString> codes = {
        QStringLiteral("cpu"), QStringLiteral("ram"), QStringLiteral("storage"),
        QStringLiteral("gpu"), QStringLiteral("motherboard"), QStringLiteral("psu"),
        QStringLiteral("case"), QStringLiteral("optical"), QStringLiteral("network"),
        QStringLiteral("monitor"), QStringLiteral("keyboard"), QStringLiteral("mouse"),
        QStringLiteral("sound"), QStringLiteral("printer"), QStringLiteral("scanner"),
        QStringLiteral("ups"), QStringLiteral("other"),
    };
    return codes.contains(code.trimmed().toLower());
}

/** Подбор типа техники для нового ребёнка - НОВАЯ ПАРАДИГМА:
 *  канонический справочник equipment_types по имени из
 *  typeNameForComponent(); откат - категория из categoryForComponent()
 *  (если тип удалён из кастомного справочника); тип_id допускает NULL.
 *  Категория берётся из найденной строки типа - тип и category всегда
 *  согласованы. */
class TypeLookup
{
public:
    struct TypeRow
    {
        QString id;        // equipment_types.id (пусто - не найден)
        QString category;  // категория найденного типа либо откат
    };

    TypeRow typeForComponent(const QString &componentType)
    {
        const QString key = componentType.trimmed().toLower();
        if (key.isEmpty())
            return {};
        auto cached = m_cache.constFind(key);
        if (cached != m_cache.constEnd())
            return cached.value();

        TypeRow row;
        row.category = categoryForComponent(key);
        const QString typeName = typeNameForComponent(key);
        if (!typeName.isEmpty()) {
            DbQuery q = dbu::select(QStringLiteral(
                "SELECT id, COALESCE(category, '') FROM equipment_types "
                "WHERE name = ? COLLATE NOCASE ORDER BY sort_order LIMIT 1"),
                { typeName });
            if (q.next()) {
                row.id = q.value(0).toString();
                row.category = q.value(1).toString();
            }
        }
        if (row.id.isEmpty() && !row.category.isEmpty()) {
            row.id = dbu::scalar(QStringLiteral(
                "SELECT id FROM equipment_types WHERE category = ? "
                "ORDER BY sort_order LIMIT 1"), { row.category }).toString();
        }

        m_cache.insert(key, row);
        return row;
    }

private:
    QHash<QString, TypeRow> m_cache;
};

/** Строка equipment_components, вычитанная в память (портируем INSERT). */
struct ComponentRow {
    QString id;
    QString componentType;
    QString model;
    QString manufacturerId;
    QString serialNumber;
    QVariant position;
    QString spec1, spec2, spec3, spec4;
    QVariant num1;
    QString notes;
    QString inventoryNumber;
    QVariant purchaseDate;
    QVariant price;
    QVariant warrantyUntil;
    QString supplierId;
    QString status;
    QString port;
    QString slot;
};

/** Мелкий helper: прочитать строку компоненты из позиции запроса. */
ComponentRow readComponentRow(const DbQuery &q)
{
    ComponentRow r;
    r.id              = q.value(0).toString();
    r.componentType   = q.value(1).toString();
    r.model           = q.value(2).toString();
    r.manufacturerId  = q.value(3).toString();
    r.serialNumber    = q.value(4).toString();
    r.position        = q.value(5);
    r.spec1           = q.value(6).toString();
    r.spec2           = q.value(7).toString();
    r.spec3           = q.value(8).toString();
    r.spec4           = q.value(9).toString();
    r.num1            = q.value(10);
    r.notes           = q.value(11).toString();
    r.inventoryNumber = q.value(12).toString();
    r.purchaseDate    = q.value(13);
    r.price           = q.value(14);
    r.warrantyUntil   = q.value(15);
    r.supplierId      = q.value(16).toString();
    r.status          = q.value(17).toString();
    r.port            = q.value(18).toString();
    r.slot            = q.value(19).toString();
    return r;
}

/** SELECT колонок equipment_components - единый список для чтения. */
const char *kComponentSelect =
    "SELECT id, component_type, model, manufacturer_id, serial_number, position, "
    "       spec1, spec2, spec3, spec4, num1, notes, inventory_number, "
    "       purchase_date, price, warranty_until, supplier_id, status, port, slot "
    "FROM equipment_components WHERE equipment_id = ?";

/** Пустая строка устройства (bku::addComponent в импорте такую не создавал). */
bool isBlankComponentRow(const ComponentRow &r)
{
    return r.model.trimmed().isEmpty() && r.serialNumber.trimmed().isEmpty()
        && r.inventoryNumber.trimmed().isEmpty();
}

} // namespace

// ---------------------------------------------------------------------
// Отделить периферию (Re_PRN)
// ---------------------------------------------------------------------
SplitResult split(const QString &parentId, const QStringList &componentTypes,
                  QWidget *msgParent)
{
    Q_UNUSED(msgParent);   // модуль вне UI: отчёт уходит в вызывающую сторону
    SplitResult result;

    if (parentId.trimmed().isEmpty()) {
        result.errors << QStringLiteral("Не указана техника-родитель.");
        return result;
    }

    DatabaseManager &db = DatabaseManager::instance();
    QSqlDatabase connection = db.database();

    // --- Наследуемые реквизиты родителя (место, ответственные, статус) ---
    QString parentLocation, parentContainer, parentResponsible,
            parentMatResponsible, parentTelephone, parentStatus;
    {
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "SELECT COALESCE(location_id,''), COALESCE(container_id,''), "
            "       COALESCE(responsible_id,''), COALESCE(mat_responsible_id,''), "
            "       COALESCE(telephone,''), COALESCE(CAST(status AS TEXT),'') "
            "FROM equipment WHERE id = ?"));
        q.addBindValue(parentId);
        if (!q.exec() || !q.next()) {
            result.errors << QStringLiteral("Техника-родитель не найдена (%1): %2")
                .arg(parentId,
                     q.lastError().isValid() ? q.lastError().text()
                                             : QStringLiteral("нет записи"));
            return result;
        }
        parentLocation       = q.value(0).toString();
        parentContainer      = q.value(1).toString();
        parentResponsible    = q.value(2).toString();
        parentMatResponsible = q.value(3).toString();
        parentTelephone      = q.value(4).toString();
        parentStatus         = q.value(5).toString();
    }

    // Нормализация списка типов: без дублей, в порядке задания (RAZDEL).
    QStringList types;
    for (const QString &raw : componentTypes) {
        const QString t = raw.trimmed().toLower();
        if (!t.isEmpty() && !types.contains(t))
            types << t;
    }
    if (types.isEmpty()) {
        result.errors << QStringLiteral("Не выбраны типы периферии.");
        return result;
    }

    if (!connection.transaction()) {
        result.errors << QStringLiteral("Не удалось начать транзакцию: %1")
            .arg(connection.lastError().text());
        return result;
    }

    TypeLookup typesLookup;
    bool ok = true;

    for (const QString &type : types) {
        // Разделение работает только с периферийными типами (Re_PRN,
        // ini-ключ RAZDEL): cpu/ram/etc не превращаются в записи.
        if (legacyTagForComponent(type).isEmpty()) {
            result.errors << QStringLiteral(
                "Тип %1 не является периферией - пропущен.").arg(type);
            continue;
        }
        if (!ok)
            break;

        // Считаем строки выбранного типа у родителя (spec §23 п.1):
        // вычитываем полностью ДО изменений, чтобы не держать курсор.
        QList<ComponentRow> rows;
        {
            DbQuery q(connection);
            q.prepare(QStringLiteral("%1 AND component_type = ?")
                          .arg(QLatin1String(kComponentSelect)));
            q.addBindValue(parentId);
            q.addBindValue(type);
            if (!q.exec()) {
                result.errors << QStringLiteral(
                    "Не удалось прочитать комплектующие (%1): %2")
                    .arg(type, q.lastError().text());
                ok = false;
                break;
            }
            while (q.next())
                rows.append(readComponentRow(q));
        }

        for (const ComponentRow &src : rows) {
            if (!ok)
                break;

            // Пустые строки (созданы вне импорта) - не разворачиваем
            // в NoName-записи, просто пропускаем.
            if (isBlankComponentRow(src)) {
                ++result.skipped;
                continue;
            }

            const QString tag     = legacyTagForComponent(type);
            const TypeLookup::TypeRow typeRow = typesLookup.typeForComponent(type);
            const QString typeId  = typeRow.id;
            const QString childId = dbu::uuid();

            // а) Запись-ребёнок: наследует место/ответственных/статус
            //    родителя, модель/SN/инв.№ - из строки компоненты.
            DbQuery ins(connection);
            ins.prepare(QStringLiteral(
                "INSERT INTO equipment("
                "id, type_id, category, model, manufacturer_id, location_id, "
                "container_id, parent_equipment_id, responsible_id, "
                "mat_responsible_id, serial_number, inventory_number, telephone, "
                "status, alias, legacy_type_tag, notes, created_at, updated_at) "
                "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,CURRENT_TIMESTAMP,"
                "CURRENT_TIMESTAMP)"));
            ins.addBindValue(childId);
            ins.addBindValue(typeId.isEmpty() ? QVariant() : QVariant(typeId));
            // Категория - из строки справочника (согласована с типом);
            // при отсутствии типа - откат по component_type.
            ins.addBindValue(typeRow.category);
            ins.addBindValue(src.model);
            ins.addBindValue(src.manufacturerId.isEmpty()
                                 ? QVariant() : QVariant(src.manufacturerId));
            ins.addBindValue(parentLocation.isEmpty()
                                 ? QVariant() : QVariant(parentLocation));
            ins.addBindValue(parentContainer.isEmpty()
                                 ? QVariant() : QVariant(parentContainer));
            ins.addBindValue(parentId);
            ins.addBindValue(parentResponsible.isEmpty()
                                 ? QVariant() : QVariant(parentResponsible));
            ins.addBindValue(parentMatResponsible.isEmpty()
                                 ? QVariant() : QVariant(parentMatResponsible));
            ins.addBindValue(src.serialNumber);
            ins.addBindValue(src.inventoryNumber);
            ins.addBindValue(parentTelephone.isEmpty()
                                 ? QVariant() : QVariant(parentTelephone));
            ins.addBindValue(parentStatus.isEmpty()
                                 ? QVariant() : QVariant(parentStatus));
            // alias (PSEVDONIM) = модель - читаемое имя узла в дереве.
            ins.addBindValue(src.model.trimmed().isEmpty()
                                 ? QVariant() : QVariant(src.model.trimmed()));
            ins.addBindValue(tag);
            ins.addBindValue(src.notes.isEmpty() ? QVariant() : QVariant(src.notes));
            if (!ins.exec()) {
                result.errors << QStringLiteral("INSERT оборудования не удался: %1")
                    .arg(ins.lastError().text());
                ok = false;
                break;
            }

            // б) У ребёнка - та же строка комплектующей, чтобы его карточка
            //    показывала вкладку периферии (обратная сторона под_prn).
            DbQuery comp(connection);
            comp.prepare(QStringLiteral(
                "INSERT INTO equipment_components("
                "id, equipment_id, component_type, model, manufacturer_id, "
                "serial_number, position, spec1, spec2, spec3, spec4, num1, "
                "notes, inventory_number, purchase_date, price, warranty_until, "
                "supplier_id, status, port, slot) "
                "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
            comp.addBindValue(dbu::uuid());
            comp.addBindValue(childId);
            comp.addBindValue(src.componentType);
            comp.addBindValue(src.model);
            comp.addBindValue(src.manufacturerId.isEmpty()
                                  ? QVariant() : QVariant(src.manufacturerId));
            comp.addBindValue(src.serialNumber);
            comp.addBindValue(src.position);
            comp.addBindValue(src.spec1);
            comp.addBindValue(src.spec2);
            comp.addBindValue(src.spec3);
            comp.addBindValue(src.spec4);
            comp.addBindValue(src.num1);
            comp.addBindValue(src.notes.isEmpty() ? QVariant() : QVariant(src.notes));
            comp.addBindValue(src.inventoryNumber);
            comp.addBindValue(src.purchaseDate);
            comp.addBindValue(src.price);
            comp.addBindValue(src.warrantyUntil);
            comp.addBindValue(src.supplierId.isEmpty()
                                  ? QVariant() : QVariant(src.supplierId));
            comp.addBindValue(src.status.isEmpty()
                                  ? QVariant() : QVariant(src.status));
            comp.addBindValue(src.port.isEmpty() ? QVariant() : QVariant(src.port));
            comp.addBindValue(src.slot.isEmpty() ? QVariant() : QVariant(src.slot));
            if (!comp.exec()) {
                result.errors << QStringLiteral("INSERT комплектующей не удался: %1")
                    .arg(comp.lastError().text());
                ok = false;
                break;
            }

            // в) У родителя строка удаляется (VB очищает поля родителя).
            DbQuery del(connection);
            del.prepare(QStringLiteral(
                "DELETE FROM equipment_components WHERE id = ?"));
            del.addBindValue(src.id);
            if (!del.exec()) {
                result.errors << QStringLiteral("DELETE комплектующей не удался: %1")
                    .arg(del.lastError().text());
                ok = false;
                break;
            }

            ++result.created;
            result.byType[type]++;
            result.types << tag;
        }
    }

    if (!ok) {
        connection.rollback();
        return result;
    }
    if (!connection.commit()) {
        result.errors << QStringLiteral("COMMIT не удался: %1")
            .arg(connection.lastError().text());
        connection.rollback();
        return result;
    }

    // Журнал действий (SaveActivityToLogDB в legacy).
    QStringList summary;
    for (const QString &type : types) {
        const int n = result.byType.value(type, 0);
        if (n > 0)
            summary << QStringLiteral("%1 - %2")
                .arg(titleForComponent(type)).arg(n);
    }
    db.logAction(QStringLiteral("split_periphery"), QStringLiteral("equipment"),
                 parentId,
                 QStringLiteral("Отделить периферию (Re_PRN): создано %1 [%2]")
                     .arg(result.created)
                     .arg(summary.join(QStringLiteral(", "))));

    result.ok = true;
    return result;
}

// ---------------------------------------------------------------------
// Объединить периферию (under_prn)
// ---------------------------------------------------------------------
MergeResult merge(const QString &parentId, QWidget *msgParent)
{
    Q_UNUSED(msgParent);
    MergeResult result;

    if (parentId.trimmed().isEmpty()) {
        result.errors << QStringLiteral("Не указана техника-родитель.");
        return result;
    }

    DatabaseManager &db = DatabaseManager::instance();
    QSqlDatabase connection = db.database();

    // Проверка родителя (и вменяемости ссылки).
    {
        DbQuery q(connection);
        q.prepare(QStringLiteral("SELECT 1 FROM equipment WHERE id = ?"));
        q.addBindValue(parentId);
        if (!q.exec() || !q.next()) {
            result.errors << QStringLiteral("Техника-родитель не найдена (%1).")
                .arg(parentId);
            return result;
        }
    }

    // Дети (parent_equipment_id = parentId) с их legacy-тегом.
    struct ChildRef { QString id; QString tag; };
    QList<ChildRef> children;
    {
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "SELECT id, COALESCE(NULLIF(TRIM(legacy_type_tag), ''), "
            "NULLIF(category, ''), '') FROM equipment "
            "WHERE parent_equipment_id = ? ORDER BY created_at, id"));
        q.addBindValue(parentId);
        if (!q.exec()) {
            result.errors << QStringLiteral("Не удалось прочитать периферию: %1")
                .arg(q.lastError().text());
            return result;
        }
        while (q.next())
            children.append({ q.value(0).toString(), q.value(1).toString() });
    }

    if (children.isEmpty()) {
        result.errors << QStringLiteral("Подключённой периферии нет.");
        return result;
    }

    if (!connection.transaction()) {
        result.errors << QStringLiteral("Не удалось начать транзакцию: %1")
            .arg(connection.lastError().text());
        return result;
    }

    bool ok = true;

    for (const ChildRef &child : children) {
        if (!ok)
            break;

        // Строки комплектующих ребёнка (под under_prn данные возвращаются
        // в поля родителя; у нас - в таблицу родителя).
        QList<ComponentRow> rows;
        {
            DbQuery q(connection);
            q.prepare(QLatin1String(kComponentSelect));
            q.addBindValue(child.id);
            if (q.exec()) {
                while (q.next())
                    rows.append(readComponentRow(q));
            } else {
                result.errors << QStringLiteral(
                    "Не удалось прочитать комплектующие ребёнка: %1")
                    .arg(q.lastError().text());
                ok = false;
                break;
            }
        }

        // Если компонентов у ребёнка нет - собираем строку из реквизитов
        // самой записи (модель/производитель/SN/инв.), чтобы данные не
        // потерялись при удалении ребёнка (VB: копирует поля записи).
        if (rows.isEmpty()) {
            DbQuery q(connection);
            q.prepare(QStringLiteral(
                "SELECT COALESCE(model,''), COALESCE(manufacturer_id,''), "
                "COALESCE(serial_number,''), COALESCE(inventory_number,''), "
                "COALESCE(notes,'') FROM equipment WHERE id = ?"));
            q.addBindValue(child.id);
            if (q.exec() && q.next()) {
                ComponentRow r;
                r.componentType   = componentTypeForLegacyTag(child.tag);
                r.model           = q.value(0).toString();
                r.manufacturerId  = q.value(1).toString();
                r.serialNumber    = q.value(2).toString();
                r.inventoryNumber = q.value(3).toString();
                r.notes           = q.value(4).toString();
                if (!isBlankComponentRow(r))
                    rows.append(r);
            }
        }

        for (const ComponentRow &src : rows) {
            // component_type: сохраняем приличные коды самой строки
            // (monitor/printer/…), прочие - по legacy-тегу ребёнка.
            QString compType = src.componentType.trimmed().toLower();
            if (!isCanonicalComponentType(compType))
                compType = componentTypeForLegacyTag(child.tag);

            DbQuery ins(connection);
            ins.prepare(QStringLiteral(
                "INSERT INTO equipment_components("
                "id, equipment_id, component_type, model, manufacturer_id, "
                "serial_number, position, spec1, spec2, spec3, spec4, num1, "
                "notes, inventory_number, purchase_date, price, warranty_until, "
                "supplier_id, status, port, slot) "
                "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
            ins.addBindValue(dbu::uuid());
            ins.addBindValue(parentId);
            ins.addBindValue(compType);
            ins.addBindValue(src.model);
            ins.addBindValue(src.manufacturerId.isEmpty()
                                 ? QVariant() : QVariant(src.manufacturerId));
            ins.addBindValue(src.serialNumber);
            ins.addBindValue(src.position);
            ins.addBindValue(src.spec1);
            ins.addBindValue(src.spec2);
            ins.addBindValue(src.spec3);
            ins.addBindValue(src.spec4);
            ins.addBindValue(src.num1);
            ins.addBindValue(src.notes.isEmpty() ? QVariant() : QVariant(src.notes));
            ins.addBindValue(src.inventoryNumber);
            ins.addBindValue(src.purchaseDate);
            ins.addBindValue(src.price);
            ins.addBindValue(src.warrantyUntil);
            ins.addBindValue(src.supplierId.isEmpty()
                                 ? QVariant() : QVariant(src.supplierId));
            ins.addBindValue(src.status.isEmpty()
                                 ? QVariant() : QVariant(src.status));
            ins.addBindValue(src.port.isEmpty() ? QVariant() : QVariant(src.port));
            ins.addBindValue(src.slot.isEmpty() ? QVariant() : QVariant(src.slot));
            if (!ins.exec()) {
                result.errors << QStringLiteral(
                    "INSERT комплектующей в родителя не удался: %1")
                    .arg(ins.lastError().text());
                ok = false;
                break;
            }
        }

        if (!ok)
            break;

        // Комплектующие ребёнка больше не нужны (перенесены родителю).
        DbQuery delComp(connection);
        delComp.prepare(QStringLiteral(
            "DELETE FROM equipment_components WHERE equipment_id = ?"));
        delComp.addBindValue(child.id);
        if (!delComp.exec()) {
            result.errors << QStringLiteral("DELETE комплектующих не удался: %1")
                .arg(delComp.lastError().text());
            ok = false;
            break;
        }

        // Ремонты и заметки ребёнка -> родитель (under_prn переносит
        // Remont/Zametki; при split мы их не трогали).
        DbQuery rep(connection);
        rep.prepare(QStringLiteral(
            "UPDATE repairs SET equipment_id = ? WHERE equipment_id = ?"));
        rep.addBindValue(parentId);
        rep.addBindValue(child.id);
        if (rep.exec())
            result.repairsMoved += rep.numRowsAffected();
        else {
            result.errors << QStringLiteral("UPDATE repairs не удался: %1")
                .arg(rep.lastError().text());
            ok = false;
            break;
        }

        DbQuery nte(connection);
        nte.prepare(QStringLiteral(
            "UPDATE notes SET equipment_id = ? WHERE equipment_id = ?"));
        nte.addBindValue(parentId);
        nte.addBindValue(child.id);
        if (nte.exec())
            result.notesMoved += nte.numRowsAffected();
        else {
            result.errors << QStringLiteral("UPDATE notes не удался: %1")
                .arg(nte.lastError().text());
            ok = false;
            break;
        }

        // Сама запись-ребёнок удаляется (FK CASCADE подчистит её историю).
        DbQuery delChild(connection);
        delChild.prepare(QStringLiteral("DELETE FROM equipment WHERE id = ?"));
        delChild.addBindValue(child.id);
        if (!delChild.exec()) {
            result.errors << QStringLiteral("DELETE записи ребёнка не удался: %1")
                .arg(delChild.lastError().text());
            ok = false;
            break;
        }

        ++result.merged;
    }

    if (!ok) {
        connection.rollback();
        return result;
    }
    if (!connection.commit()) {
        result.errors << QStringLiteral("COMMIT не удался: %1")
            .arg(connection.lastError().text());
        connection.rollback();
        return result;
    }

    db.logAction(QStringLiteral("merge_periphery"), QStringLiteral("equipment"),
                 parentId,
                 QStringLiteral("Объединить периферию (under_prn): возвращено %1, "
                                "ремонтов %2, заметок %3")
                     .arg(result.merged)
                     .arg(result.repairsMoved)
                     .arg(result.notesMoved));

    result.ok = true;
    return result;
}

// ---------------------------------------------------------------------
// Каскад наследования места детьми (VB: UPDATE … WHERE PCL = sCOUNT)
// ---------------------------------------------------------------------
bool cascadeMove(const QString &parentId, const QString &newLocationId,
                 const QString &newContainerId, int *affected)
{
    if (affected)
        *affected = 0;
    if (parentId.trimmed().isEmpty()) {
        qWarning() << "PeripheryOps::cascadeMove: пустой id родителя";
        return false;
    }

    DbQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral(
        "UPDATE equipment SET location_id = ?, container_id = ?, "
        "updated_at = CURRENT_TIMESTAMP WHERE parent_equipment_id = ?"));
    q.addBindValue(newLocationId.isEmpty() ? QVariant() : QVariant(newLocationId));
    q.addBindValue(newContainerId.isEmpty() ? QVariant() : QVariant(newContainerId));
    q.addBindValue(parentId);
    if (!q.exec()) {
        qWarning() << "PeripheryOps::cascadeMove:" << q.lastError().text();
        return false;
    }
    if (affected)
        *affected = q.numRowsAffected();
    return true;
}

// ---------------------------------------------------------------------
// ПК места (включая вложенные локации) - для массовых операций
// ---------------------------------------------------------------------
QStringList pcIdsForLocation(const QString &locationId, QString *errorOut)
{
    QStringList ids;
    if (errorOut)
        errorOut->clear();
    if (locationId.trimmed().isEmpty())
        return ids;

    // Рекурсивная подвыборка subtree локации + критерий ПК тот же, что и
    // в дереве/подключении: category pc/server либо legacy_type_tag=PC.
    DbQuery q = dbu::select(QStringLiteral(
        "WITH RECURSIVE sub(id) AS ( "
        "  SELECT id FROM locations WHERE id = ? "
        "  UNION ALL "
        "  SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id "
        ") "
        "SELECT DISTINCT e.id FROM equipment e "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "JOIN sub s ON e.location_id = s.id "
        "WHERE COALESCE(e.is_written_off, 0) = 0 "
        "  AND (COALESCE(et.category, '') IN ('pc', 'server') "
        "       OR COALESCE(e.category, '') IN ('pc', 'server') "
        "       OR UPPER(COALESCE(e.legacy_type_tag, '')) = 'PC') "
        "ORDER BY e.id"), { locationId });

    if (q.lastError().isValid()) {
        if (errorOut)
            *errorOut = q.lastError().text();
        qWarning() << "PeripheryOps::pcIdsForLocation:" << q.lastError().text();
        return ids;
    }
    while (q.next())
        ids << q.value(0).toString();
    return ids;
}

} // namespace PeripheryOps
