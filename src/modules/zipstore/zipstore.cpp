#include "zipstore.h"

#include "modules/equipmentops/componentdict.h"  // этап 21: автопополнение справочников

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QSet>
#include <QSqlQuery>
#include <QSqlError>

#include <algorithm>
#include "database/dbquery.h"

// Этап 20 (пп. 2): ядро универсального склада (порт database.cpp из ZIP).
// Таблицы создаёт миграция 14 (database/migrations.cpp):
//   zi_material_types / zi_manufacturers / zi_models / zi_items / zi_write_offs
namespace zipstore {

namespace {

/** Скалярный int; пусто -> -1. */
int scalarInt(const QString &sql, const QVariantList &binds = {})
{
    DbQuery q = dbu::select(sql, binds);
    return q.next() ? q.value(0).toInt() : -1;
}

int typeIdx(const QString &materialType)
{
    return scalarInt(QStringLiteral(
        "SELECT id FROM zi_material_types WHERE name = ?"), { materialType });
}

int manufacturerIdx(const QString &manufacturer)
{
    return scalarInt(QStringLiteral(
        "SELECT id FROM zi_manufacturers WHERE name = ?"), { manufacturer });
}

int modelIdx(const QString &materialType, const QString &manufacturer,
             const QString &modelName)
{
    return scalarInt(QStringLiteral(
        "SELECT m.id FROM zi_models m "
        "JOIN zi_material_types tt ON tt.id = m.material_type_id "
        "JOIN zi_manufacturers mf ON mf.id = m.manufacturer_id "
        "WHERE tt.name = ? AND mf.name = ? AND m.name = ?"),
        { materialType, manufacturer, modelName });
}

/** Подпись состояния карточки для истории и предупреждений. */
QString equipmentStatusLabel(const QString &status)
{
    if (status == QLatin1String("storage"))    return QStringLiteral("На складе");
    if (status == QLatin1String("working"))    return QStringLiteral("В работе");
    if (status == QLatin1String("repair"))     return QStringLiteral("В ремонте");
    if (status == QLatin1String("broken"))     return QStringLiteral("Неисправно");
    if (status == QLatin1String("written_off"))
        return QStringLiteral("Списано/выдано");
    if (status == QLatin1String("available"))  return QStringLiteral("В наличии");
    if (status == QLatin1String("returned"))   return QStringLiteral("Возвращено в учёт");
    if (status == QLatin1String("deleted"))    return QStringLiteral("Удалено");
    return status;
}

/** Состояние, в которое можно вернуть карточку из склада. */
QString restoreStatusOrDefault(const QString &status)
{
    const QString s = status.trimmed().toLower();
    if (s == QLatin1String("working")
        || s == QLatin1String("repair")
        || s == QLatin1String("broken"))
        return s;
    return QStringLiteral("working");
}

/** Записать событие в историю устройства. item_id намеренно без FK:
 *  история должна пережить удаление складской позиции. */
bool logDeviceEvent(int itemId, const QString &equipmentId,
                    const QString &event, const QString &status,
                    const QString &comment)
{
    return dbu::execute(QStringLiteral(
        "INSERT INTO zi_device_history(item_id, equipment_id, event, status, "
        "  user_login, comment) VALUES(?, ?, ?, ?, ?, ?)"),
        { itemId > 0 ? QVariant(itemId) : QVariant(),
          equipmentId.trimmed().isEmpty()
              ? QVariant() : QVariant(equipmentId.trimmed()),
          event, status,
          DatabaseManager::instance().currentUserLogin(),
          comment });
}

/** Тип склада -> код комплектующего (обратная карта для выдачи позиции
 *  в карточку техники, sendComponentToStore / issueItem). Пусто - тип
 *  расходный (Кабель/Термопаста/Кулер/…) и компонентом не создаётся. */
QString componentCodeForStoreType(const QString &storeType)
{
    static const QHash<QString, QString> kMap = {
        { QStringLiteral("Жесткий диск"),       QStringLiteral("storage") },
        { QStringLiteral("SSD накопитель"),     QStringLiteral("storage") },
        { QStringLiteral("Оперативная память"), QStringLiteral("ram") },
        { QStringLiteral("Процессор"),          QStringLiteral("cpu") },
        { QStringLiteral("Материнская плата"),  QStringLiteral("motherboard") },
        { QStringLiteral("Видеокарта"),         QStringLiteral("gpu") },
        { QStringLiteral("Блок питания"),       QStringLiteral("psu") },
        { QStringLiteral("Корпус"),             QStringLiteral("case") },
        { QStringLiteral("Оптический привод"),  QStringLiteral("optical") },
        { QStringLiteral("Звуковая карта"),     QStringLiteral("sound") },
        { QStringLiteral("Сетевая карта"),      QStringLiteral("network") },
        { QStringLiteral("Картридер"),          QStringLiteral("cardreader") },
        { QStringLiteral("Модем"),              QStringLiteral("modem") },
        { QStringLiteral("USB-устройство"),     QStringLiteral("usb") },
        { QStringLiteral("Контроллер"),         QStringLiteral("pci") },
        { QStringLiteral("Монитор"),            QStringLiteral("monitor") },
        { QStringLiteral("Клавиатура"),         QStringLiteral("keyboard") },
        { QStringLiteral("Мышь"),               QStringLiteral("mouse") },
        { QStringLiteral("Принтер"),            QStringLiteral("printer") },
        { QStringLiteral("Сканер"),             QStringLiteral("scanner") },
        { QStringLiteral("Источник бесперебойного питания"),
                                                QStringLiteral("ups") },
        { QStringLiteral("Сетевое оборудование"),
                                                QStringLiteral("network") },
        { QStringLiteral("Комплектующее"),      QStringLiteral("other") }
    };
    return kMap.value(storeType.trimmed(), QString());
}

/** Раскладка объёма/интерфейса склада по специчкам карточки
 *  (зеркально dispatchDefaultsForComponent: spec-подписи типов
 *  см. componenttypes.h - storage: объём/интерфейс; ram/gpu: объём;
 *  интерфейсные типы - согласно своим подписям). Пустые не пишутся. */
void specSlotsForComponent(const QString &compCode, const QString &capacity,
                           const QString &iface, QString *s1, QString *s2,
                           QString *s3)
{
    QString &spec1 = *s1;
    QString &spec2 = *s2;
    QString &spec3 = *s3;
    if (compCode == QLatin1String("storage")) {
        spec1 = capacity;      // 'Объём, ГБ'
        spec2 = iface;         // 'Интерфейс'
    } else if (compCode == QLatin1String("ram")
               || compCode == QLatin1String("gpu")) {
        spec1 = capacity;      // 'Объём, ГБ' / 'Объём памяти, ГБ'
    } else if (compCode == QLatin1String("cardreader")) {
        spec1 = iface;         // 'Интерфейс'
    } else if (compCode == QLatin1String("optical")
               || compCode == QLatin1String("usb")
               || compCode == QLatin1String("keyboard")
               || compCode == QLatin1String("mouse")) {
        spec2 = iface;         // 'Интерфейс' / 'Тип устройства'->2-я спека
    } else if (compCode == QLatin1String("sound")
               || compCode == QLatin1String("network")) {
        spec3 = iface;         // 'Интерфейс' - третья спека
    }
}

} // namespace

// ---------------------------------------------------------------------
// Справочники
// ---------------------------------------------------------------------
bool addMaterialType(const QString &name)
{
    const QString v = name.trimmed();
    if (v.isEmpty())
        return false;
    if (typeIdx(v) >= 0)
        return true;                         // уже есть - не ошибка (ZIP)
    return dbu::execute(QStringLiteral(
        "INSERT INTO zi_material_types(name) VALUES(?)"), { v });
}

QStringList materialTypes()
{
    QStringList out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT name FROM zi_material_types ORDER BY name"));
    while (q.next())
        out << q.value(0).toString();
    return out;
}

bool deleteMaterialType(const QString &name)
{
    if (usageCountOfMaterialType(name) > 0)
        return false;                        // используются - запрет (ZIP)
    return dbu::execute(QStringLiteral(
        "DELETE FROM zi_material_types WHERE name = ?"), { name.trimmed() });
}

bool addManufacturer(const QString &name)
{
    const QString v = name.trimmed();
    if (v.isEmpty())
        return false;
    if (manufacturerIdx(v) >= 0)
        return true;
    return dbu::execute(QStringLiteral(
        "INSERT INTO zi_manufacturers(name) VALUES(?)"), { v });
}

QStringList manufacturers()
{
    QStringList out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT name FROM zi_manufacturers ORDER BY name"));
    while (q.next())
        out << q.value(0).toString();
    return out;
}

bool deleteManufacturer(const QString &name)
{
    if (usageCountOfManufacturer(name) > 0)
        return false;
    return dbu::execute(QStringLiteral(
        "DELETE FROM zi_manufacturers WHERE name = ?"), { name.trimmed() });
}

bool addModel(const QString &materialType, const QString &manufacturer,
              const QString &modelName)
{
    const int typeId = typeIdx(materialType);
    const int firmId = manufacturerIdx(manufacturer);
    if (typeId < 0 || firmId < 0 || modelName.trimmed().isEmpty())
        return false;
    if (modelIdx(materialType, manufacturer, modelName) >= 0)
        return true;                         // уже есть - не ошибка (ZIP)
    return dbu::execute(QStringLiteral(
        "INSERT INTO zi_models(material_type_id, manufacturer_id, name) "
        "VALUES(?,?,?)"), { typeId, firmId, modelName.trimmed() });
}

QStringList modelsByTypeAndManufacturer(const QString &materialType,
                                        const QString &manufacturer)
{
    QStringList out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT m.name FROM zi_models m "
        "JOIN zi_material_types tt ON tt.id = m.material_type_id "
        "JOIN zi_manufacturers mf ON mf.id = m.manufacturer_id "
        "WHERE tt.name = ? AND mf.name = ? ORDER BY m.name"),
        { materialType, manufacturer });
    while (q.next())
        out << q.value(0).toString();
    return out;
}

bool deleteModel(const QString &materialType, const QString &manufacturer,
                 const QString &modelName)
{
    if (usageCountOfModel(materialType, manufacturer, modelName) > 0)
        return false;
    const int mid = modelIdx(materialType, manufacturer, modelName);
    if (mid < 0)
        return true;
    return dbu::execute(QStringLiteral(
        "DELETE FROM zi_models WHERE id = ?"), { mid });
}

int usageCountOfMaterialType(const QString &name)
{
    return scalarInt(QStringLiteral(
        "SELECT COUNT(*) FROM zi_items it "
        "JOIN zi_material_types tt ON tt.id = it.material_type_id "
        "WHERE tt.name = ?"), { name.trimmed() });
}

int usageCountOfManufacturer(const QString &name)
{
    return scalarInt(QStringLiteral(
        "SELECT COUNT(*) FROM zi_items it "
        "JOIN zi_manufacturers mf ON mf.id = it.manufacturer_id "
        "WHERE mf.name = ?"), { name.trimmed() });
}

int usageCountOfModel(const QString &materialType, const QString &manufacturer,
                      const QString &modelName)
{
    return scalarInt(QStringLiteral(
        "SELECT COUNT(*) FROM zi_items it "
        "JOIN zi_models m ON m.id = it.model_id "
        "JOIN zi_material_types tt ON tt.id = m.material_type_id "
        "JOIN zi_manufacturers mf ON mf.id = m.manufacturer_id "
        "WHERE tt.name = ? AND mf.name = ? AND m.name = ?"),
        { materialType, manufacturer, modelName });
}

