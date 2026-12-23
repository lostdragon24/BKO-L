#ifndef ZIPSTORE_H
#define ZIPSTORE_H

// ---------------------------------------------------------------------
// Этап 20 (пп. 2): универсальный складской модуль на базе программы
// ZIP (/home/alex/develop/ZIP/, C++/Qt6, GPLv2) - портировано ядро
// учёта ЗИП: типы -> производители -> модели -> единицы на складе ->
// история выдач/списаний; для устройств - отдельная история складских
// операций (zi_device_history).
//
// Отличия от оригинала ZIP (приспособление к общей базе системы):
//  • таблицы в ОБЩЕЙ базе EquipmentAccounting с префиксом zi_ (в EA
//    уже заняты имена manufacturers/models);
//  • выдача (списание) дополнительно может указывать объект учёта
//    (equipment_id) - 'выдать на технику', иначе свободное списание;
//  • id целые (INTEGER PK), как в исходной программе ZIP;
//  • только prepared SQL, без UI (модуль возвращает структуры).
// ---------------------------------------------------------------------

#include <QDate>
#include <QList>
#include <QMap>
#include <QString>
#include <QVariantMap>
#include <QVariant>

class DatabaseManager;

namespace zipstore {

/** Статистика склада (для будущего дашборда/заголовка). */
struct Stat
{
    int totalItems = 0;
    int availableItems = 0;
    int writtenOffItems = 0;
};

// --- Справочники (типы материалов / производители / модели) -----------
bool addMaterialType(const QString &name);
QStringList materialTypes();
bool deleteMaterialType(const QString &name);          // не удаляет используемый
bool addManufacturer(const QString &name);
QStringList manufacturers();
bool deleteManufacturer(const QString &name);
bool addModel(const QString &materialType, const QString &manufacturer,
              const QString &modelName);
QStringList modelsByTypeAndManufacturer(const QString &materialType,
                                        const QString &manufacturer);
bool deleteModel(const QString &materialType, const QString &manufacturer,
                 const QString &modelName);

/** Число единиц склада, привязанных к справочнику (для запретов удаления). */
int usageCountOfMaterialType(const QString &name);
int usageCountOfManufacturer(const QString &name);
int usageCountOfModel(const QString &materialType, const QString &manufacturer,
                      const QString &modelName);

// --- Единицы склада ---------------------------------------------------
/** Добавить позицию(и) на склад; возвращает id последней записи или -1.
 *  sourceEquipmentId - необязательная обратная ссылка на карточку-источник
 *  (этап 20В: отправка устройства/комплектующего на склад).
 *  itemKind - 'device' (самостоятельное устройство) или 'component'
 *  (комплектующее/расходник), по умолчанию 'component'. returnStatus -
 *  состояние карточки устройства до отправки на склад (для возврата). */
int addItem(const QString &materialType, const QString &manufacturer,
            const QString &modelName, const QString &partNumber,
            const QString &serialNumber, const QString &capacity,
            const QString &interfaceType, const QString &notes,
            const QDate &arrivalDate, const QString &invoiceNumber, int qty = 1,
            const QString &sourceEquipmentId = QString(),
            const QString &itemKind = QStringLiteral("component"),
            const QString &returnStatus = QString());

/** Обновить позицию; false если позиция не найдена/ошибка или если
 *  это связанная с карточкой позиция устройства (она только для чтения
 *  до возврата устройства в учёт). */
bool updateItem(int itemId, const QString &materialType,
                const QString &manufacturer, const QString &modelName,
                const QString &partNumber, const QString &serialNumber,
                const QString &capacity, const QString &interfaceType,
                const QString &notes, const QDate &arrivalDate,
                const QString &invoiceNumber);

/** Удалить позицию. Связанную позицию устройства удалять разрешено
 *  (например, ошибочное добавление): если карточка была в состоянии
 *  'storage' и других активных позиций устройства нет, она возвращается
 *  в учёт в сохранённое return_status (working/repair/broken). Признак
 *  списания карточки не сбрасывается. История устройства сохраняется. */
bool deleteItem(int itemId);
QVariantMap itemById(int itemId);
/** Фильтр: text / material_type / manufacturer / model_name /
 *  part_number / serial_number / status / item_kind (пустые ключи
 *  игнорируются; text - поиск LIKE по всем текстовым полям). */
QList<QVariantMap> filterItems(const QVariantMap &filters);
QList<QVariantMap> allItems();
QList<QVariantMap> searchItems(const QString &text);

// --- Выдача / списание ------------------------------------------------
struct Issue
{
    int    itemId = 0;
    QString issuedTo;         // кому/куда (текст, как в ZIP)
    QDate  issueDate;         // дата выдачи/списания
    QString comments;         // комментарий/причина
    QString equipmentId;      // объект учёта (пусто = свободное списание)
};
/** Выдать (equipmentId) / списать (пусто equipmentId) единицу склада.
 *  createdComponentId (необязательный) получает id созданной строки
 *  equipment_components - чтобы UI мог выделить её после перезагрузки. */
bool issueItem(const Issue &issue, QString *createdComponentId = nullptr);
/** Возврат единицы в наличие (запись остаётся в истории). */
bool returnItem(int itemId);
bool isIssued(int itemId);
QList<QVariantMap> issueHistory(int itemId = 0);   // 0 = вся история

/** История складской позиции устройства: отправка на склад, возврат в
 *  учёт (включая возврат сменой состояния карточки), выдача свободного
 *  устройства и удаление записи. 0 - история всех устройств. */
QList<QVariantMap> deviceHistory(int itemId = 0);

/** Типы склада, которые можно выдать как данный тип комплектующего.
 *  Обратная карта componentCodeForStoreType; для накопителей возвращает
 *  оба типа ('Жесткий диск' и 'SSD накопитель'). Пусто - тип не
 *  устанавливается в карточку (расходный материал). */
QStringList storeTypesForComponentType(const QString &componentType);

/** Позиции склада В НАЛИЧИИ, подходящие для выдачи в карточку техники:
 *  фильтр по status='available' и типам склада для componentTypes
 *  (например, {"storage"} -> HDD + SSD). text - необязательный поиск
 *  по реквизитам позиции. */
QList<QVariantMap> availableForComponents(const QStringList &componentTypes,
                                          const QString &text = QString());

// --- Статистика --------------------------------------------------------
Stat stat();

// --- Этап 20В: отправка устройств/комплектующих на склад ---------------
/** Предзаполнитель полей позиции по карточке техники. Ключи:
 *  equipment_id / type / manufacturer / model / part_number /
 *  serial_number / invoice_number / inventory_number / category /
 *  on_store (0|1) / notes. Пустая карта - карточка не найдена. */
QVariantMap dispatchDefaults(const QString &equipmentId);

/** То же по строке комплектующего (equipment_components); ключи те же
 *  плюс component_id / host_model / host_inventory. */
QVariantMap dispatchDefaultsForComponent(const QString &componentId);

/** Создать (или переиспользовать возвращённую) одну позицию склада из
 *  устройства: имя/тип/серийник берутся из fields, источник остаётся в
 *  zi_items.equipment_id; карточка получает equipment.status='storage'.
 *  На устройство всегда одна складская позиция - повторная отправка
 *  обновляет прежнюю возвращённую, а не создаёт дубль.
 *  Возвращает id позиции; -1 - ошибка; -2 - устройство уже числится
 *  на складе; -4 - списано. */
int sendEquipmentToStore(const QString &equipmentId,
                         const QVariantMap &fields);

/** То же для комплектующего: позиция создаётся с equipment_id = id
 *  карточки-владельца (техники, с которой снято), строка комплектующего
 *  удаляется из карточки (данные остаются в позиции склада), а карточка
 *  устройства не меняет состояние. */
int sendComponentToStore(const QString &componentId,
                         const QVariantMap &fields);

/** Раздел складской позиции: 'device' или 'component'. */
QString itemKind(int itemId);

/** Вернуть устройство со склада в учёт. Позиция должна быть device и
 *  available, карточка - существовать и не быть списанной. newStatus -
 *  новое состояние карточки ('working'/'repair'/'broken'). Позиция
 *  склада получает статус 'returned'; в другой компьютер устройство
 *  не 'выдаётся'. */
bool returnEquipmentFromStore(int itemId, const QString &newStatus,
                              QString *errorOut = nullptr);

/** Карточку вернули в учёт через смену статуса: закрыть её открытую
 *  складскую позицию устройства (status='returned'). Если позиции нет,
 *  это не ошибка. */
bool closeDeviceStoreItemForEquipment(const QString &equipmentId,
                                      QString *errorOut = nullptr);

// ---------------------------------------------------------------------
// Этап 20Б (пп. 2): картриджи - справочник моделей, совместимость
// 'модель устройства печати -> модели картриджей' (жёсткая привязка,
// справочник), журнал движений приход/расход/заправка и отчёты
// по модели за месяц / квартал / год.
// ---------------------------------------------------------------------

/** Цвет картриджа (ключ и подпись). */
struct CartridgeColor
{
    const char *key;      // 'black' / 'cyan' / …
    const char *label;    // подпись для UI
};
QList<CartridgeColor> cartridgeColors();
QString cartridgeColorLabel(const QString &key);   // 'black' -> 'Чёрный'

/** Справочник моделей картриджей. */
QList<QVariantMap> cartridgeModels(const QString &text = QString());
/** Типы картриджей (лазерный/струйный/…): стандартные + из справочника. */
QStringList cartridgeTypes();
int addCartridgeModel(const QString &manufacturer, const QString &name,
                 const QString &colorKey, int yieldPages, bool isRefillable,
                 const QString &notes, const QString &cartridgeType = QString());
bool updateCartridgeModel(int id, const QString &manufacturer,
                          const QString &name, const QString &colorKey,
                          int yieldPages, bool isRefillable,
                          const QString &notes,
                          const QString &cartridgeType = QString());
QVariantMap cartridgeModelById(int id);
int    cartridgeModelUsageCount(int modelId);      // совместимость+журнал
bool   deleteCartridgeModel(int id);

// --- Совместимость ------------------------------------------------------
/** Модели печатающих устройств из справочника dictionaries
 *  (dict_type = printer / mfu / kopir, без архивных). Именно этот
 *  список - единственный источник привязки совместимости: карточки
 *  техники и их сетевые имена сюда не подмешиваются. */
QStringList printerModels();
/** Совместимые картриджи (id/manufacturer/name -> …). */
QList<QVariantMap> compatForPrinter(const QString &printerModel);
/** Модели печатающих устройств, совместимые с моделью картриджа. */
QStringList printerModelsForCartridge(int cartridgeModelId);
/** Добавить связь 'модель из справочника -> картридж'. Модель обязана
 *  присутствовать в справочнике печатающих устройств (printer/mfu/kopir);
 *  произвольные имена и сетевые имена устройств отклоняются. */
bool addCompat(const QString &printerModel, int cartridgeModelId);
bool removeCompat(const QString &printerModel, int cartridgeModelId);

/** Печатающие устройства, на которые можно выдать модель картриджа:
 *  не списаны, модель заполнена, входит в справочник печатающих
 *  устройств и совместима с картриджем (zi_printer_cartridges).
 *  Поля: id, model, equipment_name (сетевое имя -> псевдоним -> модель). */
QList<QVariantMap> compatibleEquipmentForCartridge(int cartridgeModelId);

// --- Журнал движений ----------------------------------------------------
struct LedgerEntry
{
    int     cartridgeModelId = 0;
    QString operation;        // 'receipt' / 'issue' / 'refill'
    int     qty = 1;
    QDate   date;
    QString equipmentId;      // расход: куда установили (объект учёта)
    QString comments;
};
/** Записать движение: приход ('receipt'), расход ('issue', - объект
 *  учёта обязателен), заправка ('refill').
 *
 *  Физическая модель:
 *    • приход без устройства - новые картриджи;
 *    • расход - установка нового картриджа (не более одного экземпляра
 *      одной модели в одном устройстве);
 *    • приход с устройством - возврат снятого картриджа, он попадает в
 *      'отработанные' и не может быть выдан как новый;
 *    • заправка переводит отработанные картриджи в новые. */
bool addLedger(const LedgerEntry &entry);
QList<QVariantMap> ledger(int cartridgeModelId = 0);  // 0 = весь журнал

/** Новые/заправленные картриджи, доступные к выдаче. */
int cartridgeStock(int cartridgeModelId);

/** Отработанные картриджи на складе (ожидают заправки). */
int cartridgeUsed(int cartridgeModelId);

/** Сколько картриджей этой модели фактически установлено в указанном
 *  устройстве (расход − возвраты); возврат ограничен этим числом. */
int cartridgeInstalled(int cartridgeModelId, const QString &equipmentId);

/** Заменить установленный в устройстве картридж: все фактически
 *  установленные экземпляры этой модели возвращаются на склад как
 *  отработанные, затем выдаётся один новый. Операция атомарна.
 *  Возвращает false, если менять нечего или нет нового картриджа. */
bool replaceCartridge(int cartridgeModelId, const QString &equipmentId,
                      const QDate &date, const QString &comments,
                      QString *errorOut = nullptr);

// --- Отчёты Приход\Расход\Заправка --------------------------------------
struct ReportRow
{
    QString period;         // '2026-03' (месяц) или '2026-03..05 Q1'
    int receipt = 0;
    int issue = 0;
    int refill = 0;
};
/** По одной модели (0 = все модели) за календарный год: строки - месяцы;
 *  quarter 1..4 - только месяцы квартала; month 1..12 - одна строка.
 *  'Приход' учитывает только новые картриджи; возвраты с устройств идут
 *  в отработанные и отдельно видны в журнале/колонке 'Отработано'. */
QList<ReportRow> cartridgeReport(int cartridgeModelId, int year,
                                 int month, int quarter);

} // namespace zipstore

#endif // ZIPSTORE_H
