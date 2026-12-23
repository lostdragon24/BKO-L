#include "equipmenttreemodel.h"
#include "equipmentitem.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "peripheryops.h"          // Этап 4: каскад наследования места детьми

#include <QApplication>
#include <QColor>
#include <QDate>
#include <QDebug>
#include <QFont>
#include <QHash>
#include <QInputDialog>
#include <QLineEdit>
#include <QMimeData>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include <functional>
#include "database/dbquery.h"

namespace {

const QString kMimeEquipmentId = QStringLiteral("application/x-equipment-id");

/** Проверить наличие колонки в таблице (SQLite/MySQL). */
bool columnExists(const QString &table, const QString &column)
{
    return DatabaseManager::instance().columnExists(table, column);
}

/** id техники, переносимой в QMimeData (кастомный MIME-тип). */
QString draggedEquipmentId(const QMimeData *data)
{
    if (!data)
        return QString();
    if (data->hasFormat(kMimeEquipmentId))
        return QString::fromUtf8(data->data(kMimeEquipmentId)).trimmed();
    return QString();
}

/** ПК-хост (цель drop подключения периферии, spec §21): category
 *  pc/server либо legacy_type_tag=PC. */
bool isPcHostItem(EquipmentItem *item)
{
    if (!item)
        return false;
    const QString cat = item->category().trimmed().toLower();
    const QString tag = item->legacyTypeTag().trimmed().toUpper();
    return tag == QLatin1String("PC")
        || cat == QLatin1String("pc")
        || cat == QLatin1String("server");
}

QString locationIconForType(const QString &type)
{
    if (type == QLatin1String("territory"))  return QStringLiteral("🌍 ");
    if (type == QLatin1String("building"))   return QStringLiteral("🏢 ");
    if (type == QLatin1String("floor"))      return QStringLiteral("🪜 ");
    if (type == QLatin1String("room"))       return QStringLiteral("🚪 ");
    if (type == QLatin1String("department")) return QStringLiteral("🏬 ");
    if (type == QLatin1String("warehouse"))  return QStringLiteral("🏭 ");
    return QStringLiteral("📍 ");
}

QString containerIcon(const QString &type)
{
    if (type == QLatin1String("server_rack")) return QStringLiteral("🗄️ ");
    if (type == QLatin1String("cabinet"))     return QStringLiteral("🗃️ ");
    if (type == QLatin1String("ups"))         return QStringLiteral("🔋 ");
    if (type == QLatin1String("patch_panel")) return QStringLiteral("🔌 ");
    return QStringLiteral("📦 ");
}

QString statusLabel(const QString &status)
{
    if (status == QLatin1String("working"))     return QObject::tr("В работе");
    if (status == QLatin1String("repair"))      return QObject::tr("В ремонте");
    if (status == QLatin1String("storage"))     return QObject::tr("На складе");
    if (status == QLatin1String("broken"))      return QObject::tr("Неисправно");
    if (status == QLatin1String("written_off")) return QObject::tr("Списано");
    if (status.isEmpty())                       return QObject::tr("Без статуса");
    return status;
}

QString categoryLabel(const QString &category)
{
    if (category == QLatin1String("pc"))         return QObject::tr("Компьютеры");
    if (category == QLatin1String("server"))     return QObject::tr("Серверы");
    if (category == QLatin1String("printer"))    return QObject::tr("Печатающая техника");
    if (category == QLatin1String("network"))    return QObject::tr("Сетевое оборудование");
    if (category == QLatin1String("ups"))        return QObject::tr("ИБП");
    if (category == QLatin1String("monitor"))    return QObject::tr("Мониторы");
    if (category == QLatin1String("peripheral")) return QObject::tr("Периферия");
    if (category == QLatin1String("scanner"))    return QObject::tr("Сканеры");
    if (category.isEmpty() || category == QLatin1String("other"))
        return QObject::tr("Прочее");
    return category;
}

/** Универсальное преобразование значения БД в bool (0/1, "0"/"1", -1 Access). */
bool toBool(const QVariant &value)
{
    if (!value.isValid() || value.isNull())
        return false;
    if (value.typeId() == QMetaType::Bool)
        return value.toBool();
    const QString s = value.toString().trimmed().toLower();
    if (s.isEmpty())
        return false;
    if (s == QLatin1String("0") || s == QLatin1String("false") ||
        s == QLatin1String("no") || s == QLatin1String("off"))
        return false;
    return true; // "1", "true", "-1" (Access)
}

struct LocationRecord {
    QString id;
    QString parentId;
    QString name;
    QString type;
};

struct ContainerRecord {
    QString id;
    QString name;
    QString type;
    QString model;
    QString locationId;
    QString parentId;
};

struct EquipmentRecord {
    QString id;
    QString inventoryNumber;
    QString serialNumber;
    QString networkName;
    QString alias;              // оборудование.alias (PSEVDONIM)
    QString ipAddress;
    QString model;
    QString status;
    QString category;
    QString responsibleId;
    QString responsibleName;
    QString locationId;
    QString containerId;
    QString parentEquipmentId;  // equipment.parent_equipment_id (PCL)
    QString typeName;
    QString icon;
    QString typeCategory;
    QString manufacturerName;
    QString legacyTag;
    QString placement;
    QString searchText;
    QString toolTip;
    QString displayText;        // сформированный текст узла (без счётчика детей)
    bool writtenOff = false;
    bool notWorking = false;
};

} // namespace

// Данные ленивой загрузки. Записи техники читаются одним запросом (это
// дёшево), а узлы дерева создаются только при раскрытии ветви. Так старт
// на базе 2000+ единиц не строит и не разворачивает всё дерево.
struct EquipmentTreeModel::LazyData
{
    QList<EquipmentRecord> records;
    QHash<QString, int> recordIndex;          // id техники -> индекс в records
    QHash<QString, QStringList> pending;      // ключ узла -> id техники
    QHash<QString, QString> parentKey;        // id техники -> ключ родителя
    QHash<QString, int> pclSubtreeCount;      // id -> техника в PCL-ветке
    QHash<QString, QString> locationPath;     // id локации -> полный путь
    QHash<QString, QString> containerName;    // id контейнера -> имя
    QHash<QString, QString> containerLocation;// id контейнера -> id локации
    QHash<QString, int> openRepairCount;      // id техники -> открытых ремонтов
};

// ---------------------------------------------------------------------
// Конструктор / деструктор
// ---------------------------------------------------------------------
EquipmentTreeModel::EquipmentTreeModel(QObject *parent)
    : QAbstractItemModel(parent)
    , rootItem(new EquipmentItem({tr("Наименование")}))
    , m_showWrittenOff(false)
    , m_groupMode(ByLocation)
    , m_namingMode(NetAndAlias)
    , m_childrenSort(AliasFirst)
    , m_lazy(new LazyData)
{
    // Данные грузятся явно через loadFromDatabase().
}

EquipmentTreeModel::~EquipmentTreeModel()
{
    delete rootItem;
}