// ---------------------------------------------------------------------
// Единицы склада
// ---------------------------------------------------------------------
int addItem(const QString &materialType, const QString &manufacturer,
            const QString &modelName, const QString &partNumber,
            const QString &serialNumber, const QString &capacity,
            const QString &interfaceType, const QString &notes,
            const QDate &arrivalDate, const QString &invoiceNumber, int qty,
            const QString &sourceEquipmentId, const QString &itemKind,
            const QString &returnStatus)
{
    // Справочники пополняются автоматически - как в ZIP (editable combos).
    addMaterialType(materialType);
    addManufacturer(manufacturer);
    addModel(materialType, manufacturer, modelName);
    const int typeId = typeIdx(materialType);
    const int firmId = manufacturerIdx(manufacturer);
    const int mid = modelIdx(materialType, manufacturer, modelName);
    if (typeId < 0 || firmId < 0 || mid < 0)
        return -1;

    const int count = qty > 0 ? qty : 1;
    const QString kind = itemKind.trimmed().toLower()
                             == QLatin1String("device")
                         ? QStringLiteral("device")
                         : QStringLiteral("component");
    int lastId = -1;
    for (int i = 0; i < count; ++i) {
        // Несколько одинаковых позиций: серийник (если указан) получают
        // метки '#N', чтобы единицы различались (как ручной ввод в ZIP).
        QString serial = serialNumber.trimmed();
        if (count > 1 && !serial.isEmpty())
            serial += QStringLiteral(" #%1").arg(i + 1);
        if (!dbu::execute(QStringLiteral(
                "INSERT INTO zi_items(material_type_id, manufacturer_id, "
                "model_id, part_number, serial_number, capacity, "
                "interface_type, notes, arrival_date, invoice_number, "
                "equipment_id, status, item_kind, return_status) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?, 'available', ?, ?)"),
                { typeId, firmId, mid,
                  partNumber.trimmed(),
                  serial,
                  capacity.trimmed(),
                  interfaceType.trimmed(),
                  notes.trimmed(),
                  arrivalDate.isValid()
                      ? QVariant(arrivalDate.toString(Qt::ISODate))
                      : QVariant(QDate::currentDate().toString(Qt::ISODate)),
                  invoiceNumber.trimmed(),
                  sourceEquipmentId.trimmed().isEmpty()
                      ? QVariant()
                      : QVariant(sourceEquipmentId.trimmed()),
                  kind,
                  returnStatus.trimmed().isEmpty()
                      ? QVariant()
                      : QVariant(returnStatus.trimmed()) }))
            return lastId;
        lastId = scalarInt(QStringLiteral("SELECT MAX(id) FROM zi_items"));
        // Ручное добавление устройства на склад тоже попадает в историю.
        // Для отправки из карточки событие пишет sendEquipmentToStore().
        if (lastId > 0 && kind == QLatin1String("device")
            && sourceEquipmentId.trimmed().isEmpty()) {
            logDeviceEvent(lastId, QString(), QStringLiteral("added"),
                           QStringLiteral("available"),
                           QStringLiteral("Добавлено на склад вручную"));
        }
    }
    return lastId;
}

bool updateItem(int itemId, const QString &materialType,
                const QString &manufacturer, const QString &modelName,
                const QString &partNumber, const QString &serialNumber,
                const QString &capacity, const QString &interfaceType,
                const QString &notes, const QDate &arrivalDate,
                const QString &invoiceNumber)
{
    if (itemId <= 0)
        return false;
    // Связанная с карточкой позиция устройства - зеркало карточки.
    // Пока устройство на складе, его карточка заблокирована; складскую
    // позицию тоже нельзя править в обход карточки.
    const QVariantMap existing = itemById(itemId);
    if (existing.value(QStringLiteral("item_kind")).toString()
            == QLatin1String("device")
        && !existing.value(QStringLiteral("equipment_id")).toString().isEmpty())
        return false;
    addMaterialType(materialType);
    addManufacturer(manufacturer);
    addModel(materialType, manufacturer, modelName);
    const int typeId = typeIdx(materialType);
    const int firmId = manufacturerIdx(manufacturer);
    const int mid = modelIdx(materialType, manufacturer, modelName);
    if (typeId < 0 || firmId < 0 || mid < 0)
        return false;
    return dbu::execute(QStringLiteral(
        "UPDATE zi_items SET material_type_id = ?, manufacturer_id = ?, "
        "model_id = ?, part_number = ?, serial_number = ?, capacity = ?, "
        "interface_type = ?, notes = ?, arrival_date = ?, invoice_number = ?, "
        "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
        { typeId, firmId, mid,
          partNumber.trimmed(), serialNumber.trimmed(), capacity.trimmed(),
          interfaceType.trimmed(), notes.trimmed(),
          arrivalDate.isValid() ? QVariant(arrivalDate.toString(Qt::ISODate))
                                : QVariant(),
          invoiceNumber.trimmed(), itemId });
}

bool deleteItem(int itemId)
{
    if (itemId <= 0)
        return false;
    const QVariantMap existing = itemById(itemId);
    if (existing.isEmpty())
        return false;

    const QString kind = existing.value(QStringLiteral("item_kind")).toString();
    // Комплектующие и старые позиции без явного вида удаляются как раньше;
    // история выдач уходит вместе с позицией (FK ON DELETE CASCADE).
    if (kind != QLatin1String("device")) {
        return dbu::execute(QStringLiteral(
            "DELETE FROM zi_items WHERE id = ?"), { itemId });
    }

    // Устройство можно удалить даже при связи с карточкой: это нужно для
    // ошибочных добавлений. Если карточка была 'На складе' и других
    // активных позиций устройства нет, возвращаем её в учёт, иначе
    // карточка останется заблокированной навсегда.
    const QString equipmentId =
        existing.value(QStringLiteral("equipment_id")).toString().trimmed();
    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();

    QString restoreStatus;
    QString historyStatus = QStringLiteral("deleted");
    QString historyComment = QStringLiteral(
        "Свободная складская позиция устройства удалена.");
    bool restoreCard = false;
    bool cardWrittenOff = false;

    if (!equipmentId.isEmpty()) {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT COALESCE(status, ''), COALESCE(is_written_off, 0) "
            "FROM equipment WHERE id = ?"), { equipmentId });
        if (q.next()) {
            const QString cardStatus = q.value(0).toString();
            cardWrittenOff = q.value(1).toInt() != 0;
            restoreStatus = restoreStatusOrDefault(
                existing.value(QStringLiteral("return_status")).toString());
            const int otherActive = scalarInt(QStringLiteral(
                "SELECT COUNT(*) FROM zi_items "
                "WHERE equipment_id = ? AND id <> ? AND status = 'available' "
                "  AND COALESCE(item_kind, 'component') = 'device'"),
                { equipmentId, itemId });
            restoreCard = cardStatus == QLatin1String("storage")
                          && otherActive == 0;
            historyStatus = restoreCard
                ? restoreStatus
                : (cardStatus.isEmpty() ? QStringLiteral("deleted")
                                        : cardStatus);
            if (restoreCard) {
                historyComment = QStringLiteral(
                    "Запись склада удалена; карточка возвращена в учёт "
                    "(состояние <b>%1</b>).")
                    .arg(equipmentStatusLabel(restoreStatus));
                if (cardWrittenOff)
                    historyComment += QStringLiteral(
                        " Признак списания карточки сохранён.");
            } else {
                historyComment = QStringLiteral(
                    "Запись склада удалена; состояние карточки не изменено.");
            }
        }
    }

    // item_id в истории не имеет FK: событие должно сохраниться после
    // удаления складской позиции.
    if (!logDeviceEvent(itemId, equipmentId, QStringLiteral("deleted"),
                        historyStatus, historyComment)) {
        if (inTx)
            sdb.rollback();
        return false;
    }
    if (!dbu::execute(QStringLiteral("DELETE FROM zi_items WHERE id = ?"),
                      { itemId })) {
        if (inTx)
            sdb.rollback();
        return false;
    }
    if (restoreCard
        && !dbu::execute(QStringLiteral(
               "UPDATE equipment SET status = ?, "
               "updated_at = CURRENT_TIMESTAMP "
               "WHERE id = ? AND status = 'storage'"),
               { restoreStatus, equipmentId })) {
        if (inTx)
            sdb.rollback();
        return false;
    }
    if (inTx && !sdb.commit()) {
        sdb.rollback();
        return false;
    }

    if (!equipmentId.isEmpty()) {
        DatabaseManager::instance().logAction(
            QStringLiteral("delete"), QStringLiteral("equipment"), equipmentId,
            restoreCard
                ? QStringLiteral("Удалена складская позиция устройства #%1; "
                                 "карточка возвращена в учёт (состояние %2)").arg(itemId)
                      .arg(equipmentStatusLabel(restoreStatus))
                : QStringLiteral("Удалена складская позиция устройства #%1; "
                                 "состояние карточки не изменено").arg(itemId));
    } else {
        DatabaseManager::instance().logAction(
            QStringLiteral("delete"), QStringLiteral("zi_item"),
            QString::number(itemId),
            QStringLiteral("Удалена свободная складская позиция устройства"));
    }
    return true;
}

QVariantMap itemById(int itemId)
{
    QVariantMap row;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT it.id, tt.name AS material_type, mf.name AS manufacturer, "
        "       m.name AS model_name, it.part_number, it.serial_number, "
        "       it.capacity, it.interface_type, it.notes, it.arrival_date, "
        "       it.invoice_number, it.status, it.item_kind, it.return_status, "
        "       COALESCE(it.equipment_id, '') "
        "FROM zi_items it "
        "LEFT JOIN zi_material_types tt ON tt.id = it.material_type_id "
        "LEFT JOIN zi_manufacturers mf ON mf.id = it.manufacturer_id "
        "LEFT JOIN zi_models m ON m.id = it.model_id "
        "WHERE it.id = ?"), { itemId });
    if (q.next()) {
        row.insert(QStringLiteral("id"), q.value(0).toInt());
        row.insert(QStringLiteral("material_type"), q.value(1));
        row.insert(QStringLiteral("manufacturer"), q.value(2));
        row.insert(QStringLiteral("model_name"), q.value(3));
        row.insert(QStringLiteral("part_number"), q.value(4));
        row.insert(QStringLiteral("serial_number"), q.value(5));
        row.insert(QStringLiteral("capacity"), q.value(6));
        row.insert(QStringLiteral("interface_type"), q.value(7));
        row.insert(QStringLiteral("notes"), q.value(8));
        row.insert(QStringLiteral("arrival_date"), q.value(9));
        row.insert(QStringLiteral("invoice_number"), q.value(10));
        row.insert(QStringLiteral("status"), q.value(11));
        row.insert(QStringLiteral("item_kind"), q.value(12));
        row.insert(QStringLiteral("return_status"), q.value(13));
        row.insert(QStringLiteral("equipment_id"), q.value(14).toString());
    }
    return row;
}