// ---------------------------------------------------------------------
// Загрузка данных
// ---------------------------------------------------------------------
void EquipmentTreeModel::loadFromDatabase()
{
    // Настройки вида дерева читаются из app_config при каждой загрузке
    // (актуальны после смены через меню Вид).
    DatabaseManager &dbcfg = DatabaseManager::instance();
    m_namingMode = namingModeFromConfig(dbcfg.configValue(namingModeKey()));
    m_childrenSort = childrenSortFromConfig(dbcfg.configValue(childrenSortKey()));
    m_showWrittenOff = toBool(dbcfg.configValue(showWrittenOffKey(),
                                                QStringLiteral("0")));
    // Обратная связь: дополнения имени ((инв№), - модель) -
    // опциональны, по умолчанию компактная подпись по режиму имён.
    m_showInventory = toBool(dbcfg.configValue(showInventoryKey(),
                                                QStringLiteral("0")));
    m_showModel = toBool(dbcfg.configValue(showModelKey(),
                                           QStringLiteral("0")));

    // Перед сбросом модели вид может сохранить
    // раскрытие узлов/выбор (MainWindow подключён к этим сигналам).
    emit reloadStarted();

    beginResetModel();

    delete rootItem;
    rootItem = new EquipmentItem({tr("Наименование")});
    rootItem->setLoadKey(QStringLiteral("root"));
    *m_lazy = LazyData();

    DatabaseManager &db = DatabaseManager::instance();

    const bool hasNotWorking = columnExists(QStringLiteral("equipment"),
                                            QStringLiteral("is_not_working"));
    const bool hasLegacyTag = columnExists(QStringLiteral("equipment"),
                                           QStringLiteral("legacy_type_tag"));
    const bool hasAlias = columnExists(QStringLiteral("equipment"),
                                       QStringLiteral("alias"));
    const bool hasParentEquipmentId = columnExists(
        QStringLiteral("equipment"), QStringLiteral("parent_equipment_id"));

    // Счётчик открытых ремонтов (spec §4 п.6, checkRemont): один запрос
    // с GROUP BY - без N+1 по узлам дерева. Условие открыт совпадает
    // с фильтром модуля ремонтов: is_closed=0, status IN open/in_progress.
    if (columnExists(QStringLiteral("repairs"), QStringLiteral("status"))) {
        DbQuery rq = db.exec(QStringLiteral(
            "SELECT equipment_id, COUNT(*) FROM repairs "
            "WHERE equipment_id IS NOT NULL AND COALESCE(is_closed,0) = 0 "
            "      AND status IN ('open','in_progress') "
            "GROUP BY equipment_id"));
        if (rq.isActive()) {
            while (rq.next())
                m_lazy->openRepairCount.insert(rq.value(0).toString(),
                                               rq.value(1).toInt());
        } else {
            qWarning() << "EquipmentTreeModel: запрос открытых ремонтов не удался:"
                       << rq.lastError().text();
        }
    }

    // --- 1. Техника. Один запрос с LEFT JOIN - техника с NULL/битым
    //        type_id не теряется, без N+1 по узлам дерева. -------------
    QString sql = QString(
        "SELECT e.id, e.inventory_number, e.serial_number, e.network_name, "
        "       e.ip_address, e.model, e.status, e.category, e.is_written_off, "
        "       e.responsible_id, e.location_id, e.container_id, "
        "       et.name AS type_name, et.icon_emoji AS type_icon, "
        "       et.category AS type_category, "
        "       rp.name AS responsible_name, m.name AS manufacturer_name, "
        "       %1 AS not_working, %2 AS legacy_tag, %3 AS alias, %4 AS parent_id "
        "FROM equipment e "
        "LEFT JOIN equipment_types et ON e.type_id = et.id "
        "LEFT JOIN responsible_persons rp ON e.responsible_id = rp.id "
        "LEFT JOIN manufacturers m ON e.manufacturer_id = m.id ")
        .arg(hasNotWorking ? QStringLiteral("e.is_not_working") : QStringLiteral("0"),
             hasLegacyTag   ? QStringLiteral("e.legacy_type_tag") : QStringLiteral("''"),
             hasAlias       ? QStringLiteral("e.alias") : QStringLiteral("''"),
             hasParentEquipmentId ? QStringLiteral("e.parent_equipment_id")
                                  : QStringLiteral("''"));
    if (!m_showWrittenOff)
        sql += QStringLiteral("WHERE IFNULL(e.is_written_off, 0) = 0 ");
    sql += QStringLiteral("ORDER BY e.inventory_number COLLATE NOCASE, "
                          "e.serial_number COLLATE NOCASE");

    {
        DbQuery q(db.database());
        if (!q.exec(sql)) {
            qCritical() << "EquipmentTreeModel: запрос техники не удался:"
                        << q.lastError().text();
            endResetModel();
            return;
        }
        while (q.next()) {
            EquipmentRecord r;
            r.id              = q.value(0).toString();
            r.inventoryNumber = q.value(1).toString();
            r.serialNumber    = q.value(2).toString();
            r.networkName     = q.value(3).toString();
            r.ipAddress       = q.value(4).toString();
            r.model           = q.value(5).toString();
            r.status          = q.value(6).toString();
            r.category        = q.value(7).toString();
            r.writtenOff      = toBool(q.value(8));
            r.responsibleId   = q.value(9).toString();
            r.locationId      = q.value(10).toString();
            r.containerId     = q.value(11).toString();
            r.typeName        = q.value(12).toString();
            r.icon            = q.value(13).toString();
            r.typeCategory    = q.value(14).toString();
            r.responsibleName = q.value(15).toString();
            r.manufacturerName= q.value(16).toString();
            r.notWorking      = toBool(q.value(17));
            r.legacyTag       = q.value(18).toString();
            r.alias           = q.value(19).toString();
            r.parentEquipmentId = q.value(20).toString();

            // PCL: пустая строка и 0 означают отсутствие родителя.
            const QString rawParent = r.parentEquipmentId.trimmed();
            if (rawParent.isEmpty() || rawParent == QLatin1String("0"))
                r.parentEquipmentId.clear();

            if (r.category.isEmpty())
                r.category = r.typeCategory.isEmpty() ? QStringLiteral("other")
                                                      : r.typeCategory;
            if (r.legacyTag.isEmpty())
                r.legacyTag = r.category;

            m_lazy->recordIndex.insert(r.id, m_lazy->records.size());
            m_lazy->records.append(r);
        }
    }

    // --- 2. Локации (для иерархии и подсказок размещения) -------------
    QList<LocationRecord> locations;
    QHash<QString, int> locIndex;
    {
        DbQuery q(db.database());
        if (!q.exec(QStringLiteral(
                "SELECT id, parent_id, name, type FROM locations "
                "ORDER BY sort_order, name COLLATE NOCASE"))) {
            qWarning() << "EquipmentTreeModel: запрос локаций не удался:"
                       << q.lastError().text();
        } else {
            while (q.next()) {
                LocationRecord n{ q.value(0).toString(), q.value(1).toString(),
                                  q.value(2).toString(), q.value(3).toString() };
                locIndex.insert(n.id, locations.size());
                locations.append(n);
            }
        }
    }

    std::function<QString(const QString&, int)> pathOf =
        [&](const QString &id, int depth) -> QString {
        if (id.isEmpty() || depth > 32 || !locIndex.contains(id))
            return QString();
        const auto cached = m_lazy->locationPath.constFind(id);
        if (cached != m_lazy->locationPath.constEnd())
            return cached.value();
        const LocationRecord &n = locations.value(locIndex.value(id));
        const QString parentPath = pathOf(n.parentId, depth + 1);
        const QString full = parentPath.isEmpty()
                                 ? n.name
                                 : parentPath + QStringLiteral(" / ") + n.name;
        m_lazy->locationPath.insert(id, full);
        return full;
    };
    for (int i = 0; i < locations.size(); ++i)
        pathOf(locations.at(i).id, 0);

    // --- 3. Контейнеры ------------------------------------------------
    QList<ContainerRecord> containers;
    QHash<QString, int> contIndex;
    {
        DbQuery q(db.database());
        if (!q.exec(QStringLiteral(
                "SELECT id, name, type, model, location_id, parent_container_id "
                "FROM containers ORDER BY name COLLATE NOCASE"))) {
            qWarning() << "EquipmentTreeModel: запрос контейнеров не удался:"
                       << q.lastError().text();
        } else {
            while (q.next()) {
                ContainerRecord n{ q.value(0).toString(), q.value(1).toString(),
                                   q.value(2).toString(), q.value(3).toString(),
                                   q.value(4).toString(), q.value(5).toString() };
                contIndex.insert(n.id, containers.size());
                m_lazy->containerName.insert(n.id, n.name);
                m_lazy->containerLocation.insert(n.id, n.locationId);
                containers.append(n);
            }
        }
    }

    // --- 4. Верхний уровень дерева (группы/локации/контейнеры) ---------
    // Узлы техники здесь ещё не создаются: для каждого структурного узла
    // запоминается ключ, по которому fetchMore() создаст его детей.
    QHash<QString, EquipmentItem*> locationItems;
    QHash<QString, EquipmentItem*> containerItems;
    QHash<QString, EquipmentItem*> groups;
    QHash<QString, QString> baseKeyOf;    // id техники -> ключ базового узла
    QHash<QString, QString> groupKeyOf;   // id техники -> ключ группы

    const auto setStructuralKey = [](EquipmentItem *item, const QString &key) {
        item->setLoadKey(key);
        item->setChildrenLoaded(true);
    };

    if (m_groupMode == ByLocation) {
        // Локации: дерево territory -> building -> floor -> room (и прочие типы).
        QHash<QString, QList<int>> locChildren;
        for (int i = 0; i < locations.size(); ++i)
            locChildren[locations.at(i).parentId].append(i);

        QSet<QString> visitedLocations;
        std::function<void(int, EquipmentItem*)> addLocation =
            [&](int idx, EquipmentItem *parent) {
            const LocationRecord &n = locations.at(idx);
            if (visitedLocations.contains(n.id))
                return;
            visitedLocations.insert(n.id);

            QList<QVariant> d;
            d << (locationIconForType(n.type) + n.name);
            auto *item = new EquipmentItem(d, parent);
            item->setId(n.id);
            item->setType(n.type.isEmpty() ? QStringLiteral("room") : n.type);
            setStructuralKey(item, QStringLiteral("loc:") + n.id);
            locationItems.insert(n.id, item);

            const QList<int> children = locChildren.value(n.id);
            for (int child : children)
                addLocation(child, item);
        };
        for (int i = 0; i < locations.size(); ++i) {
            const QString &parentId = locations.at(i).parentId;
            if (parentId.isEmpty() || !locIndex.contains(parentId))
                addLocation(i, rootItem);
        }
        // Локации с битой/циклической цепочкой родителей - в корень.
        for (int i = 0; i < locations.size(); ++i) {
            if (!locationItems.contains(locations.at(i).id))
                addLocation(i, rootItem);
        }

        // Узел Без размещения создаётся лениво.
        EquipmentItem *ungrouped = nullptr;
        auto ensureUngrouped = [&]() -> EquipmentItem* {
            if (!ungrouped) {
                QList<QVariant> d;
                d << tr("📭 Без размещения");
                ungrouped = new EquipmentItem(d, rootItem);
                ungrouped->setType(QStringLiteral("ungrouped"));
                setStructuralKey(ungrouped, QStringLiteral("ungrouped"));
            }
            return ungrouped;
        };

        // Контейнеры (в т.ч. вложенные).
        QHash<QString, QList<int>> contChildren;
        for (int i = 0; i < containers.size(); ++i)
            contChildren[containers.at(i).parentId].append(i);

        std::function<void(int, EquipmentItem*)> addContainer =
            [&](int idx, EquipmentItem *parent) {
            const ContainerRecord &c = containers.at(idx);
            if (containerItems.contains(c.id))
                return;

            QString text = containerIcon(c.type) + c.name;
            if (!c.model.isEmpty())
                text += QStringLiteral(" (") + c.model + QLatin1Char(')');

            QList<QVariant> d;
            d << text;
            auto *item = new EquipmentItem(d, parent);
            item->setId(c.id);
            item->setType(QStringLiteral("container"));
            item->setEquipmentType(c.type);
            item->setIsContainer(true);
            setStructuralKey(item, QStringLiteral("cont:") + c.id);
            containerItems.insert(c.id, item);

            const QList<int> children = contChildren.value(c.id);
            for (int child : children)
                addContainer(child, item);
        };

        // Корневые контейнеры.
        for (int i = 0; i < containers.size(); ++i) {
            const ContainerRecord &c = containers.at(i);
            const bool rootContainer = c.parentId.isEmpty() || !contIndex.contains(c.parentId);
            if (!rootContainer)
                continue;
            EquipmentItem *parent = locationItems.value(c.locationId, nullptr);
            if (!parent)
                parent = ensureUngrouped();
            addContainer(i, parent);
        }
        // Контейнеры с битой/циклической цепочкой родителей.
        for (int i = 0; i < containers.size(); ++i) {
            if (containerItems.contains(containers.at(i).id))
                continue;
            EquipmentItem *parent = locationItems.value(containers.at(i).locationId, nullptr);
            if (!parent)
                parent = ensureUngrouped();
            addContainer(i, parent);
        }

        // Базовое размещение техники: контейнер -> локация -> Без размещения.
        for (const EquipmentRecord &r : m_lazy->records) {
            if (containerItems.contains(r.containerId)) {
                baseKeyOf.insert(r.id, QStringLiteral("cont:") + r.containerId);
            } else if (locationItems.contains(r.locationId)) {
                baseKeyOf.insert(r.id, QStringLiteral("loc:") + r.locationId);
            } else {
                ensureUngrouped();
                baseKeyOf.insert(r.id, QStringLiteral("ungrouped"));
            }
        }
    } else if (m_groupMode == Flat) {
        // Плоский список - это и есть весь список техники; верхний уровень
        // создаётся сразу, отложенными остаются только PCL-дети.
        for (const EquipmentRecord &r : m_lazy->records)
            baseKeyOf.insert(r.id, QStringLiteral("root"));
    } else {
        // Групповые режимы: группа -> техника.
        auto groupFor = [&](const QString &key, const QString &label) -> EquipmentItem* {
            auto it = groups.constFind(key);
            if (it != groups.constEnd())
                return it.value();
            QList<QVariant> d;
            d << label;
            auto *g = new EquipmentItem(d, rootItem);
            g->setType(QStringLiteral("group"));
            g->setId(key);
            setStructuralKey(g, QStringLiteral("group:") + key);
            groups.insert(key, g);
            return g;
        };

        for (const EquipmentRecord &r : m_lazy->records) {
            QString key;
            QString label;
            if (m_groupMode == ByType) {
                key = r.typeName.isEmpty() ? QStringLiteral("__none__") : r.typeName;
                label = r.typeName.isEmpty() ? tr("Без типа") : r.typeName;
                if (!r.icon.isEmpty())
                    label.prepend(r.icon + QLatin1Char(' '));
            } else if (m_groupMode == ByResponsible) {
                key = r.responsibleId.isEmpty() ? QStringLiteral("__none__") : r.responsibleId;
                label = r.responsibleName.isEmpty() ? tr("Без ответственного")
                                                    : r.responsibleName;
            } else if (m_groupMode == ByStatus) {
                if (r.writtenOff) {
                    key = QStringLiteral("written_off");
                    label = statusLabel(QStringLiteral("written_off"));
                } else {
                    key = r.status.isEmpty() ? QStringLiteral("__none__") : r.status;
                    label = statusLabel(r.status);
                }
            } else { // ByCategory
                key = r.category.isEmpty() ? QStringLiteral("other") : r.category;
                label = categoryLabel(r.category);
            }
            groupKeyOf.insert(r.id, key);
            groupFor(key, label);
            baseKeyOf.insert(r.id, QStringLiteral("group:") + key);
        }
    }

    // --- 5. PCL: техника под родителем и отложенные списки -------------
    QHash<QString, QString> parentOf;   // id -> parent_equipment_id (PCL)
    for (const EquipmentRecord &r : m_lazy->records)
        parentOf.insert(r.id, r.parentEquipmentId);

    // Резолвинг цепочки PCL: 1 - прикрепить к родителю; 2 - цикл/висящая
    // цепочка (рисовать по месту); 3 - якорь без PCL (рисовать по месту).
    QHash<QString, int> attachState;    // 0 = в обработке (детектор циклов)
    std::function<int(const QString&)> resolveAttach = [&](const QString &id) -> int {
        auto it = attachState.constFind(id);
        if (it != attachState.constEnd())
            return it.value() == 0 ? 2 : it.value();  // повторный вход -> цикл
        const QString pid = parentOf.value(id);
        if (pid.isEmpty() || !m_lazy->recordIndex.contains(pid)) {
            attachState.insert(id, 3);   // якорная техника (по месту)
            return 3;
        }
        attachState.insert(id, 0);
        const int parentState = resolveAttach(pid);
        // Цепочка до якоря не доходит - вся ветка рисуется по месту.
        const int state = (parentState == 2) ? 2 : 1;
        attachState.insert(id, state);
        return state;
    };
    for (const EquipmentRecord &r : m_lazy->records)
        resolveAttach(r.id);

    for (const EquipmentRecord &r : m_lazy->records) {
        const QString key = attachState.value(r.id) == 1
                                ? QStringLiteral("eq:") + parentOf.value(r.id)
                                : baseKeyOf.value(r.id, QStringLiteral("root"));
        m_lazy->parentKey.insert(r.id, key);
        if (key == QLatin1String("root"))
            continue;   // плоский список создаётся сразу (см. ниже)
        m_lazy->pending[key].append(r.id);
    }

    // Сортировка дочерней периферии (spec §4 п.3, Tree_S):
    // Tree_S=0 -> PSEVDONIM, tiptehn; Tree_S=1 -> tiptehn, PSEVDONIM.
    const bool typeFirst = (m_childrenSort == TypeFirst);
    for (auto it = m_lazy->pending.begin(); it != m_lazy->pending.end(); ++it) {
        if (!it.key().startsWith(QStringLiteral("eq:")))
            continue;
        std::stable_sort(it.value().begin(), it.value().end(),
                         [&](const QString &leftId, const QString &rightId) {
            const EquipmentRecord *x = nullptr;
            const EquipmentRecord *y = nullptr;
            const int xi = m_lazy->recordIndex.value(leftId, -1);
            const int yi = m_lazy->recordIndex.value(rightId, -1);
            if (xi >= 0 && xi < m_lazy->records.size())
                x = &m_lazy->records.at(xi);
            if (yi >= 0 && yi < m_lazy->records.size())
                y = &m_lazy->records.at(yi);
            if (!x || !y)
                return leftId < rightId;
            const QString kx1 = typeFirst ? x->legacyTag : x->alias;
            const QString ky1 = typeFirst ? y->legacyTag : y->alias;
            const int c = kx1.compare(ky1, Qt::CaseInsensitive);
            if (c != 0)
                return c < 0;
            const QString kx2 = typeFirst ? x->alias : x->legacyTag;
            const QString ky2 = typeFirst ? y->alias : y->legacyTag;
            return kx2.compare(ky2, Qt::CaseInsensitive) < 0;
        });
    }

    // Размер PCL-ветки каждой единицы (для счётчиков (N шт.)):
    // родитель + все его периферийные дети рекурсивно.
    QHash<QString, QStringList> pclChildren;
    for (const EquipmentRecord &r : m_lazy->records) {
        const QString key = m_lazy->parentKey.value(r.id);
        if (key.startsWith(QStringLiteral("eq:")))
            pclChildren[key.mid(3)].append(r.id);
    }
    QHash<QString, int> pclCountMemo;
    std::function<int(const QString &)> countPcl =
        [&](const QString &id) -> int {
        const auto memo = pclCountMemo.constFind(id);
        if (memo != pclCountMemo.constEnd())
            return memo.value();
        int total = 1;   // сама единица техники
        for (const QString &child : pclChildren.value(id))
            total += countPcl(child);
        pclCountMemo.insert(id, total);
        return total;
    };
    for (const EquipmentRecord &r : m_lazy->records)
        m_lazy->pclSubtreeCount.insert(r.id, countPcl(r.id));

    // Плоский список: создаём верхний уровень сразу. При ленивом создании
    // вид не показал бы ни одной строки до раскрытия корня, а плоский
    // режим по смыслу и есть весь перечень техники.
    if (m_groupMode == Flat) {
        for (const EquipmentRecord &r : m_lazy->records) {
            if (m_lazy->parentKey.value(r.id) == QLatin1String("root"))
                createEquipmentItem(r.id, rootItem);
        }
    }

    // --- 6. Ленивые узлы и счётчики ------------------------------------
    std::function<void(EquipmentItem*)> applyLazyState =
        [&](EquipmentItem *item) {
        const QString key = item->loadKey();
        item->setChildrenLoaded(key.isEmpty() || !m_lazy->pending.contains(key));
        for (int i = 0; i < item->childCount(); ++i)
            applyLazyState(item->child(i));
    };
    applyLazyState(rootItem);

    // Рекурсивно: дети-периферия под ПК тоже относятся к месту/группе.
    std::function<int(EquipmentItem*)> countNode = [&](EquipmentItem *node) -> int {
        int total = 0;
        for (int i = 0; i < node->childCount(); ++i)
            total += countNode(node->child(i));
        const QStringList pending = m_lazy->pending.value(node->loadKey());
        for (const QString &id : pending)
            total += m_lazy->pclSubtreeCount.value(id, 1);
        return total;
    };
    for (int i = 0; i < rootItem->childCount(); ++i) {
        EquipmentItem *child = rootItem->child(i);
        if (child->type() == QLatin1String("equipment"))
            continue;   // плоский режим: счётчик не нужен
        const int total = countNode(child);
        if (total > 0)
            child->appendChildCount(total);
    }

    endResetModel();

    // Вид восстанавливает раскрытие/выбор.
    emit reloadFinished();
}

// ---------------------------------------------------------------------
// QAbstractItemModel
// ---------------------------------------------------------------------
QModelIndex EquipmentTreeModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return QModelIndex();

    EquipmentItem *parentItem = parent.isValid()
                                    ? static_cast<EquipmentItem*>(parent.internalPointer())
                                    : rootItem;

    if (EquipmentItem *childItem = parentItem->child(row))
        return createIndex(row, column, childItem);
    return QModelIndex();
}

QModelIndex EquipmentTreeModel::parent(const QModelIndex &index) const
{
    if (!index.isValid())
        return QModelIndex();

    EquipmentItem *childItem = static_cast<EquipmentItem*>(index.internalPointer());
    EquipmentItem *parentItem = childItem->parentItem();

    if (!parentItem || parentItem == rootItem)
        return QModelIndex();

    return createIndex(parentItem->row(), 0, parentItem);
}

int EquipmentTreeModel::rowCount(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return 0;

    EquipmentItem *parentItem = parent.isValid()
                                    ? static_cast<EquipmentItem*>(parent.internalPointer())
                                    : rootItem;
    return parentItem->childCount();
}

int EquipmentTreeModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return 1;
}

// ---------------------------------------------------------------------
// Ленивая загрузка ветвей
// ---------------------------------------------------------------------
bool EquipmentTreeModel::hasChildren(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return false;
    return rowCount(parent) > 0 || canFetchMore(parent);
}