QList<QVariantMap> filterItems(const QVariantMap &filters)
{
    static const QLatin1String kColumns(
        "SELECT it.id, tt.name AS material_type, mf.name AS manufacturer, "
        "       m.name AS model_name, it.part_number, it.serial_number, "
        "       it.capacity, it.interface_type, it.notes, it.arrival_date, "
        "       it.invoice_number, it.status, it.item_kind, it.return_status, "
        "       COALESCE(it.equipment_id, '') ");

    QStringList where;
    QVariantList binds;
    if (!filters.value(QStringLiteral("text")).toString().trimmed().isEmpty()) {
        // Поиск по любому полю (как поиск в ZIP).
        const QString text = filters.value(QStringLiteral("text")).toString();
        where << QStringLiteral(
            "(tt.name LIKE ? OR mf.name LIKE ? OR m.name LIKE ? "
            " OR COALESCE(it.part_number,'') LIKE ? "
            " OR COALESCE(it.serial_number,'') LIKE ? "
            " OR COALESCE(it.notes,'') LIKE ? "
            " OR COALESCE(it.invoice_number,'') LIKE ?)");
        const QString pattern = QStringLiteral("%%1%").arg(text.trimmed());
        for (int i = 0; i < 7; ++i)
            binds << pattern;
    }
    const auto like = [&](const char *key, const char *sql) {
        if (!filters.value(QLatin1String(key)).toString().isEmpty()) {
            where << sql;
            binds << filters.value(QLatin1String(key)).toString();
        }
    };
    like("material_type",    "tt.name = ? ");
    like("manufacturer",     "mf.name = ? ");
    like("model_name",       "m.name = ? ");
    like("part_number",      "COALESCE(it.part_number,'') LIKE ? ");
    like("serial_number",    "COALESCE(it.serial_number,'') LIKE ? ");
    like("status",           "it.status = ? ");
    like("item_kind",        "it.item_kind = ? ");

    QString sql = kColumns;
    sql += QStringLiteral(
        "FROM zi_items it "
        "LEFT JOIN zi_material_types tt ON tt.id = it.material_type_id "
        "LEFT JOIN zi_manufacturers mf ON mf.id = it.manufacturer_id "
        "LEFT JOIN zi_models m ON m.id = it.model_id");
    if (!where.isEmpty())
        sql += QStringLiteral(" WHERE ") + where.join(QStringLiteral(" AND "));
    sql += QStringLiteral(" ORDER BY tt.name, mf.name, m.name, it.id");

    QList<QVariantMap> out;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), q.value(0).toInt());
        row.insert(QStringLiteral("material_type"), q.value(1));
        row.insert(QStringLiteral("manufacturer"), q.value(2));
        row.insert(QStringLiteral("model_name"), q.value(3));
        row.insert(QStringLiteral("part_number"), q.value(4));
        row.insert(QStringLiteral("serial_number"), q.value(5));
        row.insert(QStringLiteral("capacity"), q.value(6));
        row.insert(QStringLiteral("interface_type"), q.value(7));
        row.insert(QStringLiteral("notes"), q.value(8));
        row.insert(QStringLiteral("arrival_date"), q.value(9));
        row.insert(QStringLiteral("invoice_number"), q.value(10));
        row.insert(QStringLiteral("status"), q.value(11));
        row.insert(QStringLiteral("item_kind"), q.value(12));
        row.insert(QStringLiteral("return_status"), q.value(13));
        row.insert(QStringLiteral("equipment_id"), q.value(14).toString());
        out << row;
    }
    return out;
}

QString itemKind(int itemId)
{
    if (itemId <= 0)
        return QString();
    return dbu::scalar(QStringLiteral(
        "SELECT COALESCE(item_kind, 'component') FROM zi_items WHERE id = ?"),
        { itemId }).toString();
}

QList<QVariantMap> allItems()
{
    return filterItems(QVariantMap());
}

QList<QVariantMap> searchItems(const QString &text)
{
    QVariantMap filters;
    filters.insert(QStringLiteral("text"), text);
    return filterItems(filters);
}

// ---------------------------------------------------------------------
// Выдача / списание
// ---------------------------------------------------------------------
QStringList storeTypesForComponentType(const QString &componentType)
{
    // Полная обратная карта componentCodeForStoreType. В отличие от
    // storeTypeForComponent (одно значение для отправки на склад),
    // здесь перечислены ВСЕ типы склада, которые можно вернуть в
    // карточку: накопитель бывает и HDD, и SSD.
    static const QHash<QString, QStringList> kMap = {
        { QStringLiteral("cpu"),
          { QStringLiteral("Процессор") } },
        { QStringLiteral("ram"),
          { QStringLiteral("Оперативная память") } },
        { QStringLiteral("storage"),
          { QStringLiteral("Жесткий диск"),
            QStringLiteral("SSD накопитель") } },
        { QStringLiteral("gpu"),
          { QStringLiteral("Видеокарта") } },
        { QStringLiteral("motherboard"),
          { QStringLiteral("Материнская плата") } },
        { QStringLiteral("psu"),
          { QStringLiteral("Блок питания") } },
        { QStringLiteral("case"),
          { QStringLiteral("Корпус") } },
        { QStringLiteral("optical"),
          { QStringLiteral("Оптический привод") } },
        { QStringLiteral("sound"),
          { QStringLiteral("Звуковая карта") } },
        { QStringLiteral("network"),
          { QStringLiteral("Сетевая карта") } },
        { QStringLiteral("cardreader"),
          { QStringLiteral("Картридер") } },
        { QStringLiteral("modem"),
          { QStringLiteral("Модем") } },
        { QStringLiteral("usb"),
          { QStringLiteral("USB-устройство") } },
        { QStringLiteral("pci"),
          { QStringLiteral("Контроллер") } },
        { QStringLiteral("monitor"),
          { QStringLiteral("Монитор") } },
        { QStringLiteral("keyboard"),
          { QStringLiteral("Клавиатура") } },
        { QStringLiteral("mouse"),
          { QStringLiteral("Мышь") } },
        { QStringLiteral("printer"),
          { QStringLiteral("Принтер") } },
        { QStringLiteral("scanner"),
          { QStringLiteral("Сканер") } },
        { QStringLiteral("ups"),
          { QStringLiteral("Источник бесперебойного питания") } },
        { QStringLiteral("other"),
          { QStringLiteral("Комплектующее") } }
    };
    return kMap.value(componentType.trimmed().toLower());
}

QList<QVariantMap> availableForComponents(const QStringList &componentTypes,
                                          const QString &text)
{
    QStringList storeTypes;
    QSet<QString> seenTypes;
    for (const QString &componentType : componentTypes) {
        for (const QString &storeType : storeTypesForComponentType(componentType)) {
            if (!seenTypes.contains(storeType)) {
                seenTypes.insert(storeType);
                storeTypes << storeType;
            }
        }
    }
    if (storeTypes.isEmpty())
        return {};

    const QString search = text.trimmed();
    QList<QVariantMap> out;
    QSet<int> seenIds;
    for (const QString &storeType : storeTypes) {
        QVariantMap filters;
        filters.insert(QStringLiteral("material_type"), storeType);
        filters.insert(QStringLiteral("status"), QStringLiteral("available"));
        filters.insert(QStringLiteral("item_kind"), QStringLiteral("component"));
        if (!search.isEmpty())
            filters.insert(QStringLiteral("text"), search);
        for (const QVariantMap &row : filterItems(filters)) {
            const int id = row.value(QStringLiteral("id")).toInt();
            if (id > 0 && !seenIds.contains(id)) {
                seenIds.insert(id);
                out << row;
            }
        }
    }

    std::sort(out.begin(), out.end(),
              [](const QVariantMap &a, const QVariantMap &b) {
        const auto key = [](const QVariantMap &row) {
            return row.value(QStringLiteral("material_type")).toString()
                + QChar(0x1f)
                + row.value(QStringLiteral("manufacturer")).toString()
                + QChar(0x1f)
                + row.value(QStringLiteral("model_name")).toString();
        };
        const QString left = key(a);
        const QString right = key(b);
        if (left != right)
            return left < right;
        return a.value(QStringLiteral("id")).toInt()
            < b.value(QStringLiteral("id")).toInt();
    });
    return out;
}

bool issueItem(const Issue &issue, QString *createdComponentId)
{
    if (createdComponentId)
        createdComponentId->clear();
    const qint64 id = issue.itemId;
    if (id <= 0 || !issue.issueDate.isValid()
        || issue.issuedTo.trimmed().isEmpty())
        return false;
    // Выдавать можно только свободную позицию. Раньше проверялся лишь
    // written_off, поэтому любой неизвестный статус проходил как выдача.
    QString status, kind;
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT COALESCE(status, ''), COALESCE(item_kind, 'component') "
            "FROM zi_items WHERE id = ?"), { id });
        if (q.next()) {
            status = q.value(0).toString();
            kind = q.value(1).toString();
        }
    }
    if (status != QLatin1String("available"))
        return false;

    // Устройство - самостоятельная единица учёта. Его нельзя 'выдать'
    // внутрь другого компьютера как комплектующее: для возврата со
    // склада используется returnEquipmentFromStore(). Свободное
    // списание/выдача устройства (без equipmentId) допустимо.
    if (kind == QLatin1String("device")
        && !issue.equipmentId.trimmed().isEmpty())
        return false;

    // Выдача на объект учёта (equipment) только по существующей карточке.
    if (!issue.equipmentId.trimmed().isEmpty()) {
        const int exists = scalarInt(QStringLiteral(
            "SELECT COUNT(*) FROM equipment WHERE id = ?"),
            { issue.equipmentId.trimmed() });
        if (exists <= 0)
            return false;
    }

    // Статус склада, строка комплектующего и история должны измениться
    // вместе: при сбое любого шага откатываем всю операцию.
    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();
    if (!dbu::execute(QStringLiteral(
            "UPDATE zi_items SET status = 'written_off', "
            "updated_at = CURRENT_TIMESTAMP WHERE id = ?"), { id })) {
        if (inTx) sdb.rollback();
        return false;
    }

    // Выдача на объект учёта может означать монтаж комплектующего:
    // для типов, ставимых в карточку (этап 21 п.0), создаём строку
    // equipment_components со статусом 'installed'; расходные материалы
    // остаются только в журнале склада.
    bool ok = true;
    QString newComponentId;
    if (!issue.equipmentId.trimmed().isEmpty()) {
        DbQuery sq = dbu::select(QStringLiteral(
            "SELECT COALESCE(tt.name, ''), COALESCE(mf.name, ''), "
            "COALESCE(m.name, ''), COALESCE(it.serial_number, ''), "
            "COALESCE(it.notes, ''), COALESCE(it.capacity, ''), "
            "COALESCE(it.interface_type, '') "
            "FROM zi_items it "
            "LEFT JOIN zi_material_types tt ON tt.id = it.material_type_id "
            "LEFT JOIN zi_manufacturers mf ON mf.id = it.manufacturer_id "
            "LEFT JOIN zi_models m ON m.id = it.model_id "
            "WHERE it.id = ?"), { id });
        if (sq.next()) {
            const QString compCode =
                componentCodeForStoreType(sq.value(0).toString());
            if (!compCode.isEmpty()) {
                const QString makerName = sq.value(1).toString();
                // Этап 21 (багрепорт №6): справочники комплектующих
                // пополняются автоматически, как в БКО - производитель и
                // модель с характеристиками добавляются, если их ещё нет.
                QString eaMaker = makerName.trimmed().isEmpty()
                    ? QString()
                    : dbu::scalar(QStringLiteral(
                          "SELECT id FROM manufacturers WHERE name = ?"),
                          { makerName }).toString();
                if (eaMaker.isEmpty())
                    eaMaker = componentdict::ensureManufacturer(makerName);
                const QString compNotes = QStringLiteral(
                    "Выдано со склада ЗИП (позиция #%1)").arg(id)
                    + (sq.value(4).toString().isEmpty()
                           ? QString()
                           : QStringLiteral("; %1")
                                 .arg(sq.value(4).toString()));
                // Характеристики карточки (spec1..3) из объёма/интерфейса
                // склада - зеркально dispatchDefaultsForComponent
                // (storage: объём+интерфейс; ram/gpu: объём; интерфейсные
                // типы - в 'свою' специчку).
                const QString capacity = sq.value(5).toString();
                const QString iface    = sq.value(6).toString();
                QString s1, s2, s3;
                specSlotsForComponent(compCode, capacity, iface,
                                      &s1, &s2, &s3);
                // Позиция в карточке - следующая за существующими
                // (автоприсвоение '1' игнорировало другие компоненты).
                const int position = scalarInt(QStringLiteral(
                    "SELECT COALESCE(MAX(position), 0) + 1 "
                    "FROM equipment_components WHERE equipment_id = ?"),
                    { issue.equipmentId.trimmed() });
                const QString componentId = DatabaseManager::generateUuid();
                ok = dbu::execute(QStringLiteral(
                    "INSERT INTO equipment_components(id, equipment_id, "
                    "component_type, model, serial_number, "
                    "manufacturer_id, notes, status, position, "
                    "spec1, spec2, spec3) "
                    "VALUES(?,?,?,?,?,?,?, 'installed', ?,?,?,?)"),
                    { componentId, issue.equipmentId.trimmed(), compCode,
                      sq.value(2).toString(), sq.value(3).toString(),
                      eaMaker.isEmpty() ? QVariant() : QVariant(eaMaker),
                      compNotes, position,
                      s1.isEmpty() ? QVariant() : QVariant(s1),
                      s2.isEmpty() ? QVariant() : QVariant(s2),
                      s3.isEmpty() ? QVariant() : QVariant(s3) });
                if (ok)
                    newComponentId = componentId;
                // Модель - в справочник комплектующих (если её там нет).
                componentdict::ensureModel(compCode, sq.value(2).toString(),
                                           eaMaker, makerName,
                                           s1, s2, s3);
            }
        }
    }

    if (!ok
        || !dbu::execute(QStringLiteral(
               "INSERT INTO zi_write_offs(item_id, issued_to, issue_date, "
               "comments, equipment_id) VALUES(?,?,?,?,?)"),
               { id, issue.issuedTo.trimmed(),
                 issue.issueDate.toString(Qt::ISODate),
                 issue.comments.trimmed(),
                 issue.equipmentId.trimmed().isEmpty()
                     ? QVariant() : QVariant(issue.equipmentId.trimmed()) })) {
        if (inTx)
            sdb.rollback();
        return false;
    }
    if (kind == QLatin1String("device")
        && !logDeviceEvent(static_cast<int>(id), issue.equipmentId,
                           QStringLiteral("issued"),
                           QStringLiteral("written_off"),
                           QStringLiteral("Выдано/списано: %1")
                               .arg(issue.issuedTo.trimmed()))) {
        if (inTx)
            sdb.rollback();
        return false;
    }
    if (inTx)
        sdb.commit();
    if (createdComponentId)
        *createdComponentId = newComponentId;
    return true;
}

bool returnItem(int itemId)
{
    // Возврат 'в наличие' для устройства, связанного с карточкой учёта,
    // не меняет состояние карточки - для него есть returnEquipmentFromStore.
    const QVariantMap item = itemById(itemId);
    if (item.isEmpty())
        return false;
    const bool isDevice = item.value(QStringLiteral("item_kind")).toString()
                          == QLatin1String("device");
    if (isDevice
        && !item.value(QStringLiteral("equipment_id")).toString().isEmpty())
        return false;
    if (!isDevice) {
        return dbu::execute(QStringLiteral(
            "UPDATE zi_items SET status = 'available', "
            "updated_at = CURRENT_TIMESTAMP WHERE id = ?"), { itemId });
    }

    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();
    const bool updated = dbu::execute(QStringLiteral(
        "UPDATE zi_items SET status = 'available', "
        "updated_at = CURRENT_TIMESTAMP WHERE id = ?"), { itemId });
    if (!updated
        || !logDeviceEvent(itemId, QString(), QStringLiteral("stock_return"),
                           QStringLiteral("available"),
                           QStringLiteral("Возвращено в наличие"))) {
        if (inTx)
            sdb.rollback();
        return false;
    }
    if (inTx && !sdb.commit()) {
        sdb.rollback();
        return false;
    }
    return true;
}

bool isIssued(int itemId)
{
    return scalarInt(QStringLiteral(
        "SELECT COUNT(*) FROM zi_items "
        "WHERE id = ? AND status = 'written_off'"), { itemId }) > 0;
}

QList<QVariantMap> issueHistory(int itemId)
{
    QString sql = QStringLiteral(
        "SELECT w.id, it.id AS item_id, tt.name AS material_type, "
        "       mf.name AS manufacturer, m.name AS model_name, "
        "       COALESCE(it.serial_number,'') AS serial_number, "
        "       w.issued_to, w.issue_date, w.comments, w.equipment_id, "
        "       COALESCE(e.network_name,'') AS equipment_name "
        "FROM zi_write_offs w "
        "JOIN zi_items it ON it.id = w.item_id "
        "LEFT JOIN zi_material_types tt ON tt.id = it.material_type_id "
        "LEFT JOIN zi_manufacturers mf ON mf.id = it.manufacturer_id "
        "LEFT JOIN zi_models m ON m.id = it.model_id "
        "LEFT JOIN equipment e ON e.id = w.equipment_id ");
    QVariantList binds;
    if (itemId > 0) {
        sql += QStringLiteral("WHERE w.item_id = ? ");
        binds << itemId;
    }
    sql += QStringLiteral("ORDER BY w.issue_date DESC, w.id DESC");

    QList<QVariantMap> out;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        QVariantMap row;
        row.insert(QStringLiteral("history_id"), q.value(0).toInt());
        row.insert(QStringLiteral("item_id"), q.value(1).toInt());
        row.insert(QStringLiteral("material_type"), q.value(2));
        row.insert(QStringLiteral("manufacturer"), q.value(3));
        row.insert(QStringLiteral("model_name"), q.value(4));
        row.insert(QStringLiteral("serial_number"), q.value(5));
        row.insert(QStringLiteral("issued_to"), q.value(6));
        row.insert(QStringLiteral("issue_date"), q.value(7));
        row.insert(QStringLiteral("comments"), q.value(8));
        row.insert(QStringLiteral("equipment_id"), q.value(9));
        row.insert(QStringLiteral("equipment_name"), q.value(10));
        out << row;
    }
    return out;
}

QList<QVariantMap> deviceHistory(int itemId)
{
    QString sql = QStringLiteral(
        "SELECT h.id, h.item_id, COALESCE(h.equipment_id, ''), h.event, "
        "  CASE h.event "
        "    WHEN 'imported' THEN 'Начальная запись' "
        "    WHEN 'added' THEN 'Добавлено на склад' "
        "    WHEN 'sent' THEN 'Отправлено на склад' "
        "    WHEN 'returned' THEN 'Возвращено в учёт' "
        "    WHEN 'card_returned' THEN 'Возвращено в учёт (смена состояния)' "
        "    WHEN 'issued' THEN 'Выдано/списано' "
        "    WHEN 'stock_return' THEN 'Возвращено в наличие' "
        "    WHEN 'deleted' THEN 'Запись склада удалена' "
        "    ELSE h.event END AS event_label, "
        "  COALESCE(h.status, ''), "
        "  CASE h.status "
        "    WHEN 'storage' THEN 'На складе' "
        "    WHEN 'working' THEN 'В работе' "
        "    WHEN 'repair' THEN 'В ремонте' "
        "    WHEN 'broken' THEN 'Неисправно' "
        "    WHEN 'written_off' THEN 'Списано/выдано' "
        "    WHEN 'available' THEN 'В наличии' "
        "    WHEN 'returned' THEN 'Возвращено в учёт' "
        "    WHEN 'deleted' THEN 'Удалено' "
        "    ELSE COALESCE(h.status, '') END AS status_label, "
        "  COALESCE(h.user_login, ''), COALESCE(h.comment, ''), "
        "  h.created_at "
        "FROM zi_device_history h ");
    QVariantList binds;
    if (itemId > 0) {
        sql += QStringLiteral("WHERE h.item_id = ? ");
        binds << itemId;
    }
    sql += QStringLiteral("ORDER BY h.created_at DESC, h.id DESC");

    QList<QVariantMap> out;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        QVariantMap row;
        row.insert(QStringLiteral("history_id"), q.value(0).toInt());
        row.insert(QStringLiteral("item_id"), q.value(1).toInt());
        row.insert(QStringLiteral("equipment_id"), q.value(2));
        row.insert(QStringLiteral("event"), q.value(3));
        row.insert(QStringLiteral("event_label"), q.value(4));
        row.insert(QStringLiteral("status"), q.value(5));
        row.insert(QStringLiteral("status_label"), q.value(6));
        row.insert(QStringLiteral("user_login"), q.value(7));
        row.insert(QStringLiteral("comment"), q.value(8));
        row.insert(QStringLiteral("created_at"), q.value(9));
        out << row;
    }
    return out;
}

// ---------------------------------------------------------------------
// Статистика
// ---------------------------------------------------------------------
Stat stat()
{
    Stat s;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT COUNT(*), "
        "  SUM(CASE WHEN status = 'available' THEN 1 ELSE 0 END), "
        "  SUM(CASE WHEN status = 'written_off' THEN 1 ELSE 0 END) "
        "FROM zi_items"));
    if (q.next()) {
        s.totalItems = q.value(0).toInt();
        s.availableItems = q.value(1).toInt();
        s.writtenOffItems = q.value(2).toInt();
    }
    return s;
}

// =====================================================================
// Этап 20Б (пп. 2): картриджи - модели, совместимость, журнал, отчёты.
// =====================================================================

QList<CartridgeColor> cartridgeColors()
{
    return { { "black", "Чёрный" }, { "cyan", "Голубой" },
             { "magenta", "Пурпурный" }, { "yellow", "Жёлтый" } };
}

QString cartridgeColorLabel(const QString &key)
{
    for (const CartridgeColor &c : cartridgeColors())
        if (key == QLatin1String(c.key))
            return QString::fromUtf8(c.label);
    return key;
}

namespace {

QVariantMap readCartridgeRow(const DbQuery &q)
{
    QVariantMap row;
    row.insert(QStringLiteral("id"), q.value(0).toInt());
    row.insert(QStringLiteral("manufacturer"), q.value(1).toString());
    row.insert(QStringLiteral("name"), q.value(2).toString());
    row.insert(QStringLiteral("color"), q.value(3).toString());
    row.insert(QStringLiteral("yield_pages"), q.value(4).toInt());
    row.insert(QStringLiteral("is_refillable"),
               q.value(5).toInt() != 0);
    row.insert(QStringLiteral("notes"), q.value(6).toString());
    row.insert(QStringLiteral("cartridge_type"), q.value(7).toString());
    return row;
}

const QLatin1String kCartridgeSelect(
    "SELECT m.id, COALESCE(m.manufacturer, ''), m.name, "
    "       COALESCE(m.color, 'black'), COALESCE(m.yield_pages, 0), "
    "       COALESCE(m.is_refillable, 1), COALESCE(m.notes, ''), "
    "       COALESCE(m.cartridge_type, '') ");

} // namespace

/** Типы картриджей для формы модели: значения из справочника моделей +
 *  стандартные (этап 21, доработка п.2 - 'выбор типа из справочника'). */
QStringList cartridgeTypes()
{
    QStringList out{
        QStringLiteral("Лазерный"), QStringLiteral("Струйный"),
        QStringLiteral("Матричный"), QStringLiteral("Термоперенос") };
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT DISTINCT cartridge_type FROM zi_cartridge_models "
        "WHERE COALESCE(TRIM(cartridge_type), '') <> '' "
        "ORDER BY cartridge_type"));
    while (q.next()) {
        const QString v = q.value(0).toString();
        if (!out.contains(v))
            out << v;
    }
    return out;
}

QList<QVariantMap> cartridgeModels(const QString &text)
{
    QString sql = kCartridgeSelect;
    sql += QStringLiteral("FROM zi_cartridge_models m");
    QVariantList binds;
    if (!text.trimmed().isEmpty()) {
        sql += QStringLiteral(" WHERE m.name LIKE ? OR m.manufacturer LIKE ? ");
        const QString pattern = QStringLiteral("%%1%").arg(text.trimmed());
        binds << pattern << pattern;
    }
    sql += QStringLiteral(" ORDER BY COALESCE(m.manufacturer, ''), m.name");

    QList<QVariantMap> out;
    DbQuery q = dbu::select(sql, binds);
    while (q.next())
        out << readCartridgeRow(q);
    return out;
}

int addCartridgeModel(const QString &manufacturer, const QString &name,
                      const QString &colorKey, int yieldPages,
                      bool isRefillable, const QString &notes,
                      const QString &cartridgeType)
{
    const QString v = name.trimmed();
    if (v.isEmpty())
        return -1;
    if (!manufacturer.trimmed().isEmpty()
        && !dbu::execute(QStringLiteral(
            "INSERT OR IGNORE INTO zi_manufacturers(name) VALUES(?)"),
            { manufacturer.trimmed() }))
        return -1;
    dbu::execute(QStringLiteral(
        "INSERT OR IGNORE INTO zi_cartridge_models(manufacturer, name, "
        "color, yield_pages, is_refillable, notes, cartridge_type) "
        "VALUES(?,?,?,?,?,?,?)"),
        { manufacturer.trimmed().isEmpty()
              ? QVariant() : QVariant(manufacturer.trimmed()),
          v, cartridgeColorLabel(colorKey) == colorKey
              ? QStringLiteral("black") : colorKey,
          yieldPages > 0 ? yieldPages : 0, isRefillable ? 1 : 0,
          notes.trimmed(),
          cartridgeType.trimmed().isEmpty()
              ? QVariant() : QVariant(cartridgeType.trimmed()) });
    return scalarInt(QStringLiteral(
        "SELECT id FROM zi_cartridge_models WHERE name = ?"), { v });
}