bool EquipmentTreeModel::canFetchMore(const QModelIndex &parent) const
{
    if (!m_lazy || parent.column() > 0)
        return false;
    const EquipmentItem *item = parent.isValid()
                                    ? static_cast<EquipmentItem*>(parent.internalPointer())
                                    : rootItem;
    if (!item || item->childrenLoaded())
        return false;
    return !m_lazy->pending.value(item->loadKey()).isEmpty();
}

void EquipmentTreeModel::fetchMore(const QModelIndex &parent)
{
    if (!m_lazy)
        return;
    EquipmentItem *parentItem = parent.isValid()
                                    ? static_cast<EquipmentItem*>(parent.internalPointer())
                                    : rootItem;
    if (!parentItem || parentItem->childrenLoaded())
        return;

    const QStringList ids = m_lazy->pending.value(parentItem->loadKey());
    if (ids.isEmpty()) {
        parentItem->setChildrenLoaded(true);
        return;
    }

    const int first = parentItem->childCount();
    // Помечаем узел загруженным ДО вставки: сигналы rowsAboutToBeInserted
    // могут вызвать canFetchMore() у того же узла и запустить fetchMore
    // повторно.
    parentItem->setChildrenLoaded(true);
    beginInsertRows(parent, first, first + ids.size() - 1);
    for (const QString &id : ids)
        createEquipmentItem(id, parentItem);
    endInsertRows();
}

QModelIndex EquipmentTreeModel::indexForItem(EquipmentItem *item) const
{
    if (!item || item == rootItem)
        return QModelIndex();
    return createIndex(item->row(), 0, item);
}

EquipmentItem *EquipmentTreeModel::findItemByLoadKey(EquipmentItem *node,
                                                     const QString &key) const
{
    if (!node)
        return nullptr;
    if (node->loadKey() == key)
        return node;
    for (int i = 0; i < node->childCount(); ++i) {
        if (EquipmentItem *found = findItemByLoadKey(node->child(i), key))
            return found;
    }
    return nullptr;
}

EquipmentItem *EquipmentTreeModel::findItemById(EquipmentItem *node,
                                                const QString &id) const
{
    if (!node || id.isEmpty())
        return nullptr;
    if (!node->id().isEmpty() && node->id() == id)
        return node;
    for (int i = 0; i < node->childCount(); ++i) {
        if (EquipmentItem *found = findItemById(node->child(i), id))
            return found;
    }
    return nullptr;
}

QModelIndex EquipmentTreeModel::ensureItemLoaded(const QString &nodeId)
{
    if (!m_lazy || nodeId.isEmpty())
        return QModelIndex();

    // Узел уже создан (локация, контейнер, группа или загруженная техника).
    if (EquipmentItem *item = findItemById(rootItem, nodeId))
        return indexForItem(item);

    // Не создана только техника: грузим цепочку её предков и одну ветку.
    if (!m_lazy->recordIndex.contains(nodeId))
        return QModelIndex();

    const QString parentKey = m_lazy->parentKey.value(nodeId);
    QModelIndex parentIndex;
    if (parentKey == QLatin1String("root")) {
        parentIndex = QModelIndex();
    } else if (parentKey.startsWith(QStringLiteral("eq:"))) {
        parentIndex = ensureItemLoaded(parentKey.mid(3));
        if (!parentIndex.isValid())
            return QModelIndex();
    } else {
        EquipmentItem *parentItem = findItemByLoadKey(rootItem, parentKey);
        if (!parentItem)
            return QModelIndex();
        parentIndex = indexForItem(parentItem);
    }

    if (canFetchMore(parentIndex))
        fetchMore(parentIndex);

    if (EquipmentItem *item = findItemById(rootItem, nodeId))
        return indexForItem(item);
    return QModelIndex();
}

void EquipmentTreeModel::ensureAllLoaded()
{
    if (!m_lazy)
        return;
    std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &parent) {
        while (canFetchMore(parent))
            fetchMore(parent);
        const int rows = rowCount(parent);
        for (int i = 0; i < rows; ++i)
            walk(index(i, 0, parent));
    };
    walk(QModelIndex());
}

EquipmentItem *EquipmentTreeModel::createEquipmentItem(const QString &equipmentId,
                                                       EquipmentItem *parentItem) const
{
    if (!m_lazy || !parentItem)
        return nullptr;
    const int idx = m_lazy->recordIndex.value(equipmentId, -1);
    if (idx < 0 || idx >= m_lazy->records.size())
        return nullptr;
    const EquipmentRecord &r = m_lazy->records.at(idx);

    // --- Размещение ---------------------------------------------------
    QString placement;
    if (!r.containerId.isEmpty()) {
        const QString containerName = m_lazy->containerName.value(r.containerId);
        placement = containerName.isEmpty() ? tr("Контейнер") : containerName;
        const QString cPath = m_lazy->locationPath.value(
            m_lazy->containerLocation.value(r.containerId));
        if (!cPath.isEmpty())
            placement += QStringLiteral(" (") + cPath + QLatin1Char(')');
    } else if (!r.locationId.isEmpty()) {
        placement = m_lazy->locationPath.value(r.locationId);
    }
    if (placement.isEmpty())
        placement = tr("Без размещения");

    // --- Подпись узла (Tree_S: режим имён + необязательные дополнения) -
    QString display = r.icon;
    if (!display.isEmpty() && !display.endsWith(QLatin1Char(' ')))
        display += QLatin1Char(' ');
    display += equipmentDisplayName(r.networkName, r.alias);
    if (m_showInventory && !r.inventoryNumber.isEmpty())
        display += QStringLiteral(" (") + r.inventoryNumber + QLatin1Char(')');
    if (m_showModel && !r.model.isEmpty())
        display += QStringLiteral(" - ") + r.model;
    const int openRepairs = m_lazy->openRepairCount.value(r.id, 0);
    if (openRepairs > 0)
        display += QStringLiteral(" 🔧%1").arg(openRepairs);
    if (r.status == QLatin1String("storage"))
        display += QStringLiteral(" 📦 На складе");

    // --- Подсказка (полные реквизиты; spec §4) ------------------------
    const QString dash = QStringLiteral("-");
    QStringList tip;
    tip << tr("Инвентарный №: %1")
               .arg(r.inventoryNumber.isEmpty() ? dash : r.inventoryNumber);
    tip << tr("Серийный №: %1")
               .arg(r.serialNumber.isEmpty() ? dash : r.serialNumber);
    tip << tr("Сетевое имя: %1")
               .arg(r.networkName.isEmpty() ? dash : r.networkName);
    tip << tr("IP-адрес: %1")
               .arg(r.ipAddress.isEmpty() ? dash : r.ipAddress);
    tip << tr("Модель: %1")
               .arg(r.model.isEmpty() ? dash : r.model);
    tip << tr("Ответственный: %1")
               .arg(r.responsibleName.isEmpty() ? dash : r.responsibleName);
    tip << tr("Размещение: %1").arg(placement);
    tip << tr("Статус: %1").arg(statusLabel(r.status));
    const QString toolTip = tip.join(QLatin1Char('\n'));

    // --- Поиск по всем вариантам имени (spec §4 п.3) ------------------
    const QString searchText =
        QStringList{ r.inventoryNumber, r.networkName, r.alias, r.serialNumber,
                     r.ipAddress, r.responsibleName, r.model, r.typeName,
                     r.legacyTag }
            .join(QLatin1Char(' '))
            .simplified();

    QList<QVariant> d;
    d << display;
    auto *item = new EquipmentItem(d, parentItem);
    item->setId(r.id);
    item->setType(QStringLiteral("equipment"));
    item->setEquipmentType(r.typeName);
    item->setAlias(r.alias);
    item->setLegacyTypeTag(r.legacyTag);
    item->setCategory(r.category);
    item->setStatus(r.status);
    item->setWrittenOff(r.writtenOff);
    item->setNotWorking(r.notWorking);
    item->setSearchText(searchText);
    item->setToolTip(toolTip);
    item->setLoadKey(QStringLiteral("eq:") + r.id);
    item->setChildrenLoaded(!m_lazy->pending.contains(item->loadKey()));
    return item;
}

QVariant EquipmentTreeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return QVariant();

    EquipmentItem *item = static_cast<EquipmentItem*>(index.internalPointer());
    if (!item)
        return QVariant();

    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
        return item->data(index.column());

    case Qt::DecorationRole:
        return QVariant();

    case Qt::FontRole:
        if (item->type() == QLatin1String("equipment")) {
            // Спецификация §4 п.6 (checkOther): списанная техника -
            // зачёркивание (Spisan=блек/strikeout) поверх серой окраски.
            if (item->isWrittenOff()) {
                QFont crossed;
                crossed.setStrikeOut(true);
                return crossed;
            }
        }
        if (item->type() == QLatin1String("equipment") && item->isNotWorking()) {
            QFont font;
            font.setBold(true);
            return font;
        }
        if (item->type() == QLatin1String("territory")
            || item->type() == QLatin1String("building")) {
            QFont font;
            font.setBold(true);
            return font;
        }
        return QVariant();

    case Qt::ForegroundRole:
        if (item->type() == QLatin1String("equipment")) {
            // По spec §4 п.5 окраска NET-узлов (n_set): Off -> красный,
            // Defective -> синий, иначе зелёный. Списанная техника
            // (Spisan) сохраняет устойчивую серую окраску.
            const bool isNetwork =
                item->category() == QLatin1String("network") ||
                item->legacyTypeTag() == QLatin1String("NET");
            if (item->isWrittenOff())
                return QColor(128, 128, 128);          // серый - списано
            if (item->status() == QLatin1String("storage"))
                return QColor(0, 90, 160);             // синий - на складе
            if (isNetwork) {
                if (item->status() == QLatin1String("broken"))
                    return QColor(255, 0, 0);          // красный - Off
                if (item->status() == QLatin1String("repair"))
                    return QColor(0, 0, 170);          // тёмно-синий - Defective
                if (item->status() == QLatin1String("working"))
                    return QColor(0, 128, 0);          // зелёный - работает
            }
            if (item->isNotWorking())
                return QColor(139, 0, 0);              // тёмно-красный - не в работе
            if (item->status() == QLatin1String("repair"))
                return QColor(255, 140, 0);            // оранжевый - в ремонте
        }
        return QVariant();

    case Qt::ToolTipRole:
        if (item->type() == QLatin1String("equipment"))
            return item->toolTip();
        return QVariant();

    case IdRole:
        return item->id();
    case NodeTypeRole:
        return item->type();
    case LegacyTypeRole:
        return item->legacyTypeTag();
    case CategoryRole:
        return item->category();
    case StatusRole:
        return item->status();
    case WrittenOffRole:
        return item->isWrittenOff();
    case NotWorkRole:
        return item->isNotWorking();
    case SearchTextRole:
        return item->searchText();
    }

    return QVariant();
}