bool updateCartridgeModel(int id, const QString &manufacturer,
                          const QString &name, const QString &colorKey,
                          int yieldPages, bool isRefillable,
                          const QString &notes, const QString &cartridgeType)
{
    if (id <= 0 || name.trimmed().isEmpty())
        return false;
    if (!manufacturer.trimmed().isEmpty()
        && !dbu::execute(QStringLiteral(
            "INSERT OR IGNORE INTO zi_manufacturers(name) VALUES(?)"),
            { manufacturer.trimmed() }))
        return false;
    return dbu::execute(QStringLiteral(
        "UPDATE zi_cartridge_models SET manufacturer = ?, name = ?, "
        "color = ?, yield_pages = ?, is_refillable = ?, notes = ?, "
        "cartridge_type = ? WHERE id = ?"),
        { manufacturer.trimmed().isEmpty()
              ? QVariant() : QVariant(manufacturer.trimmed()),
          name.trimmed(), cartridgeColorLabel(colorKey) == colorKey
              ? QStringLiteral("black") : colorKey,
          yieldPages > 0 ? yieldPages : 0, isRefillable ? 1 : 0,
          notes.trimmed(),
          cartridgeType.trimmed().isEmpty()
              ? QVariant() : QVariant(cartridgeType.trimmed()),
          id });
}

QVariantMap cartridgeModelById(int id)
{
    QString sql = kCartridgeSelect;
    sql += QStringLiteral("FROM zi_cartridge_models m WHERE m.id = ?");
    DbQuery q = dbu::select(sql, { id });
    return q.next() ? readCartridgeRow(q) : QVariantMap();
}

int cartridgeModelUsageCount(int modelId)
{
    return scalarInt(QStringLiteral(
        "SELECT (SELECT COUNT(*) FROM zi_printer_cartridges "
        "          WHERE cartridge_model_id = ?) + "
        "       (SELECT COUNT(*) FROM zi_cartridge_ledger "
        "          WHERE cartridge_model_id = ?)"), { modelId, modelId });
}

bool deleteCartridgeModel(int id)
{
    if (cartridgeModelUsageCount(id) > 0)
        return false;
    return dbu::execute(QStringLiteral(
        "DELETE FROM zi_cartridge_models WHERE id = ?"), { id });
}

// ---------------------------------------------------------------------
// Совместимость
// ---------------------------------------------------------------------
namespace {

/** Каноническое имя модели из справочника печатающих устройств.
 *  Пусто - модели нет в активном справочнике printer/mfu/kopir. */
QString canonicalPrintingDeviceModel(const QString &model)
{
    const QString m = model.trimmed();
    if (m.isEmpty())
        return QString();
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT TRIM(name) FROM dictionaries "
        "WHERE dict_type IN ('printer', 'mfu', 'kopir') "
        "  AND COALESCE(is_archived, 0) = 0 "
        "  AND TRIM(COALESCE(name, '')) <> '' "
        "  AND LOWER(TRIM(name)) = LOWER(?) "
        "ORDER BY TRIM(name) COLLATE NOCASE LIMIT 1"), { m });
    return q.next() ? q.value(0).toString().trimmed() : QString();
}

/** Условие 'объект - печатающее устройство' (общее для выборок). */
const char *kPrintingEquipmentSql =
    "(UPPER(COALESCE(e.category, '')) = 'PRINTER' "
    " OR COALESCE(et.category, '') = 'printer' "
    " OR LOWER(COALESCE(e.legacy_type_tag, '')) = 'printer')";

/** Условие 'модель устройства есть в активном справочнике ПУ'. */
const char *kModelInDictionarySql =
    "EXISTS (SELECT 1 FROM dictionaries d "
    "        WHERE d.dict_type IN ('printer', 'mfu', 'kopir') "
    "          AND COALESCE(d.is_archived, 0) = 0 "
    "          AND LOWER(TRIM(d.name)) = LOWER(TRIM(e.model)))";

} // namespace

QStringList printerModels()
{
    // Единственный источник - справочник печатающих устройств
    // (dictionaries: printer / mfu / kopir). Карточки техники не
    // участвуют: иначе в 'модели' попадали бы сетевые имена конкретных
    // устройств (багрепорт пользователя).
    QStringList out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT DISTINCT TRIM(name) FROM dictionaries "
        "WHERE dict_type IN ('printer', 'mfu', 'kopir') "
        "  AND COALESCE(is_archived, 0) = 0 "
        "  AND TRIM(COALESCE(name, '')) <> '' "
        "ORDER BY TRIM(name) COLLATE NOCASE"));
    while (q.next()) {
        const QString v = q.value(0).toString().trimmed();
        if (!v.isEmpty() && !out.contains(v, Qt::CaseInsensitive))
            out << v;
    }
    return out;
}

QList<QVariantMap> compatForPrinter(const QString &printerModel)
{
    QList<QVariantMap> out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT m.id, COALESCE(m.manufacturer, ''), m.name, "
        "       COALESCE(m.color, 'black'), COALESCE(m.yield_pages, 0), "
        "       COALESCE(m.is_refillable, 1), COALESCE(m.notes, ''), "
        "       COALESCE(m.cartridge_type, '') "
        "FROM zi_printer_cartridges pc "
        "JOIN zi_cartridge_models m ON m.id = pc.cartridge_model_id "
        "WHERE LOWER(TRIM(pc.printer_model)) = LOWER(TRIM(?)) "
        "ORDER BY COALESCE(m.manufacturer, ''), m.name"),
        { printerModel.trimmed() });
    while (q.next())
        out << readCartridgeRow(q);
    return out;
}

QStringList printerModelsForCartridge(int cartridgeModelId)
{
    QStringList out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT printer_model FROM zi_printer_cartridges "
        "WHERE cartridge_model_id = ? "
        "ORDER BY printer_model COLLATE NOCASE"),
        { cartridgeModelId });
    while (q.next()) {
        const QString v = q.value(0).toString().trimmed();
        if (!v.isEmpty() && !out.contains(v, Qt::CaseInsensitive))
            out << v;
    }
    return out;
}

bool addCompat(const QString &printerModel, int cartridgeModelId)
{
    // Привязка - только к модели из справочника. Свободный текст и
    // сетевые имена устройств больше не принимаются.
    const QString p = canonicalPrintingDeviceModel(printerModel);
    if (p.isEmpty() || cartridgeModelId <= 0)
        return false;
    if (scalarInt(QStringLiteral(
            "SELECT COUNT(*) FROM zi_printer_cartridges "
            "WHERE LOWER(TRIM(printer_model)) = LOWER(?) "
            "  AND cartridge_model_id = ?"),
            { p, cartridgeModelId }) > 0)
        return true;
    return dbu::execute(QStringLiteral(
        "INSERT INTO zi_printer_cartridges(printer_model, cartridge_model_id) "
        "VALUES(?,?)"), { p, cartridgeModelId });
}

bool removeCompat(const QString &printerModel, int cartridgeModelId)
{
    return dbu::execute(QStringLiteral(
        "DELETE FROM zi_printer_cartridges "
        "WHERE LOWER(TRIM(printer_model)) = LOWER(TRIM(?)) "
        "  AND cartridge_model_id = ?"),
        { printerModel.trimmed(), cartridgeModelId });
}

QList<QVariantMap> compatibleEquipmentForCartridge(int cartridgeModelId)
{
    QList<QVariantMap> out;
    if (cartridgeModelId <= 0)
        return out;

    // Для выдачи годится только устройство с точной моделью из
    // справочника (никаких фолбэков на сетевое имя/псевдоним).
    const QString sql = QStringLiteral(
        "SELECT e.id, TRIM(e.model), "
        "       COALESCE(NULLIF(TRIM(e.network_name), ''), "
        "                NULLIF(TRIM(e.alias), ''), TRIM(e.model)) "
        "FROM equipment e "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE COALESCE(e.is_written_off, 0) = 0 "
        "  AND %1 "
        "  AND TRIM(COALESCE(e.model, '')) <> '' "
        "  AND %2 "
        "  AND EXISTS (SELECT 1 FROM zi_printer_cartridges pc "
        "              WHERE pc.cartridge_model_id = ? "
        "                AND LOWER(TRIM(pc.printer_model)) "
        "                    = LOWER(TRIM(e.model))) "
        "ORDER BY 3 COLLATE NOCASE")
        .arg(QString::fromLatin1(kPrintingEquipmentSql),
             QString::fromLatin1(kModelInDictionarySql));

    DbQuery q = dbu::select(sql, { cartridgeModelId });
    while (q.next()) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), q.value(0).toString());
        row.insert(QStringLiteral("model"), q.value(1).toString().trimmed());
        row.insert(QStringLiteral("equipment_name"),
                   q.value(2).toString().trimmed());
        out << row;
    }
    return out;
}

// ---------------------------------------------------------------------
// Журнал движений
// ---------------------------------------------------------------------
bool addLedger(const LedgerEntry &entry)
{
    if (entry.cartridgeModelId <= 0 || !entry.date.isValid()
        || entry.qty <= 0)
        return false;
    if (entry.operation != QLatin1String("receipt")
        && entry.operation != QLatin1String("issue")
        && entry.operation != QLatin1String("refill"))
        return false;
    // Расход всегда привязан к устройству печати (пп. 2: выдача
    // картриджа - только на объект учёта).
    if (entry.operation == QLatin1String("issue")) {
        if (entry.equipmentId.trimmed().isEmpty())
            return false;
        // Физически в одном устройстве не может быть больше одного
        // картриджа одной модели. Замена выполняется отдельно через
        // replaceCartridge(): сначала возврат отработанного, затем выдача.
        if (entry.qty != 1)
            return false;
        // Устройство должно существовать, быть печатающим, не списанным,
        // иметь модель из справочника печатающих устройств (printer/mfu/
        // kopir) и точную привязку совместимости к этой модели.
        // Сетевое имя/псевдоним как 'модель' больше не используются.
        if (scalarInt(QStringLiteral(
                "SELECT COUNT(*) FROM equipment e "
                "LEFT JOIN equipment_types et ON et.id = e.type_id "
                "WHERE e.id = ? AND COALESCE(e.is_written_off, 0) = 0 "
                "  AND %1 "
                "  AND TRIM(COALESCE(e.model, '')) <> '' "
                "  AND %2")
                .arg(QString::fromLatin1(kPrintingEquipmentSql),
                     QString::fromLatin1(kModelInDictionarySql)),
                { entry.equipmentId.trimmed() }) <= 0)
            return false;
        if (scalarInt(QStringLiteral(
                "SELECT COUNT(*) FROM equipment e "
                "JOIN zi_printer_cartridges pc "
                "  ON LOWER(TRIM(pc.printer_model)) = LOWER(TRIM(e.model)) "
                "WHERE e.id = ? AND pc.cartridge_model_id = ?"),
                { entry.equipmentId.trimmed(),
                  entry.cartridgeModelId }) <= 0)
            return false;
        // Нельзя установить второй экземпляр, пока в устройстве есть
        // установленный картридж этой же модели.
        if (cartridgeInstalled(entry.cartridgeModelId,
                               entry.equipmentId) > 0)
            return false;
        // Выдавать можно только новые/заправленные картриджи.
        if (entry.qty > cartridgeStock(entry.cartridgeModelId))
            return false;
    } else if (entry.operation == QLatin1String("receipt")
               && !entry.equipmentId.trimmed().isEmpty()) {
        // Приход с устройством = возврат из оборудования. Снятый
        // картридж считается отработанным и попадает в отдельную кучу;
        // вернуть можно только фактически установленное.
        if (entry.qty > cartridgeInstalled(entry.cartridgeModelId,
                                           entry.equipmentId))
            return false;
    } else if (entry.operation == QLatin1String("refill")) {
        // Заправка превращает отработанный картридж в новый. Нельзя
        // заправить больше, чем лежит в отработанных, и нельзя заправить
        // модель, помеченную как незаправляемая.
        if (scalarInt(QStringLiteral(
                "SELECT COALESCE(is_refillable, 1) "
                "FROM zi_cartridge_models WHERE id = ?"),
                { entry.cartridgeModelId }) != 1)
            return false;
        if (entry.qty > cartridgeUsed(entry.cartridgeModelId))
            return false;
    }
    return dbu::execute(QStringLiteral(
        "INSERT INTO zi_cartridge_ledger(cartridge_model_id, operation, "
        "qty, d_date, equipment_id, comments) VALUES(?,?,?,?,?,?)"),
        { entry.cartridgeModelId, entry.operation,
          entry.qty > 0 ? entry.qty : 1,
          entry.date.toString(Qt::ISODate),
          entry.equipmentId.trimmed().isEmpty()
              ? QVariant() : QVariant(entry.equipmentId.trimmed()),
          entry.comments.trimmed() });
}

bool replaceCartridge(int cartridgeModelId, const QString &equipmentId,
                      const QDate &date, const QString &comments,
                      QString *errorOut)
{
    if (errorOut)
        errorOut->clear();
    const auto fail = [errorOut](const QString &message) {
        if (errorOut)
            *errorOut = message;
        return false;
    };

    const QString eid = equipmentId.trimmed();
    if (cartridgeModelId <= 0 || !date.isValid() || eid.isEmpty())
        return fail(QStringLiteral(
            "Не указана модель картриджа, устройство или дата."));
    const int installed = cartridgeInstalled(cartridgeModelId, eid);
    if (installed <= 0)
        return fail(QStringLiteral(
            "В устройстве нет установленного картриджа этой модели."));
    if (cartridgeStock(cartridgeModelId) <= 0)
        return fail(QStringLiteral(
            "На складе нет нового картриджа этой модели."));

    QSqlDatabase sdb = DatabaseManager::instance().database();
    if (!sdb.transaction())
        return fail(QStringLiteral(
            "Не удалось начать транзакцию замены картриджа."));

    LedgerEntry returned;
    returned.cartridgeModelId = cartridgeModelId;
    returned.operation = QStringLiteral("receipt");
    returned.qty = installed;
    returned.date = date;
    returned.equipmentId = eid;
    returned.comments = installed > 1
        ? QStringLiteral("Отработанные картриджи изъяты перед установкой "
                         "нового (%1 шт.)").arg(installed)
        : QStringLiteral("Отработанный картридж изъят перед установкой "
                         "нового");
    if (!addLedger(returned)) {
        sdb.rollback();
        return fail(QStringLiteral(
            "Не удалось вернуть старый картридж на склад."));
    }

    LedgerEntry issued;
    issued.cartridgeModelId = cartridgeModelId;
    issued.operation = QStringLiteral("issue");
    issued.qty = 1;
    issued.date = date;
    issued.equipmentId = eid;
    issued.comments = comments.trimmed();
    if (!addLedger(issued)) {
        sdb.rollback();
        return fail(QStringLiteral(
            "Не удалось установить новый картридж."));
    }

    if (!sdb.commit()) {
        sdb.rollback();
        return fail(QStringLiteral(
            "Не удалось сохранить замену картриджа."));
    }
    return true;
}

QList<QVariantMap> ledger(int cartridgeModelId)
{
    QString sql = QStringLiteral(
        "SELECT l.id, l.cartridge_model_id, "
        "       COALESCE(m.name, '') AS model_name, l.operation, l.qty, "
        "       l.d_date, l.equipment_id, "
        "       COALESCE(NULLIF(TRIM(e.network_name), ''), "
        "                NULLIF(TRIM(e.alias), ''), NULLIF(TRIM(e.model), ''), '') "
        "       AS eq_name, "
        "       COALESCE(l.comments, '') AS comments "
        "FROM zi_cartridge_ledger l "
        "LEFT JOIN zi_cartridge_models m "
        "       ON m.id = l.cartridge_model_id "
        "LEFT JOIN equipment e ON e.id = l.equipment_id ");
    QVariantList binds;
    if (cartridgeModelId > 0) {
        sql += QStringLiteral("WHERE l.cartridge_model_id = ? ");
        binds << cartridgeModelId;
    }
    sql += QStringLiteral("ORDER BY l.d_date DESC, l.id DESC");

    QList<QVariantMap> out;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        QVariantMap row;
        row.insert(QStringLiteral("history_id"), q.value(0).toInt());
        row.insert(QStringLiteral("cartridge_model_id"), q.value(1).toInt());
        row.insert(QStringLiteral("model_name"), q.value(2).toString());
        row.insert(QStringLiteral("operation"), q.value(3).toString());
        row.insert(QStringLiteral("qty"), q.value(4).toInt());
        row.insert(QStringLiteral("d_date"), q.value(5).toString());
        row.insert(QStringLiteral("equipment_id"), q.value(6));
        row.insert(QStringLiteral("equipment_name"), q.value(7).toString());
        row.insert(QStringLiteral("comments"), q.value(8).toString());
        out << row;
    }
    return out;
}

int cartridgeStock(int cartridgeModelId)
{
    // Новые = приход без устройства − выдачи + заправки. Возвраты
    // с устройством сюда не входят: снятый картридж считается
    // отработанным и должен быть сначала заправлен.
    const int stock = scalarInt(QStringLiteral(
        "SELECT COALESCE(SUM(CASE "
        "  WHEN operation = 'receipt' "
        "       AND COALESCE(TRIM(equipment_id), '') = '' THEN qty "
        "  WHEN operation = 'issue'  THEN -qty "
        "  WHEN operation = 'refill' THEN qty "
        "  ELSE 0 END), 0) "
        "FROM zi_cartridge_ledger WHERE cartridge_model_id = ?"),
        { cartridgeModelId });
    return stock > 0 ? stock : 0;
}

int cartridgeUsed(int cartridgeModelId)
{
    // Отработанные = возвраты с устройством − заправки.
    const int used = scalarInt(QStringLiteral(
        "SELECT COALESCE(SUM(CASE "
        "  WHEN operation = 'receipt' "
        "       AND COALESCE(TRIM(equipment_id), '') <> '' THEN qty "
        "  WHEN operation = 'refill' THEN -qty "
        "  ELSE 0 END), 0) "
        "FROM zi_cartridge_ledger WHERE cartridge_model_id = ?"),
        { cartridgeModelId });
    return used > 0 ? used : 0;
}

int cartridgeInstalled(int cartridgeModelId, const QString &equipmentId)
{
    const int installed = scalarInt(QStringLiteral(
        "SELECT COALESCE(SUM(CASE WHEN operation = 'issue'   THEN qty "
        "                     WHEN operation = 'receipt' THEN -qty "
        "                     ELSE 0 END), 0) "
        "FROM zi_cartridge_ledger "
        "WHERE cartridge_model_id = ? AND equipment_id = ?"),
        { cartridgeModelId, equipmentId.trimmed() });
    return installed > 0 ? installed : 0;
}

QList<ReportRow> cartridgeReport(int cartridgeModelId, int year,
                                 int month, int quarter)
{
    QList<ReportRow> out;
    if (year <= 1999 || year > 9999)
        return out;

    QString sql = QStringLiteral(
        "SELECT SUBSTR(d_date, 1, 7) AS ym, "
        // Приход - только новые картриджи; возвраты с устройств
        // попадают в отработанные и в отчёт как приход не входят.
        "  SUM(CASE WHEN operation = 'receipt' "
        "           AND COALESCE(TRIM(equipment_id), '') = '' "
        "           THEN qty ELSE 0 END), "
        "  SUM(CASE WHEN operation = 'issue'   THEN qty ELSE 0 END), "
        "  SUM(CASE WHEN operation = 'refill'  THEN qty ELSE 0 END) "
        "FROM zi_cartridge_ledger "
        "WHERE d_date >= ? AND d_date <= ? ");
    QVariantList binds;
    // Границы периода: год целиком, квартал или месяц (ВКЛЮЧИТЕЛЬНО).
    int mFrom = 1, mTo = 12;
    if (month >= 1 && month <= 12)
        mFrom = mTo = month;
    else if (quarter >= 1 && quarter <= 4) {
        mFrom = (quarter - 1) * 3 + 1;
        mTo   = quarter * 3;
    }
    binds << QStringLiteral("%1-%2-01")
        .arg(year, 4, 10, QLatin1Char('0'))
        .arg(mFrom, 2, 10, QLatin1Char('0'));
    binds << QStringLiteral("%1-%2-31")
        .arg(year, 4, 10, QLatin1Char('0'))
        .arg(mTo, 2, 10, QLatin1Char('0'));
    if (cartridgeModelId > 0) {
        sql += QStringLiteral("AND cartridge_model_id = ? ");
        binds << cartridgeModelId;
    }
    sql += QStringLiteral("GROUP BY ym ORDER BY ym");

    QHash<QString, ReportRow> byPeriod;
    DbQuery q = dbu::select(sql, binds);
    while (q.next()) {
        ReportRow r;
        r.period = q.value(0).toString();
        r.receipt = q.value(1).toInt();
        r.issue = q.value(2).toInt();
        r.refill = q.value(3).toInt();
        byPeriod.insert(r.period, r);
    }
    // Период показываем целиком: месяцы без движения - нулевые строки
    // (консистентно с пустым месяцем single-month).
    for (int m = mFrom; m <= mTo; ++m) {
        ReportRow r = byPeriod.value(
            QStringLiteral("%1-%2")
                .arg(year, 4, 10, QLatin1Char('0'))
                .arg(m, 2, 10, QLatin1Char('0')),
            ReportRow());
        r.period = QStringLiteral("%1-%2")
            .arg(year, 4, 10, QLatin1Char('0'))
            .arg(m, 2, 10, QLatin1Char('0'));
        out << r;
    }
    return out;
}

// ---------------------------------------------------------------------
// Этап 20В: отправка устройств/комплектующих на склад
// ---------------------------------------------------------------------
namespace {

/** Карта категорий техники -> типы склада для предзаполнения. */
QString storeTypeForCategory(const QString &category,
                             const QString &typeCardName)
{
    const QString c = category.trimmed().toLower();
    if (c == QLatin1String("pc"))
        return QStringLiteral("Системный блок");
    if (c == QLatin1String("printer"))
        return QStringLiteral("Принтер");
    if (c == QLatin1String("scanner"))
        return QStringLiteral("Сканер");
    if (c == QLatin1String("monitor"))
        return QStringLiteral("Монитор");
    if (c == QLatin1String("network"))
        return QStringLiteral("Сетевое оборудование");
    if (c == QLatin1String("ups"))
        return QStringLiteral("Источник бесперебойного питания");
    // Неизвестная категория: используем тип карточки из справочника
    // техники; пустой - 'Прочее'.
    if (!typeCardName.trimmed().isEmpty())
        return typeCardName.trimmed();
    return QStringLiteral("Прочее");
}

/** Карта типов комплектующих -> типы склада (этап 20В). */
QString storeTypeForComponent(const QString &componentType)
{
    static const QHash<QString, QString> kMap = {
        { QStringLiteral("cpu"),          QStringLiteral("Процессор") },
        { QStringLiteral("ram"),          QStringLiteral("Оперативная память") },
        { QStringLiteral("storage"),      QStringLiteral("Жесткий диск") },
        { QStringLiteral("gpu"),          QStringLiteral("Видеокарта") },
        { QStringLiteral("motherboard"),  QStringLiteral("Материнская плата") },
        { QStringLiteral("psu"),          QStringLiteral("Блок питания") },
        { QStringLiteral("case"),         QStringLiteral("Корпус") },
        { QStringLiteral("optical"),      QStringLiteral("Оптический привод") },
        { QStringLiteral("sound"),        QStringLiteral("Звуковая карта") },
        { QStringLiteral("network"),      QStringLiteral("Сетевая карта") },
        { QStringLiteral("cardreader"),   QStringLiteral("Картридер") },
        { QStringLiteral("modem"),        QStringLiteral("Модем") },
        { QStringLiteral("usb"),          QStringLiteral("USB-устройство") },
        { QStringLiteral("pci"),          QStringLiteral("Контроллер") },
        { QStringLiteral("monitor"),      QStringLiteral("Монитор") },
        { QStringLiteral("keyboard"),     QStringLiteral("Клавиатура") },
        { QStringLiteral("mouse"),        QStringLiteral("Мышь") },
        { QStringLiteral("printer"),      QStringLiteral("Принтер") },
        { QStringLiteral("scanner"),      QStringLiteral("Сканер") },
        { QStringLiteral("ups"),          QStringLiteral("Источник бесперебойного питания") },
        { QStringLiteral("other"),        QStringLiteral("Комплектующее") }
    };
    const QString c = componentType.trimmed().toLower();
    return kMap.value(c, QStringLiteral("Комплектующее"));
}

} // namespace