Qt::ItemFlags EquipmentTreeModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::ItemIsDropEnabled;

    EquipmentItem *item = static_cast<EquipmentItem*>(index.internalPointer());
    Qt::ItemFlags itemFlags = QAbstractItemModel::flags(index);

    if (!item)
        return itemFlags;

    if (item->type() == QLatin1String("equipment")) {
        // Устройство на складе заморожено до возврата в учёт: карточка
        // заблокирована, поэтому перемещение по дереву и подключение
        // периферии тоже запрещены.
        if (item->status() == QLatin1String("storage")) {
            itemFlags &= ~Qt::ItemIsDragEnabled;
            itemFlags &= ~Qt::ItemIsDropEnabled;
        } else {
            // Технику можно тащить. Этап 4: на ПК-узлы (category pc/server
            // либо legacy_type_tag=PC) разрешён drop - подключение
            // периферии (PCL, spec §21 SAVE_DRAG_DROP).
            itemFlags |= Qt::ItemIsDragEnabled;
            if (isPcHostItem(item))
                itemFlags |= Qt::ItemIsDropEnabled;
        }
    } else if (item->type() == QLatin1String("territory") ||
               item->type() == QLatin1String("building") ||
               item->type() == QLatin1String("floor") ||
               item->type() == QLatin1String("room") ||
               item->type() == QLatin1String("container")) {
        itemFlags |= Qt::ItemIsDropEnabled;
    } else {
        itemFlags &= ~Qt::ItemIsDropEnabled;
    }

    return itemFlags;
}

QVariant EquipmentTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
        return rootItem->data(section);
    return QVariant();
}

// ---------------------------------------------------------------------
// Поиск
// ---------------------------------------------------------------------
QModelIndexList EquipmentTreeModel::search(const QString &text)
{
    QModelIndexList result;
    const QString needle = text.trimmed();
    if (needle.isEmpty())
        return result;

    // Поиск должен видеть всё дерево, а не только раскрытые ветви.
    ensureAllLoaded();

    QList<QModelIndex> queue;
    for (int r = 0; r < rowCount(QModelIndex()); ++r)
        queue << index(r, 0, QModelIndex());

    while (!queue.isEmpty()) {
        const QModelIndex idx = queue.takeFirst();
        EquipmentItem *item = static_cast<EquipmentItem*>(idx.internalPointer());
        if (item && item->type() == QLatin1String("equipment") &&
            item->searchText().contains(needle, Qt::CaseInsensitive)) {
            result << idx;
        }
        for (int r = 0; r < rowCount(idx); ++r)
            queue << index(r, 0, idx);
    }
    return result;
}

EquipmentItem *EquipmentTreeModel::findEquipmentItem(EquipmentItem *node, const QString &id) const
{
    if (!node)
        return nullptr;
    for (int i = 0; i < node->childCount(); ++i) {
        EquipmentItem *child = node->child(i);
        if (child->type() == QLatin1String("equipment") && child->id() == id)
            return child;
        if (EquipmentItem *found = findEquipmentItem(child, id))
            return found;
    }
    return nullptr;
}