QVariantMap dispatchDefaults(const QString &equipmentId)
{
    QVariantMap out;
    if (equipmentId.trimmed().isEmpty())
        return out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT e.category, COALESCE(t.name, ''), COALESCE(m.name, ''), "
        "COALESCE(e.model, ''), COALESCE(e.serial_number, ''), "
        "COALESCE(e.part_number, ''), COALESCE(e.inventory_number, ''), "
        "COALESCE(e.invoice_number, ''), e.status, "
        "COALESCE((SELECT COUNT(*) FROM zi_items i "
        "          WHERE i.equipment_id = e.id "
        "            AND COALESCE(i.item_kind, 'component') = 'device' "
        "            AND i.status = 'available'), 0) "
        "FROM equipment e "
        "LEFT JOIN equipment_types t ON t.id = e.type_id "
        "LEFT JOIN manufacturers m ON m.id = e.manufacturer_id "
        "WHERE e.id = ?"), { equipmentId.trimmed() });
    if (!q.next())
        return out;
    const QString category     = q.value(0).toString();
    const QString typeCardName = q.value(1).toString();
    const QString manufacturer = q.value(2).toString();
    const QString model        = q.value(3).toString();
    const QString serial       = q.value(4).toString();
    const QString partNumber   = q.value(5).toString();
    const QString inventoryNo  = q.value(6).toString();
    const QString invoiceNo    = q.value(7).toString();
    const QString status       = q.value(8).toString();   // статус карточки
    const int openDeviceItems  = q.value(9).toInt();

    const QString type = storeTypeForCategory(category, typeCardName);
    QString notes = QStringLiteral("Отправлено на склад из карточки");
    if (!inventoryNo.trimmed().isEmpty())
        notes += QStringLiteral(" (инв. № %1)").arg(inventoryNo.trimmed());

    out.insert(QStringLiteral("type"), type);
    out.insert(QStringLiteral("manufacturer"), manufacturer);
    out.insert(QStringLiteral("model"), model);
    out.insert(QStringLiteral("part_number"), partNumber);
    out.insert(QStringLiteral("serial_number"), serial);
    out.insert(QStringLiteral("invoice_number"), invoiceNo);
    out.insert(QStringLiteral("inventory_number"), inventoryNo);
    out.insert(QStringLiteral("category"), category);
    out.insert(QStringLiteral("on_store"), openDeviceItems > 0 ? 1 : 0);
    out.insert(QStringLiteral("previous_status"),
               status == QLatin1String("storage")
                   ? QStringLiteral("working") : status);
    out.insert(QStringLiteral("notes"), notes);
    out.insert(QStringLiteral("equipment_id"), equipmentId.trimmed());
    return out;
}

QVariantMap dispatchDefaultsForComponent(const QString &componentId)
{
    QVariantMap out;
    if (componentId.trimmed().isEmpty())
        return out;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT c.component_type, COALESCE(c.model, ''), "
        "COALESCE(m.name, ''), "
        "COALESCE(c.serial_number, ''), COALESCE(c.inventory_number, ''), "
        "COALESCE(c.spec1, ''), COALESCE(c.spec2, ''), c.status, "
        "c.equipment_id, "
        "COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''), "
        "COALESCE(e.model, ''), ''), "
        "COALESCE(e.inventory_number, '') "
        "FROM equipment_components c "
        "LEFT JOIN manufacturers m ON m.id = c.manufacturer_id "
        "LEFT JOIN equipment e ON e.id = c.equipment_id "
        "WHERE c.id = ?"), { componentId.trimmed() });
    if (!q.next())
        return out;
    const QString componentType = q.value(0).toString();
    const QString model          = q.value(1).toString();
    const QString manufacturer   = q.value(2).toString();
    const QString serial         = q.value(3).toString();
    const QString inventoryNo    = q.value(4).toString();
    const QString spec1          = q.value(5).toString();
    const QString spec2          = q.value(6).toString();
    const QString status         = q.value(7).toString();
    const QString equipmentId    = q.value(8).toString();
    const QString hostModel      = q.value(9).toString();
    const QString hostInventory  = q.value(10).toString();

    QString notes = QStringLiteral("Снято с %1").arg(hostModel);
    if (!hostInventory.trimmed().isEmpty())
        notes += QStringLiteral(" (инв. № %1)").arg(hostInventory.trimmed());
    if (!inventoryNo.trimmed().isEmpty())
        notes += QStringLiteral(", инв. № компонента %1")
                     .arg(inventoryNo.trimmed());

    out.insert(QStringLiteral("type"), storeTypeForComponent(componentType));
    out.insert(QStringLiteral("manufacturer"), manufacturer);
    out.insert(QStringLiteral("model"), model);
    out.insert(QStringLiteral("part_number"), QString());
    out.insert(QStringLiteral("serial_number"), serial);
    out.insert(QStringLiteral("invoice_number"), QString());
    out.insert(QStringLiteral("inventory_number"), inventoryNo);
    out.insert(QStringLiteral("component_id"), componentId);
    out.insert(QStringLiteral("equipment_id"), equipmentId);
    out.insert(QStringLiteral("host_model"), hostModel);
    out.insert(QStringLiteral("host_inventory"), hostInventory);
    out.insert(QStringLiteral("on_store"),
               status == QLatin1String("storage") ? 1 : 0);
    out.insert(QStringLiteral("notes"), notes);
    out.insert(QStringLiteral("capacity"),
               componentType == QLatin1String("storage")
                   || componentType == QLatin1String("ram")
                   || componentType == QLatin1String("gpu")
                   ? spec1 : QString());
    out.insert(QStringLiteral("interface_type"),
               componentType == QLatin1String("storage") ? spec2 : QString());
    return out;
}

namespace {

/** Общий хвост отправки: позиция уже создана (addItem вернулся с id),
 *  пометить источник ('storage' для устройства; для комплектующего
 *  - удалить строку из карточки, позиция склада хранит данные) и
 *  записать журнал. Возвращает itemId или -1 при неуспехе UPDATE
 *  (вызывающая сторона откатит транзакцию). */
int finishDispatch(const QString &kind, const QString &sourceId,
                   const QString &notes, int itemId)
{
    // Этап 21 п.0: комплектующее УБИРАЕТСЯ из карточки (строка
    // equipment_components удаляется; данные живут в позиции склада),
    // устройство лишь помечается status='storage'.
    const QString sql = kind == QLatin1String("component")
        ? QStringLiteral("DELETE FROM equipment_components WHERE id = ?")
        : QStringLiteral("UPDATE equipment SET status = 'storage', "
                         "updated_at = CURRENT_TIMESTAMP WHERE id = ?");
    if (!dbu::execute(sql, { sourceId.trimmed() }))
        return -1;
    const QString action = kind == QLatin1String("component")
        ? QStringLiteral("delete") : QStringLiteral("update");
    DatabaseManager::instance().logAction(
        action,
        kind == QLatin1String("component")
            ? QStringLiteral("equipment_component") : QStringLiteral("equipment"),
        sourceId.trimmed(),
        QStringLiteral("Этап 20В: отправлено на склад (позиция #%1) - %2")
            .arg(itemId).arg(notes));
    return itemId;
}

} // namespace

int sendEquipmentToStore(const QString &equipmentId,
                         const QVariantMap &fields)
{
    if (equipmentId.trimmed().isEmpty())
        return -1;
    // Уже есть активная складская позиция этого устройства - повторная
    // отправка запрещена. Само состояние 'storage' без позиции (например,
    // ручная пометка) не мешает создать позицию.
    QString currentStatus;
    bool writtenOff = false;
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT status, COALESCE(is_written_off, 0) "
            "FROM equipment WHERE id = ?"), { equipmentId.trimmed() });
        if (!q.next())
            return -1;
        currentStatus = q.value(0).toString();
        writtenOff = q.value(1).toInt() != 0;
    }
    if (writtenOff)
        return -4;
    const int openItems = scalarInt(QStringLiteral(
        "SELECT COUNT(*) FROM zi_items "
        "WHERE equipment_id = ? AND status = 'available' "
        "  AND COALESCE(item_kind, 'component') = 'device'"),
        { equipmentId.trimmed() });
    if (openItems > 0)
        return -2;

    // Повторная отправка после возврата: у устройства должна быть одна
    // складская позиция, поэтому переиспользуем прежнюю возвращённую,
    // а не создаём новую. Старые возвращённые дубли (если остались от
    // предыдущих версий) удаляем в той же транзакции.
    int reuseItemId = -1;
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT id FROM zi_items "
            "WHERE equipment_id = ? AND status = 'returned' "
            "  AND COALESCE(item_kind, 'component') = 'device' "
            "ORDER BY id DESC LIMIT 1"), { equipmentId.trimmed() });
        if (q.next())
            reuseItemId = q.value(0).toInt();
    }

    const QString type  = fields.value("type").toString();
    const QString maker = fields.value("manufacturer").toString();
    const QString model = fields.value("model").toString();
    const QString notes = fields.value("notes").toString();
    if (type.trimmed().isEmpty() || model.trimmed().isEmpty())
        return -1;

    // Состояние, в которое устройство вернётся по умолчанию. 'storage'
    // как предыдущее состояние бесполезно - подставляем 'В работе'.
    const QString returnStatus =
        currentStatus == QLatin1String("repair")
            || currentStatus == QLatin1String("broken")
        ? currentStatus : QStringLiteral("working");

    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();
    int itemId = -1;
    if (reuseItemId > 0) {
        // Поля позиции обновляем по текущей карточке: пока устройство
        // было в учёте, модель/серийник/инв. № могли измениться.
        addMaterialType(type);
        addManufacturer(maker);
        addModel(type, maker, model);
        const int typeId = typeIdx(type);
        const int firmId = manufacturerIdx(maker);
        const int mid = modelIdx(type, maker, model);
        if (typeId < 0 || firmId < 0 || mid < 0) {
            if (inTx) sdb.rollback();
            return -1;
        }
        const QDate arrivalDate = fields.value("arrival_date").toDate();
        const QString arrival = arrivalDate.isValid()
            ? arrivalDate.toString(Qt::ISODate)
            : QDate::currentDate().toString(Qt::ISODate);
        const bool updated = dbu::execute(QStringLiteral(
            "UPDATE zi_items SET material_type_id = ?, manufacturer_id = ?, "
            "model_id = ?, part_number = ?, serial_number = ?, capacity = ?, "
            "interface_type = ?, notes = ?, arrival_date = ?, "
            "invoice_number = ?, equipment_id = ?, status = 'available', "
            "item_kind = 'device', return_status = ?, "
            "updated_at = CURRENT_TIMESTAMP "
            "WHERE id = ? AND status = 'returned'"),
            { typeId, firmId, mid,
              fields.value("part_number").toString().trimmed(),
              fields.value("serial_number").toString().trimmed(),
              fields.value("capacity").toString().trimmed(),
              fields.value("interface_type").toString().trimmed(),
              notes.trimmed(), arrival,
              fields.value("invoice_number").toString().trimmed(),
              equipmentId.trimmed(), returnStatus, reuseItemId });
        const bool cleaned = updated && dbu::execute(QStringLiteral(
            "DELETE FROM zi_items "
            "WHERE equipment_id = ? AND status = 'returned' "
            "  AND COALESCE(item_kind, 'component') = 'device' "
            "  AND id <> ?"),
            { equipmentId.trimmed(), reuseItemId });
        if (!cleaned) {
            if (inTx) sdb.rollback();
            return -1;
        }
        itemId = reuseItemId;
    } else {
        itemId = addItem(type, maker, model,
                         fields.value("part_number").toString(),
                         fields.value("serial_number").toString(),
                         fields.value("capacity").toString(),
                         fields.value("interface_type").toString(),
                         notes,
                         fields.value("arrival_date").toDate(),
                         fields.value("invoice_number").toString(),
                         1, equipmentId,
                         QStringLiteral("device"), returnStatus);
    }
    if (itemId <= 0) {
        if (inTx) sdb.rollback();
        return -1;
    }
    const int rc = finishDispatch(QStringLiteral("equipment"),
                                  equipmentId, notes, itemId);
    if (rc <= 0) {
        if (inTx)
            sdb.rollback();
        return rc;
    }
    const QString historyComment = reuseItemId > 0
        ? QStringLiteral("Повторно отправлено на склад из карточки; "
                         "прежнее состояние карточки: <b>%1</b>")
              .arg(equipmentStatusLabel(currentStatus))
        : QStringLiteral("Отправлено на склад из карточки; "
                         "состояние до отправки: <b>%1</b>")
              .arg(equipmentStatusLabel(currentStatus));
    if (!logDeviceEvent(itemId, equipmentId, QStringLiteral("sent"),
                        QStringLiteral("storage"), historyComment)) {
        if (inTx)
            sdb.rollback();
        return -1;
    }
    if (inTx && !sdb.commit()) {
        sdb.rollback();
        return -1;
    }
    return itemId;
}

int sendComponentToStore(const QString &componentId,
                         const QVariantMap &fields)
{
    if (componentId.trimmed().isEmpty())
        return -1;
    // Статус и карточка-владелец комплектующего берутся из БД: владелец
    // остаётся ссылкой zi_items.equipment_id (этап 20В).
    QString onStore, ownerEquipment;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT status, COALESCE(equipment_id, '') "
        "FROM equipment_components WHERE id = ?"),
        { componentId.trimmed() });
    if (q.next()) {
        onStore = q.value(0).toString();
        ownerEquipment = q.value(1).toString();
    } else {
        return -1;
    }
    if (onStore == QLatin1String("storage") || onStore == QLatin1String("written_off"))
        return -2;

    const QString type  = fields.value("type").toString();
    const QString model = fields.value("model").toString();
    const QString notes = fields.value("notes").toString();
    if (type.trimmed().isEmpty() || model.trimmed().isEmpty())
        return -1;

    // Этап 21 (доработка п.1): защита от дублей одного и того же
    // комплектующего (совпадают тип+модель+серийный номер).
    const QString serial = fields.value("serial_number").toString().trimmed();
    if (!serial.isEmpty() && !ownerEquipment.isEmpty()) {
        // 1) Уже есть приход-позиция этого же комплектующего,
        //    отправлявшаяся на склад из этого же объекта, - повтор не нужен.
        const int openDup = scalarInt(QStringLiteral(
            "SELECT COUNT(*) FROM zi_items i "
            "JOIN zi_models m2 ON m2.id = i.model_id "
            "WHERE i.status = 'available' AND i.equipment_id = ? "
            "  AND COALESCE(i.item_kind, 'component') = 'component' "
            "  AND COALESCE(i.serial_number, '') = ? AND m2.name = ?"),
            { ownerEquipment, serial, model.trimmed() });
        if (openDup > 0)
            return -3;
        // 2) Ранее это комплектующее выдавалось СО СКЛАДА в этот же
        //    объект (позиция выдан) - возвращаем её на склад вместо
        //    создания прихода-дубля.
        const int prevId = scalarInt(QStringLiteral(
            "SELECT i.id FROM zi_items i "
            "JOIN zi_models m2 ON m2.id = i.model_id "
            "WHERE i.status = 'written_off' "
            "  AND COALESCE(i.item_kind, 'component') = 'component' "
            "  AND COALESCE(i.serial_number, '') = ? AND m2.name = ? "
            "  AND EXISTS (SELECT 1 FROM zi_write_offs w "
            "              WHERE w.item_id = i.id AND w.equipment_id = ?) "
            "ORDER BY i.id LIMIT 1"),
            { serial, model.trimmed(), ownerEquipment });
        if (prevId > 0) {
            const QString cap = fields.value("capacity").toString().trimmed();
            const QString ifc = fields.value("interface_type").toString().trimmed();
            QSqlDatabase sdb2 = DatabaseManager::instance().database();
            const bool inTx2 = sdb2.transaction();
            bool ok2 = dbu::execute(QStringLiteral(
                "UPDATE zi_items SET status = 'available', "
                "capacity = CASE WHEN COALESCE(capacity,'') = '' AND ? <> '' "
                "           THEN ? ELSE capacity END, "
                "interface_type = CASE WHEN COALESCE(interface_type,'') = '' "
                "           AND ? <> '' THEN ? ELSE interface_type END, "
                "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
                { cap, cap.isEmpty() ? QVariant() : QVariant(cap),
                  ifc, ifc.isEmpty() ? QVariant() : QVariant(ifc), prevId });
            if (ok2) {
                const int rc2 = finishDispatch(QStringLiteral("component"),
                                               componentId, notes, prevId);
                if (rc2 > 0) {
                    if (inTx2) sdb2.commit();
                    return rc2;
                }
            }
            if (inTx2) sdb2.rollback();
            return -1;
        }
    }

    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();
    const int itemId = addItem(type,
                               fields.value("manufacturer").toString(),
                               model,
                               fields.value("part_number").toString(),
                               fields.value("serial_number").toString(),
                               fields.value("capacity").toString(),
                               fields.value("interface_type").toString(),
                               notes,
                               fields.value("arrival_date").toDate(),
                               fields.value("invoice_number").toString(),
                               1,
                               ownerEquipment.isEmpty()
                                   ? componentId : ownerEquipment,
                               QStringLiteral("component"));
    if (itemId <= 0) {
        if (inTx) sdb.rollback();
        return -1;
    }
    const int rc = finishDispatch(QStringLiteral("component"),
                                  componentId, notes, itemId);
    if (rc <= 0 && inTx) { sdb.rollback(); return rc; }
    if (inTx) sdb.commit();
    return itemId;
}

bool returnEquipmentFromStore(int itemId, const QString &newStatus,
                              QString *errorOut)
{
    if (errorOut)
        errorOut->clear();
    const QString status = newStatus.trimmed().toLower();
    if (status != QLatin1String("working")
        && status != QLatin1String("repair")
        && status != QLatin1String("broken")) {
        if (errorOut)
            *errorOut = QStringLiteral("Недопустимое состояние устройства.");
        return false;
    }

    int storeStatus = 0;
    QString kind, equipmentId;
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT CASE WHEN status = 'available' THEN 1 ELSE 0 END, "
            "       COALESCE(item_kind, 'component'), "
            "       COALESCE(equipment_id, '') "
            "FROM zi_items WHERE id = ?"), { itemId });
        if (!q.next()) {
            if (errorOut)
                *errorOut = QStringLiteral("Складская позиция не найдена.");
            return false;
        }
        storeStatus = q.value(0).toInt();
        kind = q.value(1).toString();
        equipmentId = q.value(2).toString();
    }
    if (kind != QLatin1String("device")) {
        if (errorOut)
            *errorOut = QStringLiteral(
                "Это комплектующее, а не устройство: используйте 'Выдать'.");
        return false;
    }
    if (storeStatus != 1) {
        if (errorOut)
            *errorOut = QStringLiteral(
                "Позиция уже возвращена в учёт или выдана.");
        return false;
    }
    if (equipmentId.trimmed().isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral(
                "Складская позиция не связана с карточкой устройства.");
        return false;
    }
    if (scalarInt(QStringLiteral(
            "SELECT COUNT(*) FROM equipment "
            "WHERE id = ? AND COALESCE(is_written_off, 0) = 0"),
            { equipmentId }) <= 0) {
        if (errorOut)
            *errorOut = QStringLiteral(
                "Карточка устройства не найдена или списана.");
        return false;
    }

    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();
    const bool equipmentOk = dbu::execute(QStringLiteral(
        "UPDATE equipment SET status = ?, updated_at = CURRENT_TIMESTAMP "
        "WHERE id = ? AND COALESCE(is_written_off, 0) = 0"),
        { status, equipmentId });
    const bool stockOk = equipmentOk && dbu::execute(QStringLiteral(
        "UPDATE zi_items SET status = 'returned', "
        "updated_at = CURRENT_TIMESTAMP "
        "WHERE id = ? AND status = 'available'"), { itemId });
    if (!stockOk) {
        if (inTx)
            sdb.rollback();
        if (errorOut)
            *errorOut = equipmentOk
                ? QStringLiteral("Не удалось закрыть складскую позицию.")
                : QStringLiteral("Карточка устройства не найдена или списана.");
        return false;
    }
    if (!logDeviceEvent(itemId, equipmentId, QStringLiteral("returned"),
                        status,
                        QStringLiteral("Возвращено в учёт из склада; "
                                       "новое состояние карточки: <b>%1</b>")
                            .arg(equipmentStatusLabel(status)))) {
        if (inTx)
            sdb.rollback();
        if (errorOut)
            *errorOut = QStringLiteral(
                "Не удалось записать историю возврата устройства.");
        return false;
    }
    if (inTx && !sdb.commit()) {
        sdb.rollback();
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось зафиксировать возврат.");
        return false;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("update"), QStringLiteral("equipment"), equipmentId,
        QStringLiteral("Возврат устройства со склада (позиция #%1), "
                       "состояние: %2").arg(itemId).arg(status));
    return true;
}

bool closeDeviceStoreItemForEquipment(const QString &equipmentId,
                                      QString *errorOut)
{
    if (errorOut)
        errorOut->clear();
    if (equipmentId.trimmed().isEmpty())
        return true;

    QList<int> ids;
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT id FROM zi_items "
        "WHERE equipment_id = ? AND status = 'available' "
        "  AND COALESCE(item_kind, 'component') = 'device'"),
        { equipmentId.trimmed() });
    while (q.next())
        ids << q.value(0).toInt();
    if (ids.isEmpty())
        return true;

    QString cardStatus;
    {
        DbQuery st = dbu::select(QStringLiteral(
            "SELECT COALESCE(status, '') FROM equipment WHERE id = ?"),
            { equipmentId.trimmed() });
        if (st.next())
            cardStatus = st.value(0).toString();
    }

    QSqlDatabase sdb = DatabaseManager::instance().database();
    const bool inTx = sdb.transaction();
    for (int id : ids) {
        if (!dbu::execute(QStringLiteral(
                "UPDATE zi_items SET status = 'returned', "
                "updated_at = CURRENT_TIMESTAMP WHERE id = ?"), { id })) {
            if (inTx)
                sdb.rollback();
            if (errorOut)
                *errorOut = QStringLiteral(
                    "Не удалось закрыть складскую позицию устройства.");
            return false;
        }
        if (!logDeviceEvent(
                id, equipmentId, QStringLiteral("card_returned"), cardStatus,
                QStringLiteral("Карточка переведена в состояние <b>%1</b>; "
                               "складская позиция закрыта.")
                    .arg(equipmentStatusLabel(cardStatus)))) {
            if (inTx)
                sdb.rollback();
            if (errorOut)
                *errorOut = QStringLiteral(
                    "Не удалось записать историю возврата устройства.");
            return false;
        }
    }
    if (inTx && !sdb.commit()) {
        sdb.rollback();
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось зафиксировать возврат.");
        return false;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("update"), QStringLiteral("equipment"),
        equipmentId.trimmed(),
        QStringLiteral("Устройство возвращено в учёт; закрыто позиций "
                       "склада: %1").arg(ids.size()));
    return true;
}

} // namespace zipstore