// ---------------------------------------------------------------------
// Отображение списанной техники / режим группировки
// ---------------------------------------------------------------------
void EquipmentTreeModel::setShowWrittenOff(bool show)
{
    if (m_showWrittenOff == show)
        return;
    m_showWrittenOff = show;
    DatabaseManager::instance().setConfigValue(
        showWrittenOffKey(), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit showWrittenOffChanged(m_showWrittenOff);
    loadFromDatabase();
}

void EquipmentTreeModel::setGroupMode(GroupMode mode)
{
    if (m_groupMode == mode)
        return;
    m_groupMode = mode;
    emit groupModeChanged(m_groupMode);
    loadFromDatabase();
}

// ---------------------------------------------------------------------
// Режим имени узла / сортировка периферии (app_config)
// ---------------------------------------------------------------------
EquipmentTreeModel::NamingMode
EquipmentTreeModel::namingModeFromConfig(const QString &value)
{
    const QString v = value.trimmed().toLower();
    // Возвращаемые ini-значения 0/1/2 тоже принимаем (0 = both, 1 = net,
    // 2 = alias - как в оригинальном sTREENAME).
    if (v == QLatin1String("net") || v == QLatin1String("1"))
        return NetOnly;
    if (v == QLatin1String("alias") || v == QLatin1String("2"))
        return AliasOnly;
    return NetAndAlias;   // 'both', '0', пусто и всё остальное
}

EquipmentTreeModel::ChildrenSort
EquipmentTreeModel::childrenSortFromConfig(const QString &value)
{
    const QString v = value.trimmed().toLower();
    if (v == QLatin1String("1") || v == QLatin1String("type_alias") ||
        v == QLatin1String("type,alias") || v == QLatin1String("type"))
        return TypeFirst;
    return AliasFirst;   // '0', 'alias_type', пусто и всё остальное
}

QString EquipmentTreeModel::equipmentDisplayName(const QString &netName,
                                                 const QString &alias) const
{
    // sTREENAME: 0 -> NET_NAME (PSEVDONIM); 1 -> NET_NAME; 2 -> PSEVDONIM;
    // пустые значения -> NoName (sTREENAME, MOD_REF_TREE_2:365).
    const QString net = netName.trimmed().isEmpty()
                            ? tr("NoName") : netName.trimmed();
    const QString ali = alias.trimmed().isEmpty()
                            ? tr("NoName") : alias.trimmed();

    switch (m_namingMode) {
    case NetOnly:
        return net;
    case AliasOnly:
        return ali;
    case NetAndAlias:
    default:
        // Равные имена не дублируются: PC, а не PC (PC).
        if (net.compare(ali, Qt::CaseInsensitive) == 0)
            return net;
        return net + QStringLiteral(" (") + ali + QLatin1Char(')');
    }
}

void EquipmentTreeModel::setNamingMode(NamingMode mode)
{
    if (m_namingMode == mode)
        return;
    m_namingMode = mode;
    DatabaseManager::instance().setConfigValue(
        namingModeKey(),
        mode == NetOnly   ? QStringLiteral("net")
                          : mode == AliasOnly ? QStringLiteral("alias")
                                              : QStringLiteral("both"));
    emit namingModeChanged(mode);
    loadFromDatabase();
}

void EquipmentTreeModel::setShowInventory(bool show)
{
    if (m_showInventory == show)
        return;
    m_showInventory = show;
    DatabaseManager::instance().setConfigValue(
        showInventoryKey(), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit showInventoryChanged(show);
    loadFromDatabase();
}

void EquipmentTreeModel::setShowModel(bool show)
{
    if (m_showModel == show)
        return;
    m_showModel = show;
    DatabaseManager::instance().setConfigValue(
        showModelKey(), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit showModelChanged(show);
    loadFromDatabase();
}

void EquipmentTreeModel::setChildrenSort(ChildrenSort sort)
{
    if (m_childrenSort == sort)
        return;
    m_childrenSort = sort;
    DatabaseManager::instance().setConfigValue(
        childrenSortKey(), sort == TypeFirst ? QStringLiteral("1")
                                             : QStringLiteral("0"));
    emit childrenSortChanged(sort);
    loadFromDatabase();
}

// ---------------------------------------------------------------------
// Причина перемещения
// ---------------------------------------------------------------------
void EquipmentTreeModel::setPendingReason(const QString &reason)
{
    m_pendingReasonSet = !reason.trimmed().isEmpty();
    m_pendingReason = m_pendingReasonSet ? reason.trimmed() : QString();
}

void EquipmentTreeModel::setLastMovementReason(const QString &reason)
{
    updateLastMovementReason(reason);
}

void EquipmentTreeModel::updateLastMovementReason(const QString &reason)
{
    if (m_lastMovementId.isEmpty()) {
        setPendingReason(reason);
        return;
    }
    const QString newReason = reason.trimmed().isEmpty() ? tr("Перемещение") : reason.trimmed();
    DbQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral("UPDATE movements SET reason = ? WHERE id = ?"));
    q.addBindValue(newReason);
    q.addBindValue(m_lastMovementId);
    if (!q.exec()) {
        qWarning() << "EquipmentTreeModel: не удалось обновить причину перемещения:"
                   << q.lastError().text();
    }
}

// ---------------------------------------------------------------------
// Совместимость с MainWindow: точечные операции через полную перезагрузку
// ---------------------------------------------------------------------
void EquipmentTreeModel::addEquipment(const QString &equipmentId)
{
    Q_UNUSED(equipmentId);
    loadFromDatabase();
}

void EquipmentTreeModel::updateEquipment(const QString &equipmentId)
{
    Q_UNUSED(equipmentId);
    loadFromDatabase();
}

void EquipmentTreeModel::removeEquipment(const QString &equipmentId)
{
    Q_UNUSED(equipmentId);
    loadFromDatabase();
}

// ---------------------------------------------------------------------
// Drag-n-Drop: перемещение техники между локациями/контейнерами
// ---------------------------------------------------------------------
Qt::DropActions EquipmentTreeModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

Qt::DropActions EquipmentTreeModel::supportedDragActions() const
{
    return Qt::MoveAction;
}

QStringList EquipmentTreeModel::mimeTypes() const
{
    return QStringList() << kMimeEquipmentId;
}

QMimeData *EquipmentTreeModel::mimeData(const QModelIndexList &indexes) const
{
    for (const QModelIndex &idx : indexes) {
        if (!idx.isValid())
            continue;
        EquipmentItem *item = static_cast<EquipmentItem*>(idx.internalPointer());
        if (item && item->type() == QLatin1String("equipment")) {
            auto *mime = new QMimeData();
            mime->setData(kMimeEquipmentId, item->id().toUtf8());
            mime->setText(item->id());
            return mime;
        }
    }
    return nullptr;
}

bool EquipmentTreeModel::canDropMimeData(const QMimeData *data, Qt::DropAction action,
                                         int row, int column,
                                         const QModelIndex &parent) const
{
    Q_UNUSED(row);
    Q_UNUSED(column);

    if (!data)
        return false;
    if (action == Qt::IgnoreAction)
        return true;
    if (!data->hasFormat(kMimeEquipmentId))
        return false;
    if (!parent.isValid())
        return false;   // бросать только в конкретный узел

    const QString targetType = parent.data(NodeTypeRole).toString();
    const bool pcHostTarget = (targetType == QLatin1String("equipment"));
    if (!pcHostTarget &&
        targetType != QLatin1String("territory") &&
        targetType != QLatin1String("building") &&
        targetType != QLatin1String("floor") &&
        targetType != QLatin1String("room") &&
        // Этап 14В (заметка 12): отделы и склады - допустимые цели
        // размещения техники.
        targetType != QLatin1String("department") &&
        targetType != QLatin1String("warehouse") &&
        targetType != QLatin1String("container"))
        return false;   // техника обычная/группы/без размещения - не цель

    // Этап 4: drop на технику допускается только на ПК-узел
    // (category pc/server либо legacy_type_tag=PC).
    if (pcHostTarget &&
        !isPcHostItem(static_cast<EquipmentItem*>(parent.internalPointer())))
        return false;

    const QString equipmentId = draggedEquipmentId(data);
    if (equipmentId.isEmpty())
        return false;

    // Нельзя бросить на себя или своего потомка (проверка общая для
    // локаций, контейнеров и ПК-узлов).
    if (parent.data(IdRole).toString() == equipmentId)
        return false;
    EquipmentItem *source = findEquipmentItem(rootItem, equipmentId);
    if (source && source->status() == QLatin1String("storage"))
        return false;   // устройство на складе не перемещается
    if (source) {
        for (EquipmentItem *p = static_cast<EquipmentItem*>(parent.internalPointer());
             p != nullptr; p = p->parentItem()) {
            if (p == source)
                return false;
        }
    }

    return true;
}

bool EquipmentTreeModel::dropMimeData(const QMimeData *data, Qt::DropAction action,
                                      int row, int column,
                                      const QModelIndex &parent)
{
    if (action == Qt::IgnoreAction)
        return true;
    if (action != Qt::MoveAction)   // внутри поддерживаем только перемещение
        return false;
    if (!canDropMimeData(data, action, row, column, parent))
        return false;

    const QString equipmentId = draggedEquipmentId(data);
    if (equipmentId.isEmpty())
        return false;

    const QString targetType = parent.data(NodeTypeRole).toString();
    const QString targetId = parent.data(IdRole).toString();

    DatabaseManager &db = DatabaseManager::instance();
    QSqlDatabase connection = db.database();

    QString newLocationId;
    QString newContainerId;
    // Этап 4: drop на технику допустим только на ПК-узел (это
    // гарантирует canDropMimeData) - подключение периферии (PCL = PC id).
    const bool attachToPc = (targetType == QLatin1String("equipment"));

    if (targetType == QLatin1String("container")) {
        newContainerId = targetId;
        DbQuery q(connection);
        q.prepare(QStringLiteral("SELECT location_id FROM containers WHERE id = ?"));
        q.addBindValue(targetId);
        if (!q.exec()) {
            qWarning() << "EquipmentTreeModel: не удалось прочитать контейнер:"
                       << q.lastError().text();
            return false;
        }
        if (!q.next()) {
            qWarning() << "EquipmentTreeModel: контейнер не найден:" << targetId;
            return false;
        }
        newLocationId = q.value(0).toString();
    } else if (attachToPc) {
        // Специфика §21 SAVE_DRAG_DROP: при drop на ПК-узел периферия
        // наследует место цели (filial/mesto/kabn ← location/container).
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "SELECT COALESCE(location_id,''), COALESCE(container_id,'') "
            "FROM equipment WHERE id = ?"));
        q.addBindValue(targetId);
        if (!q.exec()) {
            qWarning() << "EquipmentTreeModel: не удалось прочитать ПК-цель:"
                       << q.lastError().text();
            return false;
        }
        if (!q.next()) {
            qWarning() << "EquipmentTreeModel: ПК-цель не найдена:" << targetId;
            return false;
        }
        newLocationId = q.value(0).toString();
        newContainerId = q.value(1).toString();
    } else {
        // territory / building / floor / room: техника кладётся прямо в локацию.
        newContainerId.clear();
        newLocationId = targetId;
    }

    // Текущее размещение и действующий PCL (история + отключение).
    QString fromLocationId;
    QString fromContainerId;
    QString prevParentId;
    {
        DbQuery q(connection);
        q.prepare(QStringLiteral(
            "SELECT COALESCE(location_id,''), COALESCE(container_id,''), "
            "       COALESCE(parent_equipment_id,'') FROM equipment WHERE id = ?"));
        q.addBindValue(equipmentId);
        if (!q.exec()) {
            qWarning() << "EquipmentTreeModel: не удалось прочитать технику:"
                       << q.lastError().text();
            return false;
        }
        if (!q.next()) {
            qWarning() << "EquipmentTreeModel: техника не найдена:" << equipmentId;
            return false;
        }
        fromLocationId = q.value(0).toString();
        fromContainerId = q.value(1).toString();
        prevParentId = q.value(2).toString().trimmed();   // legacy PCL: 0 = нет
        if (prevParentId == QLatin1String("0"))
            prevParentId.clear();
    }

    // Drop на локацию/контейнер снимает привязку к ПК (VB: PCL = 0).
    const bool detachFromPc = !attachToPc && !prevParentId.isEmpty()
                              && prevParentId != equipmentId;

    // --- Причина для movements (dvig.prich), spec §21.2 ----------------
    // Подключение/отключение периферии имеют собственные причины этапа 4;
    // при обычном перемещении запрашиваем причину у пользователя
    // (QInputDialog корректно работает в GUI-потоке - dropMimeData
    // вызывается из event loop). Если причина заранее задана внешним
    // кодом через setPendingReason - диалог не показываем.
    QString reason;
    if (attachToPc) {
        reason = tr("Подключение периферии");
    } else if (detachFromPc) {
        reason = tr("Отключение периферии");
    } else if (m_pendingReasonSet && !m_pendingReason.trimmed().isEmpty()) {
        reason = m_pendingReason.trimmed();
    } else {
        bool ok = false;
        QWidget *dialogParent = QApplication::activeWindow();
        const QString asked = QInputDialog::getText(
            dialogParent,
            tr("Перемещение техники"),
            tr("Причина перемещения (пусто - <b>Перемещение</b>):"),
            QLineEdit::Normal,
            tr("Перемещение"),
            &ok);
        if (!ok) {
            // Отмена - перемещение не выполняется.
            return false;
        }
        reason = asked.trimmed().isEmpty() ? tr("Перемещение") : asked.trimmed();
    }

    // Отображаемые места откуда/куда для движений (from/to_location_text)
    // и авто-заметки Перемещение техники из <старое> в <новое> (spec §21.2).
    const auto equipmentNameOf = [](const QString &id) -> QString {
        if (id.isEmpty())
            return QString();
        return dbu::scalar(
            "SELECT COALESCE(NULLIF(alias, ''), NULLIF(network_name, ''), "
            "NULLIF(inventory_number, ''), NULLIF(model, ''), id) "
            "FROM equipment WHERE id = ?", {id}).toString().trimmed();
    };
    const auto placeTextOf = [&](const QString &locationId,
                                 const QString &containerId,
                                 const QString &parentId) -> QString {
        QString text;
        if (!containerId.isEmpty()) {
            const QString cName = dbu::scalar(
                "SELECT COALESCE(NULLIF(name, ''), type) FROM containers WHERE id = ?",
                {containerId}).toString().trimmed();
            text = cName.isEmpty() ? tr("Контейнер") : cName;
            if (!locationId.isEmpty()) {
                const QString lName = dbu::scalar(
                    "SELECT COALESCE(NULLIF(name, ''), '') FROM locations WHERE id = ?",
                    {locationId}).toString().trimmed();
                if (!lName.isEmpty())
                    text += QStringLiteral(" (") + lName + QLatin1Char(')');
            }
        } else if (!locationId.isEmpty()) {
            text = dbu::scalar(
                "SELECT COALESCE(NULLIF(name, ''), '') FROM locations WHERE id = ?",
                {locationId}).toString().trimmed();
        }
        // Место наследовалось от ПК-родителя (PCL).
        if (text.isEmpty()) {
            const QString pcName = equipmentNameOf(parentId);
            if (!pcName.isEmpty())
                text = tr("под ПК %1").arg(pcName);
        }
        return text.isEmpty() ? tr("Без размещения") : text;
    };

    const QString oldPlaceText =
        placeTextOf(fromLocationId, fromContainerId,
                    detachFromPc ? prevParentId : QString());
    const QString newPlaceText =
        placeTextOf(newLocationId, newContainerId,
                    attachToPc ? targetId : QString());
    const QString movedName = equipmentNameOf(equipmentId);

    // Текст авто-заметки: обычное перемещение - формулировка спецификации
    // (Перемещение техники из <старое> в <новое>); подключение/отключение -
    // со своей причиной (этап 4).
    QString noteText;
    if (attachToPc) {
        noteText = tr("Подключение периферии: из %1 к %2")
                       .arg(oldPlaceText, newPlaceText);
    } else if (detachFromPc) {
        noteText = tr("Отключение периферии: из %1 в %2")
                       .arg(oldPlaceText, newPlaceText);
    } else {
        noteText = tr("Перемещение техники из %1 в %2")
                       .arg(oldPlaceText, newPlaceText);
    }
    const QString movementId = DatabaseManager::generateUuid();

    if (!connection.transaction()) {
        qCritical() << "EquipmentTreeModel: не удалось начать транзакцию:"
                    << connection.lastError().text();
        return false;
    }

    bool ok = true;

    // 1) Запись в movements (+ тексты мест откуда/куда, dvig.oldmesto/newmesto).
    {
        DbQuery ins(connection);
        ins.prepare(QStringLiteral(
            "INSERT INTO movements(id, equipment_id, from_location_id, to_location_id, "
            "                      from_container_id, to_container_id, reason, date, "
            "                      user_id, user_login, from_location_text, to_location_text) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
        ins.addBindValue(movementId);
        ins.addBindValue(equipmentId);
        ins.addBindValue(fromLocationId.isEmpty() ? QVariant() : QVariant(fromLocationId));
        ins.addBindValue(newLocationId.isEmpty() ? QVariant() : QVariant(newLocationId));
        ins.addBindValue(fromContainerId.isEmpty() ? QVariant() : QVariant(fromContainerId));
        ins.addBindValue(newContainerId.isEmpty() ? QVariant() : QVariant(newContainerId));
        ins.addBindValue(reason);
        ins.addBindValue(QDate::currentDate().toString(Qt::ISODate));
        ins.addBindValue(db.currentUserId().isEmpty() ? QVariant() : QVariant(db.currentUserId()));
        ins.addBindValue(db.currentUserLogin().isEmpty() ? QVariant() : QVariant(db.currentUserLogin()));
        ins.addBindValue(oldPlaceText.isEmpty() ? QVariant() : QVariant(oldPlaceText));
        ins.addBindValue(newPlaceText.isEmpty() ? QVariant() : QVariant(newPlaceText));
        if (!ins.exec()) {
            qCritical() << "EquipmentTreeModel: INSERT movements не удался:"
                        << ins.lastError().text();
            ok = false;
        }
    }

    // 1б) Авто-заметка о перемещении (spec §21.2) - в той же транзакции.
    if (ok) {
        ok = dbu::execute(
            "INSERT INTO notes (id, equipment_id, date, author, text, "
            "                   location_id, comp_name, place_text) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            { DatabaseManager::generateUuid(),
              equipmentId,
              QDate::currentDate().toString(Qt::ISODate),
              db.currentUserLogin().isEmpty() ? QVariant() : QVariant(db.currentUserLogin()),
              noteText,
              newLocationId.isEmpty() ? QVariant() : QVariant(newLocationId),
              movedName.isEmpty() ? QVariant() : QVariant(movedName),
              newPlaceText.isEmpty() ? QVariant() : QVariant(newPlaceText) });
        if (!ok) {
            qCritical() << "EquipmentTreeModel: INSERT заметки о перемещении не удался";
        }
    }

    // 2) Update оборудования (в той же транзакции): место + связь PCL.
    if (ok) {
        DbQuery upd(connection);
        upd.prepare(QStringLiteral(
            "UPDATE equipment SET location_id = ?, container_id = ?, "
            "       parent_equipment_id = ?, updated_at = CURRENT_TIMESTAMP "
            "WHERE id = ?"));
        // НИКОГДА не пишем id техники в location_id.
        upd.addBindValue(newLocationId.isEmpty() ? QVariant() : QVariant(newLocationId));
        upd.addBindValue(newContainerId.isEmpty() ? QVariant() : QVariant(newContainerId));
        // PCL: цель-ПК - подключаем периферию; локация/контейнер -
        // снимаем привязку (VB: SAVE_DRAG_DROP, PCL = 0 / PCL = <PC_id>).
        upd.addBindValue(attachToPc ? QVariant(targetId) : QVariant());
        upd.addBindValue(equipmentId);
        if (!upd.exec()) {
            qCritical() << "EquipmentTreeModel: UPDATE equipment не удался:"
                        << upd.lastError().text();
            ok = false;
        } else if (upd.numRowsAffected() == 0) {
            qCritical() << "EquipmentTreeModel: UPDATE equipment не затронул строк:"
                        << equipmentId;
            ok = false;
        }
    }

    // 3) Каскад: дети-периферия источника наследуют новое место
    //    (VB: UPDATE kompy SET filial/mesto/kabn WHERE PCL = sCOUNT).
    if (ok) {
        int cascaded = 0;
        if (!PeripheryOps::cascadeMove(equipmentId, newLocationId,
                                       newContainerId, &cascaded)) {
            qCritical() << "EquipmentTreeModel: каскадный перенос детей не удался";
            ok = false;
        } else if (cascaded > 0) {
            qDebug() << "EquipmentTreeModel: каскадно перенесено детей:"
                     << cascaded;
        }
    }

    if (!ok) {
        connection.rollback();
        return false;
    }
    if (!connection.commit()) {
        qCritical() << "EquipmentTreeModel: COMMIT не удался:"
                    << connection.lastError().text();
        connection.rollback();
        return false;
    }

    // Журнал действий: специальный ключ для DnD-подключения периферии.
    QString logDetails;
    QString logAction = QStringLiteral("move");
    if (attachToPc) {
        logAction = QStringLiteral("attach_periphery");
        logDetails = QStringLiteral("Подключение периферии к ПК (PCL): %1 (%2)")
            .arg(targetId, reason);
    } else if (detachFromPc) {
        logAction = QStringLiteral("detach_periphery");
        logDetails = QStringLiteral("Отключение периферии от ПК (PCL): %1")
            .arg(prevParentId);
    } else {
        logDetails = QStringLiteral("Перемещение: %1").arg(reason);
    }

    db.logAction(logAction, QStringLiteral("equipment"), equipmentId, logDetails);

    m_lastMovementId = movementId;
    // Сброс заранее заданной причины: следующий drop снова спросит причину.
    m_pendingReason.clear();
    m_pendingReasonSet = false;

    emit equipmentMoved(equipmentId, newLocationId, newContainerId);

    loadFromDatabase();
    return true;
}
