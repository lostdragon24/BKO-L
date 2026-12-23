#include "documenttemplates.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QMultiHash>
#include <QPair>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>
#include "database/dbquery.h"

namespace DocumentGenerator {

// =====================================================================
// Форматтеры значений и построители HTML (внутренние помощники)
// =====================================================================
namespace {

/**  -  подстановка для пустых значений (по требованию макета). */
const QString kDash = QStringLiteral("\u2014");

/** Экранирование строки для HTML. */
inline QString esc(const QString &value)
{
    const QString v = value.trimmed();
    if (v.isEmpty())
        return v;
    QString out = v;
    out.replace(QLatin1Char('&'), QLatin1String("&amp;"));
    out.replace(QLatin1Char('<'), QLatin1String("&lt;"));
    out.replace(QLatin1Char('>'), QLatin1String("&gt;"));
    out.replace(QLatin1Char('"'), QLatin1String("&quot;"));
    return out;
}

/** Экранирование с сохранением переводов строк (<br>). */
inline QString escMultiline(const QString &value)
{
    return esc(value).replace(QLatin1String("\n"),
                              QLatin1String("<br>"));
}

/** Значение или - (все пустые значения в печатных документах). */
inline QString val(const QString &value)
{
    const QString v = value.trimmed();
    return v.isEmpty() ? QString(kDash) : esc(v);
}

/** Дата ISO -> dd.MM.yyyy (пустая/некорректная ->  - ). */
inline QString fmtDate(const QString &iso)
{
    const QString raw = iso.trimmed();
    if (raw.isEmpty())
        return QString(kDash);
    const QDate d = QDate::fromString(raw.left(10), Qt::ISODate);
    return d.isValid() ? d.toString(QStringLiteral("dd.MM.yyyy"))
                       : esc(raw);
}

/** Число с 2 знаками (цены, стоимости, НДС). */
inline QString fmtNumber(double v)
{
    return QString::number(v, 'f', 2);
}

/** Русская подпись статуса записи/заявки (как в дереве и заявках). */
inline QString statusText(const QString &status)
{
    if (status == QLatin1String("working"))     return QStringLiteral("Работает");
    if (status == QLatin1String("repair"))      return QStringLiteral("В ремонте");
    if (status == QLatin1String("storage"))     return QStringLiteral("На складе");
    if (status == QLatin1String("broken"))      return QStringLiteral("Неисправно");
    if (status == QLatin1String("open"))        return QStringLiteral("Открыта");
    if (status == QLatin1String("in_progress")) return QStringLiteral("В работе");
    if (status == QLatin1String("done"))        return QStringLiteral("Закрыта");
    if (status == QLatin1String("rejected"))    return QStringLiteral("Отклонена");
    return val(status);
}

// ---------------------------------------------------------------------
// Построители блоков
// ---------------------------------------------------------------------

/** Таблица параметр - значение (значения уже экранированы). */
inline QString kvTable(const QList<QPair<QString, QString>> &rows)
{
    QString out = QStringLiteral("<table class=\"kv\">");
    for (const auto &r : rows) {
        out += QStringLiteral(
            "<tr><td class=\"lbl\">%1:</td><td class=\"valv\">%2</td></tr>")
            .arg(esc(r.first), r.second);
    }
    out += QStringLiteral("</table>");
    return out;
}

/** Таблица данных с заливкой-зеброй; пустые данные -> строка нет записей. */
inline QString dataTable(const QStringList &headers,
                         const QList<QStringList> &rows)
{
    QString out = QStringLiteral("<table class=\"data\"><thead><tr>");
    for (const QString &c : headers)
        out += QStringLiteral("<th>%1</th>").arg(esc(c));
    out += QStringLiteral("</tr></thead><tbody>");

    for (int i = 0; i < rows.size(); ++i) {
        const QString bg = (i % 2 == 1)
            ? QStringLiteral("background-color:#f5f7fa;")
            : QStringLiteral("background-color:#ffffff;");
        out += QStringLiteral("<tr style=\"%1\">").arg(bg);
        for (const QString &cell : rows.at(i))
            out += QStringLiteral("<td>%1</td>").arg(cell);
        out += QStringLiteral("</tr>");
    }
    if (rows.isEmpty()) {
        out += QStringLiteral(
            "<tr class=\"norecords\"><td colspan=\"%1\">нет записей</td></tr>")
            .arg(headers.size());
    }
    out += QStringLiteral("</tbody></table>");
    return out;
}

/** Раздел документа: <h2> + тело. */
inline void addSection(QString *out, const QString &title, const QString &body)
{
    *out += QStringLiteral("<h2>%1</h2>%2").arg(esc(title), body);
}

/** Верхний колонтитул документа: организация, дата/оператор, <h1>. */
inline QString docHeader(const QString &title)
{
    return QStringLiteral(
               "<table class=\"hdr\"><tr>"
               "<td class=\"hdr-org\">%1</td>"
               "<td class=\"hdr-date\">Дата печати: %2<br>Оператор: %3</td>"
               "</tr></table>"
               "<h1>%4</h1>")
        .arg(esc(companyTitle()),
             QDateTime::currentDateTime()
                 .toString(QStringLiteral("dd.MM.yyyy hh:mm")),
             esc(DatabaseManager::instance().currentUserLogin()),
             esc(title));
}

/** Полный HTML-документ с общим CSS. */
inline QString wrapHtml(const QString &title, const QString &inner)
{
    return QStringLiteral(
               "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
               "<title>%1</title><style>%2</style></head><body>%3</body></html>")
        .arg(esc(title), stylesheet(), inner);
}

// ---------------------------------------------------------------------
// Карточка техники (комплект данных уровня KOMPY, schema equipment)
// ---------------------------------------------------------------------
struct EqData
{
    QString model, manufacturer, category, legacyTag, typeName;
    QString networkName, alias, serial, inventory, nomenclature;
    QString seal, sealDate, os, antivirus, status;
    QString sysModel, sysManufacturer, socket;
    QString telephone, ip, mac, snmpCommunity;
    QString purpose, condition, barcode, partNumber;
    bool snmpEnabled = false;
    int  offBalance = 0, writtenOff = 0, notWorking = 0;
    double price = 0, bookValue = 0, ndsRate = 0;
    int pageCounter = 0, pagesPrinted = 0;
    QString arrivalDate, purchaseDate, invoiceNumber, invoiceDate, requestRef;
    QString warrantyUntil, warrantyScope, writeOffDate, offBalanceDate;
    QString locationId, parentId;
    QString respName, respPhone, respPosition, respEmail;
    QString molName, molPhone, molEmail;

    /** Отображаемое имя: NET_NAME -> PSEVDONIM -> модель (как в дереве). */
    QString displayName() const
    {
        for (const QString &cand
             : { networkName, alias, model, inventory, serial }) {
            if (!cand.trimmed().isEmpty())
                return cand.trimmed();
        }
        return QString(kDash);
    }

    /** Строка состояния: статус + флаги не на балансе/списано. */
    QString stateText() const
    {
        QStringList parts;
        parts << statusText(status);
        if (notWorking != 0)
            parts << QStringLiteral("не работает");
        if (offBalance != 0) {
            parts << QStringLiteral("не на балансе")
                     + (offBalanceDate.trimmed().isEmpty()
                            ? QString()
                            : QStringLiteral(" с %1").arg(fmtDate(offBalanceDate)));
        }
        if (writtenOff != 0) {
            parts << QStringLiteral("списано")
                     + (writeOffDate.trimmed().isEmpty()
                            ? QString()
                            : QStringLiteral(" от %1").arg(fmtDate(writeOffDate)));
        }
        return parts.join(QStringLiteral(", "));
    }
};

/** Загрузка записи техники и связанных справочников (один prepared-SELECT). */
bool loadEquipment(const QString &equipmentId, EqData *e, QString *errOut)
{
    DbQuery q = dbu::select(
        "SELECT e.model, m.name, e.category, e.legacy_type_tag, et.name, "
        "       e.network_name, e.alias, e.serial_number, e.inventory_number, "
        "       e.nomenclature_number, e.seal_number, e.seal_date, e.os, "
        "       e.antivirus, e.status, e.system_model, e.system_manufacturer, "
        "       e.socket, e.telephone, e.ip_address, e.mac_address, "
        "       e.snmp_community, e.snmp_enabled, e.is_off_balance, "
        "       e.is_written_off, e.is_not_working, e.arrival_date, "
        "       e.purchase_date, e.invoice_number, e.invoice_date, "
        "       e.request_ref, e.price, e.book_value, e.nds_rate, "
        "       e.warranty_until, e.warranty_scope, e.write_off_date, "
        "       e.off_balance_date, e.page_counter, e.pages_printed, "
        "       e.location_id, e.parent_equipment_id, e.purpose, e.`condition`, "
        "       e.barcode, e.part_number, "
        "       rp.name, rp.phone, rp.position, rp.email, "
        "       mp.name, mp.phone, mp.email "
        "FROM equipment e "
        "LEFT JOIN manufacturers m        ON m.id = e.manufacturer_id "
        "LEFT JOIN equipment_types et     ON et.id = e.type_id "
        "LEFT JOIN responsible_persons rp ON rp.id = e.responsible_id "
        "LEFT JOIN responsible_persons mp ON mp.id = e.mat_responsible_id "
        "WHERE e.id = ?", { equipmentId });

    if (!q.next()) {
        if (errOut) {
            *errOut = q.lastError().isValid()
                ? QStringLiteral("Ошибка загрузки данных: %1")
                      .arg(q.lastError().text())
                : QStringLiteral("Запись техники не найдена");
        }
        return false;
    }

    e->model           = q.value(0).toString();
    e->manufacturer    = q.value(1).toString();
    e->category        = q.value(2).toString();
    e->legacyTag       = q.value(3).toString();
    e->typeName        = q.value(4).toString();
    e->networkName     = q.value(5).toString();
    e->alias           = q.value(6).toString();
    e->serial          = q.value(7).toString();
    e->inventory       = q.value(8).toString();
    e->nomenclature    = q.value(9).toString();
    e->seal            = q.value(10).toString();
    e->sealDate        = q.value(11).toString();
    e->os              = q.value(12).toString();
    e->antivirus       = q.value(13).toString();
    e->status          = q.value(14).toString();
    e->sysModel        = q.value(15).toString();
    e->sysManufacturer = q.value(16).toString();
    e->socket          = q.value(17).toString();
    e->telephone       = q.value(18).toString();
    e->ip              = q.value(19).toString();
    e->mac             = q.value(20).toString();
    e->snmpCommunity   = q.value(21).toString();
    e->snmpEnabled     = q.value(22).toInt() != 0;
    e->offBalance      = q.value(23).toInt();
    e->writtenOff      = q.value(24).toInt();
    e->notWorking      = q.value(25).toInt();
    e->arrivalDate     = q.value(26).toString();
    e->purchaseDate    = q.value(27).toString();
    e->invoiceNumber   = q.value(28).toString();
    e->invoiceDate     = q.value(29).toString();
    e->requestRef      = q.value(30).toString();
    e->price           = q.value(31).toDouble();
    e->bookValue       = q.value(32).toDouble();
    e->ndsRate         = q.value(33).toDouble();
    e->warrantyUntil   = q.value(34).toString();
    e->warrantyScope   = q.value(35).toString();
    e->writeOffDate    = q.value(36).toString();
    e->offBalanceDate  = q.value(37).toString();
    e->pageCounter     = q.value(38).toInt();
    e->pagesPrinted    = q.value(39).toInt();
    e->locationId      = q.value(40).toString();
    e->parentId        = q.value(41).toString();
    e->purpose         = q.value(42).toString();
    e->condition       = q.value(43).toString();
    e->barcode         = q.value(44).toString();
    e->partNumber      = q.value(45).toString();
    e->respName        = q.value(46).toString();
    e->respPhone       = q.value(47).toString();
    e->respPosition    = q.value(48).toString();
    e->respEmail       = q.value(49).toString();
    e->molName         = q.value(50).toString();
    e->molPhone        = q.value(51).toString();
    e->molEmail        = q.value(52).toString();
    return true;
}

/** Полный путь локации (здание -> этаж -> кабинет) по locations.parent_id. */
QString locationPath(const QString &locationId)
{
    if (locationId.trimmed().isEmpty())
        return QString();

    // Названия и родители всех узлов над locationId (включая сам узел).
    QHash<QString, QString> nameOf;
    QHash<QString, QString> parentOf;
    DbQuery q = dbu::select(
        "WITH RECURSIVE up(id, parent_id, name) AS ( "
        "  SELECT id, parent_id, name FROM locations WHERE id = ? "
        "  UNION ALL "
        "  SELECT l.id, l.parent_id, l.name FROM locations l "
        "   JOIN up u ON u.parent_id = l.id ) "
        "SELECT id, parent_id, name FROM up", { locationId });
    while (q.next()) {
        nameOf.insert(q.value(0).toString(), q.value(2).toString());
        parentOf.insert(q.value(0).toString(), q.value(1).toString());
    }

    // Сборка корень -> лист.
    QStringList chain;
    QString cur = locationId;
    QSet<QString> visited;
    while (!cur.isEmpty() && !visited.contains(cur)
           && nameOf.contains(cur)) {
        visited.insert(cur);
        if (!nameOf.value(cur).trimmed().isEmpty())
            chain.prepend(nameOf.value(cur).trimmed());
        cur = parentOf.value(cur, QString());
    }
    return chain.join(QStringLiteral(" / "));
}

/** Имя родительской записи (для Подключение паспорта периферии). */
QString parentDisplayName(const QString &parentId)
{
    if (parentId.trimmed().isEmpty())
        return QString();
    DbQuery q = dbu::select(
        "SELECT COALESCE(NULLIF(TRIM(network_name),''), "
        "       NULLIF(TRIM(alias),''), model, 'Без имени') "
        "FROM equipment WHERE id = ?", { parentId });
    return q.next() ? q.value(0).toString() : QStringLiteral("Без имени");
}

/** Русская подпись типа техники по legacy-тегу TipTehn
 *  (frmReports: CASE TipTehn, прочее -> 'Компьютер'). */
QString legacyTypeTitle(const QString &tag)
{
    const QString t = tag.trimmed().toUpper();
    if (t == QLatin1String("PC"))      return QStringLiteral("Компьютер");
    if (t == QLatin1String("MFU"))     return QStringLiteral("МФУ");
    if (t == QLatin1String("PRINTER")) return QStringLiteral("Принтер");
    if (t == QLatin1String("KOPIR"))   return QStringLiteral("Копир");
    if (t == QLatin1String("FAX"))     return QStringLiteral("Факс");
    if (t == QLatin1String("MONITOR")) return QStringLiteral("Монитор");
    if (t == QLatin1String("SCANER"))  return QStringLiteral("Сканер");
    if (t == QLatin1String("NET"))     return QStringLiteral("Сетевое оборудование");
    if (t == QLatin1String("IBP"))     return QStringLiteral("Бесперебойники");
    if (t == QLatin1String("KEYB"))    return QStringLiteral("Клавиатура");
    if (t == QLatin1String("MOUSE"))   return QStringLiteral("Мышь");
    if (t == QLatin1String("SOUND"))   return QStringLiteral("Акустические Системы");
    if (t == QLatin1String("USB"))     return QStringLiteral("USB Устройства");
    if (t == QLatin1String("PHONE"))   return QStringLiteral("Телефон");
    if (t == QLatin1String("PHOTO"))   return QStringLiteral("Фотоаппарат");
    if (t == QLatin1String("FS"))      return QStringLiteral("Сетевой фильтр");
    return QStringLiteral("Компьютер");   // ZIP и прочее (fallback frmReports)
}

/** Строка графика ППР (собирается до сортировки по месту/типу). */
struct PprScheduleRow
{
    QString type;    // русская подпись TipTehn
    QString name;    // NET_NAME / псевдоним / модель
    QString place;   // полный путь локации здание / этаж / кабинет
    QString to;      // TIP_TO (ТО1..ТО6)
    QString kvartal; // KVARTAL_TO (I..IV)
    QDate   planDate; // конкретная дата ТО (этап 21, доработка п.3)
};

} // namespace

// =====================================================================
// Публичный API: стили
// =====================================================================

QString companyTitle()
{
    DatabaseManager &db = DatabaseManager::instance();
    QString org = db.configValue(QStringLiteral("company_name"));
    if (org.trimmed().isEmpty())
        org = db.configValue(QStringLiteral("org")); // CONFIGURE legacy
    return org.trimmed().isEmpty() ? QStringLiteral("Организация")
                                   : org.trimmed();
}

QString stylesheet()
{
    return QStringLiteral(
        "body { font-family: 'DejaVu Sans', Arial, sans-serif; font-size: 10pt; }"
        "h1 { font-size: 15pt; text-align: center; margin: 4pt 0 8pt 0; }"
        "h2 { font-size: 11pt; margin: 9pt 0 3pt 0;"
        "     border-bottom: 1pt solid #456; }"
        "h3 { font-size: 10pt; margin: 6pt 0 2pt 0; }"
        "p  { margin: 2pt 0; }"
        "table { border-collapse: collapse; width: 100%;"
        "        font-size: 9pt; margin-bottom: 2pt; }"
        "table.data th { background-color: #dfe6ef;"
        "       border: 0.6pt solid #8aa; padding: 2pt 4pt; text-align: left; }"
        "table.data td { border: 0.6pt solid #b9c2cf; padding: 2pt 4pt;"
        "       vertical-align: top; }"
        "table.kv td { border: 0.6pt solid #b9c2cf; padding: 2pt 4pt;"
        "       vertical-align: top; }"
        "table.kv td.lbl { width: 32%; font-weight: bold;"
        "       background-color: #eef1f5; }"
        ".norecords { text-align: center; font-style: italic; color: #778; }"
        "table.hdr { margin-bottom: 2pt; }"
        "table.hdr td { border: none; padding: 0; font-size: 9pt; }"
        "table.hdr td.hdr-org { font-size: 12pt; font-weight: bold; }"
        "table.hdr td.hdr-date { text-align: right; width: 40%; }");
}

// =====================================================================
// Сборка разделов документов (продолжение внутренних помощников)
// =====================================================================
namespace {

/** Подпись типа записи: TipTehn (legacy) -> тип справочника -> категория. */
inline QString typeTitleText(const EqData &e)
{
    const QString tag = e.legacyTag.trimmed();
    const QString tn  = e.typeName.trimmed();
    if (!tag.isEmpty())
        return val(tag) + (!tn.isEmpty() && tn != tag
                               ? QStringLiteral(" (%1)").arg(esc(tn))
                               : QString());
    if (!tn.isEmpty())
        return val(tn);
    return val(e.category);
}

/** Раздел Общие данные (+ тип подключения для периферии). */
QString commonSection(const EqData &e, bool pc)
{
    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Модель"), val(e.model));
    rows << qMakePair(QStringLiteral("Производитель"), val(e.manufacturer));
    rows << qMakePair(QStringLiteral("Тип оборудования (TipTehn)"),
                      typeTitleText(e));
    rows << qMakePair(QStringLiteral("Сетевое имя / псевдоним"),
                       val(e.networkName)
                           + (e.alias.trimmed().isEmpty()
                                  ? QString()
                                  : QStringLiteral(" (псевд. %1)")
                                        .arg(val(e.alias))));
    rows << qMakePair(QStringLiteral("Серийный №"), val(e.serial));
    rows << qMakePair(QStringLiteral("Инвентарный №"), val(e.inventory));
    rows << qMakePair(QStringLiteral("Номенклатурный №"), val(e.nomenclature));
    rows << qMakePair(QStringLiteral("№ пломбы / дата"),
                      val(e.seal)
                          + (e.sealDate.trimmed().isEmpty()
                                 ? QString()
                                 : QStringLiteral(" / ") + fmtDate(e.sealDate)));
    if (!pc) {
        // Тип подключения (спец: PASSWORD_* - родитель PCL или самостоятельно).
        rows << qMakePair(
            QStringLiteral("Подключение"),
            e.parentId.trimmed().isEmpty()
                ? QStringLiteral("самостоятельная запись")
                : QStringLiteral("подключена к %1")
                      .arg(val(parentDisplayName(e.parentId))));
    }
    if (!e.sysModel.trimmed().isEmpty() || !e.sysManufacturer.trimmed().isEmpty()
        || !e.socket.trimmed().isEmpty()) {
        rows << qMakePair(QStringLiteral("Системный блок"),
                          val(e.sysModel) + QStringLiteral(" / ")
                              + val(e.sysManufacturer));
        if (!e.socket.trimmed().isEmpty())
            rows << qMakePair(QStringLiteral("Сокет"), val(e.socket));
    }
    rows << qMakePair(QStringLiteral("ОС"), val(e.os));
    rows << qMakePair(QStringLiteral("Антивирус"), val(e.antivirus));
    rows << qMakePair(QStringLiteral("Состояние"), e.stateText());
    return kvTable(rows);
}

/** Раздел Расположение и ответственные. */
QString placeSection(const EqData &e)
{
    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Место (филиал/отдел/кабинет)"),
                      val(locationPath(e.locationId)));
    rows << qMakePair(
        QStringLiteral("Ответственный"),
        val(e.respName)
            + (e.respPhone.trimmed().isEmpty()
                   ? QString() : QStringLiteral(", тел. ") + val(e.respPhone))
            + (e.respPosition.trimmed().isEmpty()
                   ? QString()
                   : QStringLiteral(" (") + val(e.respPosition)
                         + QStringLiteral(")")));
    rows << qMakePair(
        QStringLiteral("МОЛ"),
        val(e.molName)
            + (e.molPhone.trimmed().isEmpty()
                   ? QString() : QStringLiteral(", тел. ") + val(e.molPhone)));
    rows << qMakePair(QStringLiteral("Телефон"), val(e.telephone));
    return kvTable(rows);
}

/** Раздел Сеть: IP/MAC записи + таблица network_interfaces. */
QString networkSection(const QString &equipmentId, const EqData &e)
{
    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("IP-адрес"), val(e.ip));
    rows << qMakePair(QStringLiteral("MAC-адрес"), val(e.mac));
    if (!e.snmpCommunity.trimmed().isEmpty() || e.snmpEnabled) {
        rows << qMakePair(
            QStringLiteral("SNMP"),
            val(e.snmpCommunity)
                + QStringLiteral(" (%1)")
                      .arg(e.snmpEnabled ? QStringLiteral("опрашивается")
                                         : QStringLiteral("отключено")));
    }

    QList<QStringList> itab;
    DbQuery q = dbu::select(
        "SELECT COALESCE(NULLIF(TRIM(name),''), 'интерфейс'), ip_address, "
        "       mac_address, subnet_mask, gateway, is_dhcp "
        "FROM network_interfaces WHERE equipment_id = ? ORDER BY name",
        { equipmentId });
    while (q.next()) {
        itab.append({
            val(q.value(0).toString()),
            val(q.value(1).toString()),
            val(q.value(2).toString()),
            val(q.value(3).toString()),
            val(q.value(4).toString()),
            q.value(5).toInt() != 0 ? QStringLiteral("да") : QStringLiteral("нет")
        });
    }

    QString out;
    out += kvTable(rows);
    out += QStringLiteral("<p class=\"cap\">Сетевые интерфейсы:</p>")
        + dataTable(
               { QStringLiteral("Интерфейс"), QStringLiteral("IP"),
                 QStringLiteral("MAC"), QStringLiteral("Маска"),
                 QStringLiteral("Шлюз"), QStringLiteral("DHCP") },
               itab);
    return out;
}

/** Раздел Аппаратная конфигурация (equipment_components по секциям). */
QString componentsSection(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT c.component_type, c.model, mn.name, c.serial_number, "
        "       c.spec1, c.spec2, c.spec3, c.spec4, c.num1 "
        "FROM equipment_components c "
        "LEFT JOIN manufacturers mn ON mn.id = c.manufacturer_id "
        "WHERE c.equipment_id = ? "
        "  AND COALESCE(c.status, 'installed') <> 'removed' "
        "  AND NOT (COALESCE(c.model,'') = '' AND "
        "           COALESCE(c.manufacturer_id,'') = '' AND "
        "           COALESCE(c.serial_number,'') = '' AND "
        "           COALESCE(c.spec1,'') = '' AND COALESCE(c.num1,0) = 0) "
        "ORDER BY c.component_type, c.position", { equipmentId });

    // Группировка по типам; порядок - как в карточке legacy.
    static const QStringList kOrder = {
        "cpu", "motherboard", "ram", "storage", "gpu", "optical", "sound",
        "network", "psu", "case", "monitor", "keyboard", "mouse",
        "printer", "scanner", "ups", "other"
    };
    static const QHash<QString, QString> kTitles = {
        { "cpu",        QStringLiteral("Процессор") },
        { "motherboard", QStringLiteral("Материнская плата") },
        { "ram",        QStringLiteral("Оперативная память") },
        { "storage",    QStringLiteral("Накопители (HDD/SSD)") },
        { "gpu",        QStringLiteral("Видеокарта") },
        { "optical",    QStringLiteral("Приводы CD/DVD") },
        { "sound",      QStringLiteral("Звуковые устройства") },
        { "network",    QStringLiteral("Сетевые карты") },
        { "psu",        QStringLiteral("Блок питания") },
        { "case",       QStringLiteral("Корпус") },
        { "monitor",    QStringLiteral("Мониторы") },
        { "keyboard",   QStringLiteral("Клавиатуры") },
        { "mouse",      QStringLiteral("Мыши") },
        { "printer",    QStringLiteral("Принтеры") },
        { "scanner",    QStringLiteral("Сканеры") },
        { "ups",        QStringLiteral("ИБП (источники бесперебойного питания)") },
        { "other",      QStringLiteral("Прочее") }
    };

    QStringList typesOrder;                           // типы по входу
    QHash<QString, QList<QStringList>> rowsOfType;    // тип -> строки
    while (q.next()) {
        QString type = q.value(0).toString().trimmed().toLower();
        if (type.isEmpty())
            type = QStringLiteral("other");
        if (!rowsOfType.contains(type))
            typesOrder << type;

        QString specs;
        for (int idx = 4; idx <= 7; ++idx) {
            const QString s = q.value(idx).toString().trimmed();
            if (s.isEmpty())
                continue;
            if (!specs.isEmpty())
                specs += QStringLiteral(", ");
            specs += esc(s);
        }
        const QVariant num = q.value(8);
        if (num.isValid() && !num.isNull() && num.toDouble() > 0.0) {
            if (!specs.isEmpty())
                specs += QStringLiteral(", ");
            const double n = num.toDouble();
            specs += QStringLiteral("объём/кол-во: ")
                   + QString::number(n, 'f',
                                     n == int(n) ? 0 : 2);
        }

        rowsOfType[type].append({ val(q.value(1).toString()),   // модель
                                  val(q.value(2).toString()),   // производитель
                                  val(q.value(3).toString()),   // серийный №
                                  specs });                     // характеристики
    }

    if (typesOrder.isEmpty())
        return QStringLiteral("<p class=\"norecords\">"
                              "Строк комплектующих нет</p>");

    // Сортировка групп: известные типы по порядку карточки, прочие - в конец.
    QList<QPair<int, QString>> ordered; // (ключ сортировки, тип)
    for (const QString &t : typesOrder) {
        const int idx = kOrder.indexOf(t);
        ordered << qMakePair(idx >= 0 ? idx : 1000 + ordered.count(), t);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const QPair<int, QString> &a, const QPair<int, QString> &b) {
                  return a.first < b.first;
              });

    QString out;
    for (const auto &g : ordered) {
        const QString title = kTitles.value(g.second, g.second);
        out += QStringLiteral("<h3>%1</h3>").arg(esc(title));
        out += dataTable(
            { QStringLiteral("Модель"), QStringLiteral("Производитель"),
              QStringLiteral("Серийный №"), QStringLiteral("Характеристики") },
            rowsOfType.value(g.second));
    }
    return out;
}

/** Русские названия типов комплектующих для колонки Что охвачено. */
QString componentTitleForGuarantee(const QString &type)
{
    static const QHash<QString, QString> kTitles = {
        { "cpu",        QStringLiteral("Процессор") },
        { "motherboard", QStringLiteral("Материнская плата") },
        { "ram",        QStringLiteral("Оперативная память") },
        { "storage",    QStringLiteral("Накопитель") },
        { "gpu",        QStringLiteral("Видеокарта") },
        { "optical",    QStringLiteral("Привод CD/DVD") },
        { "sound",      QStringLiteral("Звуковое устройство") },
        { "network",    QStringLiteral("Сетевой адаптер") },
        { "psu",        QStringLiteral("Блок питания") },
        { "case",       QStringLiteral("Корпус") },
        { "monitor",    QStringLiteral("Монитор") },
        { "keyboard",   QStringLiteral("Клавиатура") },
        { "mouse",      QStringLiteral("Мышь") },
        { "printer",    QStringLiteral("Принтер") },
        { "scanner",    QStringLiteral("Сканер") },
        { "ups",        QStringLiteral("ИБП") },
        { "other",      QStringLiteral("Комплектующее") }
    };
    return kTitles.value(type.toLower(), type);
}

/** Раздел Гарантия (Garantia_Sis + guarantees). */
QString guaranteeSection(const QString &equipmentId, const EqData &e)
{
    QList<QPair<QString, QString>> rows;
    const QString scope = e.warrantyScope.trimmed();
    rows << qMakePair(
        QStringLiteral("Гарантия распространяется"),
        scope == QLatin1String("components")
            ? QStringLiteral("комплектующие")
            : scope.isEmpty() ? QString(kDash)
                              : QStringLiteral("системный блок"));
    rows << qMakePair(QStringLiteral("Гарантия до"), fmtDate(e.warrantyUntil));

    QList<QStringList> gtab;
    DbQuery q = dbu::select(
        "SELECT g.start_date, g.end_date, s.name, g.component_type, g.notes, "
        "       g.component_id, c.component_type, c.model, COALESCE(c.serial_number, '') "
        "FROM guarantees g "
        "LEFT JOIN suppliers s ON s.id = g.supplier_id "
        "LEFT JOIN equipment_components c ON c.id = g.component_id "
        "WHERE g.equipment_id = ? ORDER BY g.end_date", { equipmentId });
    while (q.next()) {
        // Маркировка охвата: компонентные гарантии (component_id) отмечаются
        // отдельно от общей записи об оборудовании.
        QString covered;
        const QString componentId = q.value(5).toString();
        if (!componentId.isEmpty()) {
            const QString ctype = componentTitleForGuarantee(q.value(6).toString());
            const QString model = q.value(7).toString();
            const QString sn = q.value(8).toString();
            covered = QStringLiteral("компонент: ") + ctype;
            if (!model.isEmpty())
                covered += QStringLiteral(" ") + model;
            if (!sn.isEmpty())
                covered += QStringLiteral(" [") + sn + QStringLiteral("]");
        } else {
            // Legacy: маркировка по типу (frmGarCPL) или общий охват.
            const QString legacyType = q.value(3).toString().trimmed();
            covered = legacyType.isEmpty()
                          ? QStringLiteral("Всё оборудование")
                          : QString(legacyType);
        }
        gtab.append({ fmtDate(q.value(0).toString()),
                      fmtDate(q.value(1).toString()),
                      val(q.value(2).toString()),
                      val(covered),
                      val(q.value(4).toString()) });
    }

    QString out = kvTable(rows);
    out += QStringLiteral("<p class=\"cap\">Гарантии (записи):</p>")
        + dataTable(
               { QStringLiteral("Начало"), QStringLiteral("Окончание"),
                 QStringLiteral("Поставщик"), QStringLiteral("Что охвачено"),
                 QStringLiteral("Примечание") },
               gtab);
    return out;
}

/** Раздел Приобретение (SFAktNo/dataSF/Zaiavk/CenaRub/...). */
QString acquisitionSection(const EqData &e)
{
    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Дата приобретения"),
                      fmtDate(e.purchaseDate));
    rows << qMakePair(QStringLiteral("Дата прихода (ввода)"),
                      fmtDate(e.arrivalDate));
    rows << qMakePair(QStringLiteral("№ счёт-фактуры / накладной"),
                      val(e.invoiceNumber));
    rows << qMakePair(QStringLiteral("Дата счёт-фактуры"),
                      fmtDate(e.invoiceDate));
    rows << qMakePair(QStringLiteral("Заявка"), val(e.requestRef));
    rows << qMakePair(QStringLiteral("Цена, руб."),
                      e.price > 0.0 ? fmtNumber(e.price) : QString(kDash));
    rows << qMakePair(QStringLiteral("Балансовая стоимость, руб."),
                      e.bookValue > 0.0 ? fmtNumber(e.bookValue)
                                        : QString(kDash));
    rows << qMakePair(QStringLiteral("НДС"),
                      e.ndsRate > 0.0 ? fmtNumber(e.ndsRate) + QStringLiteral("%")
                                      : QStringLiteral("без НДС"));
    return kvTable(rows);
}

/** Таблица установленного ПО (зарегистрированного - как LOAD_SOFT). */
QString softwareTable(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT si.software_name, COALESCE(sc.version, ''), "
        "       si.license_type, si.license_key, si.is_license, "
        "       CASE WHEN COALESCE(si.license_end,'') <> '' "
        "            THEN si.license_end ELSE si.expire_date END "
        "FROM software_installations si "
        "LEFT JOIN software_catalog sc ON sc.id = si.software_id "
        "WHERE si.equipment_id = ? "
        "  AND COALESCE(si.uninstall_date,'') = '' "
        "  AND COALESCE(si.status,'installed') NOT IN ('removed','uninstalled') "
        "  AND COALESCE(si.software_name,'') NOT LIKE '%update%'"
        "  AND COALESCE(si.software_name,'') NOT LIKE 'Обновление%'"
        "  AND COALESCE(si.software_name,'') NOT LIKE 'Исправление%'"
        "ORDER BY si.software_name", { equipmentId });

    QList<QStringList> rows;
    while (q.next()) {
        const QString licType  = q.value(2).toString().trimmed();
        const bool   paid      = q.value(4).toInt() != 0;
        rows.append({
            val(q.value(0).toString()),                       // Название
            val(q.value(1).toString()),                       // Версия
            val(licType.isEmpty()
                    ? (paid ? QStringLiteral("лицензионная")
                            : QStringLiteral("свободная"))
                    : licType),                               // Лицензия
            val(q.value(3).toString()),                       // Ключ
            fmtDate(q.value(5).toString())                    // Действует до
        });
    }
    return dataTable(
        { QStringLiteral("Наименование"), QStringLiteral("Версия"),
          QStringLiteral("Лицензия"), QStringLiteral("Ключ"),
          QStringLiteral("Действует до") },
        rows);
}

/** Раздел Пользователи (USER_COMP / equipment_users). */
QString usersSection(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT name, login, position, department, phone, email, pdc "
        "FROM equipment_users "
        "WHERE equipment_id = ? AND COALESCE(is_active,1) <> 0 "
        "ORDER BY name", { equipmentId });
    QList<QStringList> rows;
    while (q.next()) {
        rows.append({
            val(q.value(0).toString()),
            val(q.value(1).toString()),
            val(q.value(2).toString()),
            val(q.value(3).toString()),
            val(q.value(4).toString()),
            val(q.value(5).toString()),
            q.value(6).toInt() != 0 ? QStringLiteral("да")
                                    : QStringLiteral("нет")
        });
    }
    return dataTable(
        { QStringLiteral("ФИО"), QStringLiteral("Логин"),
          QStringLiteral("Должность"), QStringLiteral("Отдел"),
          QStringLiteral("Телефон"), QStringLiteral("E-mail"),
          QStringLiteral("Доменный") },
        rows);
}

/** Открытые заявки/ремонты записи (Remont, zakryt=0). */
QString openRepairsSection(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT r.number, r.request_date, r.description, r.status, r.master, "
        "       r.cost "
        "FROM repairs r "
        "WHERE r.equipment_id = ? "
        "  AND COALESCE(r.is_closed,0) = 0 "
        "  AND r.status IN ('open','in_progress') "
        "ORDER BY DATE(r.request_date)", { equipmentId });
    QList<QStringList> rows;
    while (q.next()) {
        rows.append({
            val(q.value(0).toString()),
            fmtDate(q.value(1).toString()),
            escMultiline(q.value(2).toString()),
            statusText(q.value(3).toString()),
            val(q.value(4).toString()),
            fmtNumber(q.value(5).toDouble())
        });
    }
    return dataTable(
        { QStringLiteral("№"), QStringLiteral("Дата"),
          QStringLiteral("Описание"), QStringLiteral("Статус"),
          QStringLiteral("Мастер"), QStringLiteral("Стоимость") },
        rows);
}

/** Подключённая периферия записи-родителя (дети по PCL). */
QString childrenSection(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT e.legacy_type_tag, "
        "       COALESCE(NULLIF(TRIM(e.network_name),''), "
        "                NULLIF(TRIM(e.alias),''), e.model, '') AS nm, "
        "       e.model, e.serial_number, e.inventory_number "
        "FROM equipment e WHERE e.parent_equipment_id = ? "
        "ORDER BY nm", { equipmentId });
    QList<QStringList> rows;
    while (q.next()) {
        rows.append({
            val(q.value(0).toString()),
            val(q.value(1).toString()),
            val(q.value(2).toString()),
            val(q.value(3).toString()),
            val(q.value(4).toString())
        });
    }
    return dataTable(
        { QStringLiteral("Тип"), QStringLiteral("Наименование"),
          QStringLiteral("Модель"), QStringLiteral("Серийный №"),
          QStringLiteral("Инвентарный №") },
        rows);
}

/** Заметки записи - последние 10 (Zametki, D_T DESC). */
QString notesSection(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT date, author, text FROM notes WHERE equipment_id = ? "
        "ORDER BY date DESC, created_at DESC LIMIT 10", { equipmentId });
    QList<QStringList> rows;
    while (q.next()) {
        rows.append({ fmtDate(q.value(0).toString()),
                      val(q.value(1).toString()),
                      escMultiline(q.value(2).toString()) });
    }
    return dataTable({ QStringLiteral("Дата"), QStringLiteral("Автор"),
                       QStringLiteral("Текст") },
                     rows);
}

/** Картриджи, установленные в устройство (этап 21 п.7: источник -
 *  расход нового склада zi_cartridge_ledger; легаси-таблица cartridges
 *  удалена миграцией 17). Показываем только фактически установленные:
 *  выдачи минус возвраты, а не всю историю замен. */
QString cartridgesSection(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT m.name, m.color, "
        "       (SELECT i2.d_date FROM zi_cartridge_ledger i2 "
        "        WHERE i2.operation = 'issue' AND i2.equipment_id = ? "
        "          AND i2.cartridge_model_id = iss.cartridge_model_id "
        "        ORDER BY i2.d_date DESC, i2.id DESC LIMIT 1), "
        "       SUM(iss.qty) - ("
        "         SELECT COALESCE(SUM(r.qty), 0) "
        "         FROM zi_cartridge_ledger r "
        "         WHERE r.operation = 'receipt' AND r.equipment_id = ? "
        "           AND r.cartridge_model_id = iss.cartridge_model_id), "
        "       (SELECT i3.comments FROM zi_cartridge_ledger i3 "
        "        WHERE i3.operation = 'issue' AND i3.equipment_id = ? "
        "          AND i3.cartridge_model_id = iss.cartridge_model_id "
        "        ORDER BY i3.d_date DESC, i3.id DESC LIMIT 1) "
        "FROM zi_cartridge_ledger iss "
        "JOIN zi_cartridge_models m ON m.id = iss.cartridge_model_id "
        "WHERE iss.operation = 'issue' AND iss.equipment_id = ? "
        "GROUP BY iss.cartridge_model_id, m.name, m.color "
        "HAVING SUM(iss.qty) - ("
        "         SELECT COALESCE(SUM(r.qty), 0) "
        "         FROM zi_cartridge_ledger r "
        "         WHERE r.operation = 'receipt' AND r.equipment_id = ? "
        "           AND r.cartridge_model_id = iss.cartridge_model_id) > 0 "
        "ORDER BY m.name",
        { equipmentId, equipmentId, equipmentId, equipmentId, equipmentId });
    QList<QStringList> rows;
    while (q.next()) {
        rows.append({
            val(q.value(0).toString()),
            val(q.value(1).toString()),
            fmtDate(q.value(2).toString()),
            q.value(3).toInt() > 0
                ? QString::number(q.value(3).toInt())
                : QString(kDash),
            val(q.value(4).toString())
        });
    }
    return dataTable(
        { QStringLiteral("Модель картриджа"), QStringLiteral("Цвет"),
          QStringLiteral("Дата установки"), QStringLiteral("Кол-во"),
          QStringLiteral("Примечание") },
        rows);
}

/** Счётчики страниц (для печатающих/копиров). */
QString countersSection(const EqData &e)
{
    if (e.pageCounter <= 0 && e.pagesPrinted <= 0)
        return QString();
    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Счётчик устройства"),
                      QString::number(e.pageCounter));
    rows << qMakePair(QStringLiteral("Отпечатано страниц"),
                      QString::number(e.pagesPrinted));
    return kvTable(rows);
}

/** Заголовок паспорта по типу записи (PASSWORD_MFU/NET/OTH). */
QString peripheralTitle(const EqData &e)
{
    const QString tag   = e.legacyTag.trimmed().toUpper();
    const QString cat   = e.category.trimmed().toLower();
    const bool printing = tag.contains(QLatin1String("PRIN"))
                       || tag.contains(QLatin1String("MFU"))
                       || tag.contains(QLatin1String("KOPIR"))
                       || cat == QLatin1String("printer");
    if (printing)
        return QStringLiteral("Паспорт печатающего устройства (принтер/МФУ)");
    if (tag == QLatin1String("NET") || cat == QLatin1String("network"))
        return QStringLiteral("Паспорт сетевого оборудования");
    return QStringLiteral("Паспорт оборудования");
}

/** Финальная сборка паспорта (общая для ПК и периферии). */
QString assemblePassport(const EqData &e, const QString &equipmentId, bool pc)
{
    const QString title = pc ? QStringLiteral("Паспорт компьютера")
                             : peripheralTitle(e);
    QString inner = docHeader(title);

    addSection(&inner, QStringLiteral("Общие данные"),
               commonSection(e, pc));
    addSection(&inner, QStringLiteral("Расположение и ответственные"),
               placeSection(e));

    if (pc)
        addSection(&inner, QStringLiteral("Аппаратная конфигурация"),
                   componentsSection(equipmentId));

    // Сеть: для ПК - всегда; для оргтехники - при наличии данных.
    const bool hasNetData = !e.ip.trimmed().isEmpty()
                         || !e.mac.trimmed().isEmpty()
                         || !e.snmpCommunity.trimmed().isEmpty()
                         || e.snmpEnabled;
    if (pc || hasNetData)
        addSection(&inner, QStringLiteral("Сеть"),
                   networkSection(equipmentId, e));

    if (!pc) {
        const QString cart = cartridgesSection(equipmentId);
        if (!cart.isEmpty())
            addSection(&inner, QStringLiteral("Картриджи"), cart);
        const QString counters = countersSection(e);
        if (!counters.isEmpty())
            addSection(&inner, QStringLiteral("Счётчики"), counters);
    }

    addSection(&inner, QStringLiteral("Приобретение"), acquisitionSection(e));
    addSection(&inner, QStringLiteral("Гарантия"),
               guaranteeSection(equipmentId, e));

    addSection(&inner,
               pc ? QStringLiteral("Установленное ПО") : QStringLiteral("ПО"),
               softwareTable(equipmentId));

    if (pc) {
        addSection(&inner, QStringLiteral("Пользователи"),
                   usersSection(equipmentId));
        addSection(&inner, QStringLiteral("Подключённая периферия"),
                   childrenSection(equipmentId));
    }

    addSection(&inner, QStringLiteral("Открытые заявки (ремонты)"),
               openRepairsSection(equipmentId));
    addSection(&inner, QStringLiteral("Заметки"),
               notesSection(equipmentId));

    return wrapHtml(title, inner);
}

// ---------------------------------------------------------------------
// Документы ремонта (аналог SRASP / SRASP2, spec §8.4/§8.9/§25)
// ---------------------------------------------------------------------

/** Заглушка пустой секции (по макету задачи). */
inline QString noData() { return QStringLiteral("<p>нет данных</p>"); }

/** Строка подписи ___________ (подпись). */
inline QString signLine()
{
    return QStringLiteral("___________________&nbsp;(подпись)");
}

/** Данные заявки + карточка техники для печатных документов ремонта. */
struct RepData
{
    QString id, number, prefix, level;
    QString requestDate, deadline, closeDate;
    QString description, reason, answer, critRem;
    QString master, user, phone, source, vip;
    QString status;
    double cost = 0;
    QString notes;                 // комплектность
    QString compName, placeText;   // место по legacy-полям заявки
    bool closed = false;

    // техника
    QString eqId, eqDisplay, eqTypeName, eqSerial, eqInventory, eqMesto;

    QString numberText() const
    {
        const QString pref = prefix.trimmed();
        return number.trimmed().isEmpty()
            ? QString(kDash)
            : val((pref.isEmpty() ? QString() : pref) + number.trimmed());
    }
};

/** location_id записи техники (для Место заявки без place_text). */
QString locationIdForEquip(const QString &equipmentId)
{
    DbQuery q = dbu::select("SELECT location_id FROM equipment WHERE id = ?",
                              { equipmentId });
    return q.next() ? q.value(0).toString() : QString();
}

/** Загрузка заявки и связанной техники (по схеме repairs/equipment). */
bool loadRepair(const QString &repairId, RepData *r, QString *errOut)
{
    DbQuery q = dbu::select(
        "SELECT r.id, r.number, r.prefix, r.level, r.request_date, "
        "       r.deadline, r.close_date, r.description, r.reason, "
        "       r.answer, r.crit_rem, r.master, r.user_name, r.phone, "
        "       r.source, r.vip, r.status, r.cost, r.is_closed, r.notes, "
        "       r.comp_name, r.place_text, "
        "       e.id, e.network_name, e.alias, e.model, "
        "       e.inventory_number, e.serial_number, et.name, "
        "       e.legacy_type_tag "
        "FROM repairs r "
        "LEFT JOIN equipment e        ON e.id = r.equipment_id "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE r.id = ?", { repairId });

    if (!q.next()) {
        if (errOut) {
            *errOut = q.lastError().isValid()
                ? QStringLiteral("Ошибка загрузки заявки: %1")
                      .arg(q.lastError().text())
                : QStringLiteral("Заявка не найдена");
        }
        return false;
    }

    auto s = [&q](int i) { return q.value(i).toString().trimmed(); };
    r->id = s(0);
    r->number = s(1);
    r->prefix = s(2);
    r->level = s(3);
    r->requestDate = s(4);
    r->deadline = s(5);
    r->closeDate = s(6);
    r->description = q.value(7).toString();
    r->reason = q.value(8).toString();
    r->answer = q.value(9).toString();
    r->critRem = s(10);
    r->master = s(11);
    r->user = s(12);
    r->phone = s(13);
    r->source = s(14);
    r->vip = s(15);
    r->status = s(16);
    r->cost = q.value(17).toDouble();
    r->closed = q.value(18).toInt() != 0
                || r->status == QLatin1String("done")
                || r->status == QLatin1String("rejected");
    r->notes = q.value(19).toString();
    r->compName = s(20);
    r->placeText = s(21);
    r->eqId = s(22);

    const QString netName = s(23), alias = s(24), model = s(25);
    r->eqInventory = s(26);
    r->eqSerial = s(27);
    r->eqTypeName = s(28);

    // Тип: TipTehn (legacy) -> тип справочника -> прочее.
    QString type = r->eqTypeName;
    const QString tag = s(29);
    if (!tag.isEmpty())
        type = tag == type ? type : tag + QLatin1Char(' ') + type;
    r->eqTypeName = type;

    // Отображаемое имя: NET_NAME -> PSEVDONIM -> модель -> инв. № (как в дереве).
    for (const QString &cand : { netName, alias, model, r->eqInventory }) {
        if (!cand.isEmpty()) {
            r->eqDisplay = cand.trimmed();
            break;
        }
    }

    // Место: legacy-поля заявки -> расположение техники.
    QString mesto;
    for (const QString &cand : { r->placeText, r->compName }) {
        if (!cand.isEmpty()) {
            mesto = val(cand);
            break;
        }
    }
    if (mesto.isEmpty() && !r->eqId.isEmpty())
        mesto = val(locationPath(locationIdForEquip(r->eqId)));
    r->eqMesto = mesto;
    return true;
}

/** Стороны документа: исполнитель (сервис-центр/мастер) и сдатчик. */
QString partiesRows(const RepData &r)
{
    // Исполнитель: сервис-центр (организация) + мастер заявки.
    QStringList executor;
    executor << companyTitle();
    if (!r.master.isEmpty())
        executor << QStringLiteral("Мастер: ") + val(r.master);
    if (!r.phone.isEmpty())
        executor << QStringLiteral("Контактный тел.: ") + val(r.phone);

    // Сдатчик: пользователь у техники (equipment_users) -> user_name
    // заявки -> ответственный за технику (responsible_persons).
    QStringList giver;
    if (!r.eqId.isEmpty()) {
        DbQuery q = dbu::select(
            "SELECT COALESCE(NULLIF(TRIM(name),''), login) "
            "FROM equipment_users "
            "WHERE equipment_id = ? AND COALESCE(is_active,1) = 1 "
            "ORDER BY id LIMIT 1", { r.eqId });
        if (q.next() && !q.value(0).toString().trimmed().isEmpty())
            giver << QStringLiteral("Пользователь: ")
                         + val(q.value(0).toString());
    }
    if (giver.isEmpty() && !r.user.isEmpty())
        giver << QStringLiteral("Сдал: ") + val(r.user);
    if (giver.isEmpty() && !r.eqId.isEmpty()) {
        DbQuery q = dbu::select(
            "SELECT name, phone FROM responsible_persons WHERE id = "
            "(SELECT responsible_id FROM equipment WHERE id = ?)",
            { r.eqId });
        if (q.next() && !q.value(0).toString().trimmed().isEmpty())
            giver << QStringLiteral("Ответственный: ")
                         + val(q.value(0).toString())
                         + (q.value(1).toString().trimmed().isEmpty()
                                ? QString()
                                : QStringLiteral(", тел. ")
                                      + val(q.value(1).toString()));
    }
    if (!r.eqMesto.isEmpty())
        giver << QStringLiteral("Подразделение/место: ") + r.eqMesto;
    if (giver.isEmpty())
        giver << QString(kDash);

    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Сервис-центр (исполнитель)"),
                      esc(executor.join(QStringLiteral(", "))));
    rows << qMakePair(QStringLiteral("Сдал технику"),
                      giver.join(QStringLiteral("<br>")));
    return kvTable(rows);
}

/** Критичная заявка: crit_rem заполнена и не Обыч… (этап 9Б). */
inline bool repairCritical(const QString &critRem)
{
    const QString v = critRem.trimmed();
    return !v.isEmpty()
        && !v.startsWith(QStringLiteral("Обыч"), Qt::CaseInsensitive);
}

/** Общие данные документов ремонта: заявка, дата приёма, статус. */
QString repairCommonRows(const RepData &r)
{
    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Заявка (ремонт) №"), r.numberText());
    rows << qMakePair(QStringLiteral("Дата приёма"), fmtDate(r.requestDate));
    rows << qMakePair(QStringLiteral("Статус заявки"), statusText(r.status));
    if (!r.deadline.trimmed().isEmpty())
        rows << qMakePair(QStringLiteral("Срок выполнения"),
                          fmtDate(r.deadline));
    if (!r.level.trimmed().isEmpty())
        rows << qMakePair(QStringLiteral("Уровень узла (PREF)"),
                          val(r.level));
    if (repairCritical(r.critRem))
        rows << qMakePair(QStringLiteral("Критичность"), val(r.critRem));
    return kvTable(rows);
}

/** Перечень работ по заявке (аналог remonty_plus, таблица repair_events). */
QString repairWorksTable(const QString &repairId)
{
    QList<QStringList> rows;
    DbQuery q = dbu::select(
        "SELECT rev.date, rev.author, rev.text, rev.status "
        "FROM repair_events rev WHERE rev.repair_id = ? "
        "ORDER BY rev.date, rev.created_at", { repairId });
    while (q.next()) {
        QStringList row;
        row << fmtDate(q.value(0).toString().left(10))
            << val(q.value(1).toString())
            << escMultiline(q.value(2).toString())
            << val(q.value(3).toString());
        rows << row;
    }
    if (rows.isEmpty())
        return noData();
    return dataTable({ QStringLiteral("Дата"), QStringLiteral("Автор"),
                       QStringLiteral("Работа / событие"),
                       QStringLiteral("Статус") },
                     rows);
}

/** Перечень запчастей заявки (repair_parts) + строки итогов. */
QString repairPartsSection(const QString &repairId, double *totalOut)
{
    QList<QStringList> rows;
    DbQuery q = dbu::select(
        "SELECT part, quantity, price, notes FROM repair_parts "
        "WHERE repair_id = ? ORDER BY part", { repairId });
    double total = 0.0;
    while (q.next()) {
        const double qty = q.value(1).toDouble();
        const double price = q.value(2).toDouble();
        total += qty * price;
        rows << QStringList{
            val(q.value(0).toString()),
            QString::number(qty, 'f', qty == int(qty) ? 0 : 2),
            fmtNumber(price),
            fmtNumber(qty * price),
            val(q.value(3).toString())
        };
    }

    QString html;
    if (rows.isEmpty())
        html = noData();
    else
        html = dataTable({ QStringLiteral("Наименование"),
                           QStringLiteral("Кол-во"),
                           QStringLiteral("Цена"),
                           QStringLiteral("Сумма"),
                           QStringLiteral("Примечание") },
                         rows)
             + QStringLiteral("<p><b>Итого по запчастям: %1</b></p>")
                   .arg(fmtNumber(total));
    if (totalOut)
        *totalOut = total;
    return html;
}

/** Город организации (app_config city, затем legacy Gorod); иначе пусто. */
QString companyCity()
{
    DatabaseManager &db = DatabaseManager::instance();
    QString city = db.configValue(QStringLiteral("city"));
    if (city.trimmed().isEmpty())
        city = db.configValue(QStringLiteral("Gorod")); // CONFIGURE legacy
    return city.trimmed();
}

/** Заголовок для <title>: <тип> - заявка №N (id, если номер пуст). */
inline QString documentCaption(const QString &doctype, const RepData &r)
{
    const QString num = r.number.trimmed();
    return QStringLiteral("%1 - заявка %2")
        .arg(doctype, num.isEmpty() ? r.id : num);
}

/** Блок подписей сторон + строка даты документа. */
QString signBlock(const QString &dateCaption, const QString &dateIso)
{
    return QStringLiteral(
        "<table class=\"data sig2\"><tr>"
        "<th>Сдал (сдатчик)</th><th>Принял (сервис-центр)</th>"
        "</tr><tr>"
        "<td><br><br>%1</td><td><br><br>%1</td></tr></table>"
        "<p>%2: <b>%3</b></p>")
        .arg(signLine(), esc(dateCaption), fmtDate(dateIso));
}

/** Сборка Расписки о приёме техники в ремонт (аналог SRASP). */
QString assembleReceipt(const RepData &r)
{
    QString inner = docHeader(QStringLiteral(
        "Расписка о приёме техники в ремонт"));
    if (!companyCity().isEmpty())
        inner += QStringLiteral("<p>%1, ____________________</p>")
                     .arg(esc(companyCity()));
    inner += repairCommonRows(r);
    addSection(&inner, QStringLiteral("Стороны"), partiesRows(r));

    addSection(&inner, QStringLiteral("Принятая техника"),
               dataTable({ QStringLiteral("Наименование"),
                           QStringLiteral("Тип"),
                           QStringLiteral("Серийный №"),
                           QStringLiteral("Инвентарный №") },
                         QList<QStringList>{
                             QStringList{ val(r.eqDisplay),
                                          val(r.eqTypeName),
                                          val(r.eqSerial),
                                          val(r.eqInventory) } }));

    addSection(&inner, QStringLiteral("Описание неисправности"),
               r.description.isEmpty()
                   ? noData()
                   : QStringLiteral("<p>%1</p>").arg(escMultiline(r.description)));
    addSection(&inner, QStringLiteral("Комплектность"),
               r.notes.trimmed().isEmpty()
                   ? noData()
                   : QStringLiteral("<p>%1</p>").arg(escMultiline(r.notes)));
    addSection(&inner, QStringLiteral("Стоимость"),
               kvTable({ qMakePair(QStringLiteral(
                                     "Согласованная стоимость ремонта"),
                                 fmtNumber(r.cost)) }));

    addSection(&inner, QStringLiteral("Подписи и дата"), signBlock(
        QStringLiteral("Дата приёма"), r.requestDate));
    return wrapHtml(documentCaption(QStringLiteral("Расписка"), r),
                    inner);
}

/** Сборка Наряд-заказа (аналог SRASP2 nariad.doc). */
QString assembleOrder(const RepData &r)
{
    QString inner = docHeader(QStringLiteral("Наряд-заказ на ремонт"));
    inner += repairCommonRows(r);
    addSection(&inner, QStringLiteral("Заказчик и исполнитель"), partiesRows(r));
    addSection(&inner, QStringLiteral("Описанное состояние (неисправность)"),
               r.description.isEmpty()
                   ? noData()
                   : QStringLiteral("<p>%1</p>").arg(escMultiline(r.description)));
    addSection(&inner, QStringLiteral("Перечень работ"),
               repairWorksTable(r.id));

    double partsTotal = 0.0;
    const QString parts = repairPartsSection(r.id, &partsTotal);
    addSection(&inner, QStringLiteral("Запчасти (материалы)"), parts);
    addSection(&inner, QStringLiteral("Сводка стоимости"), kvTable({
        qMakePair(QStringLiteral("Запчасти (итог)"), fmtNumber(partsTotal)),
        qMakePair(QStringLiteral("Стоимость работ (заявка)"),
                  fmtNumber(r.cost)),
        qMakePair(QStringLiteral("Всего по наряду"),
                  fmtNumber(partsTotal + r.cost)),
    }));

    addSection(&inner, QStringLiteral("Подписи сторон"), signBlock(
        QStringLiteral("Дата составления"), r.requestDate));
    return wrapHtml(documentCaption(QStringLiteral("Наряд-заказ"), r),
                    inner);
}

/** Сборка Материального пропуска (аналог SRASP2 mp.doc). */
QString assemblePass(const RepData &r)
{
    QString inner = docHeader(QStringLiteral("Материальный пропуск"));
    inner += repairCommonRows(r);
    addSection(&inner, QStringLiteral("Кому/откуда передаются ценности"),
               partiesRows(r));

    double partsTotal = 0.0;
    addSection(&inner, QStringLiteral("Передаваемые ценности"),
               repairPartsSection(r.id, &partsTotal));
    if (partsTotal > 0.0)
        inner += QStringLiteral("<p><b>Итого: %1</b></p>")
                     .arg(fmtNumber(partsTotal));
    addSection(&inner, QStringLiteral("Отметка об употреблении"), noData());
    addSection(&inner, QStringLiteral("Подписи сторон"), signBlock(
        QStringLiteral("Дата выдачи"), QDate::currentDate()
                                           .toString(Qt::ISODate)));
    return wrapHtml(documentCaption(QStringLiteral("Материальный пропуск"), r),
                    inner);
}

} // namespace

// =====================================================================
// Публичный API
// =====================================================================

QString passportPC(const QString &equipmentId, QString *errOut)
{
    EqData e;
    QString err;
    if (!loadEquipment(equipmentId, &e, &err)) {
        if (errOut)
            *errOut = err;
        return QString();
    }
    return assemblePassport(e, equipmentId, true);
}

QString passportPeripheral(const QString &equipmentId, QString *errOut)
{
    EqData e;
    QString err;
    if (!loadEquipment(equipmentId, &e, &err)) {
        if (errOut)
            *errOut = err;
        return QString();
    }
    return assemblePassport(e, equipmentId, false);
}

QString repairReceipt(const QString &repairId, QString *errOut)
{
    RepData r;
    QString err;
    if (!loadRepair(repairId, &r, &err)) {
        if (errOut)
            *errOut = err;
        return QString();
    }
    return assembleReceipt(r);
}

QString repairOrder(const QString &repairId, const QString &docType,
                    QString *errOut)
{
    RepData r;
    QString err;
    if (!loadRepair(repairId, &r, &err)) {
        if (errOut)
            *errOut = err;
        return QString();
    }
    // pass - Материальный пропуск; всё прочее трактуется как наряд.
    return docType.trimmed().toLower() == QLatin1String("pass")
        ? assemblePass(r)
        : assembleOrder(r);
}

QString softwareListForEquipment(const QString &equipmentId, QString *errOut)
{
    EqData e;
    QString err;
    if (!loadEquipment(equipmentId, &e, &err)) {
        if (errOut)
            *errOut = err;
        return QString();
    }

    QString inner = docHeader(QStringLiteral("Список установленного ПО"));

    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Сетевое имя / псевдоним"),
                      val(e.networkName)
                          + (e.alias.trimmed().isEmpty()
                                 ? QString()
                                 : QStringLiteral(" (псевд. %1)")
                                       .arg(val(e.alias))));
    rows << qMakePair(QStringLiteral("Место (филиал/отдел/кабинет)"),
                      val(locationPath(e.locationId)));
    rows << qMakePair(QStringLiteral("Инвентарный №"), val(e.inventory));
    inner += kvTable(rows);

    addSection(&inner, QStringLiteral("Установленное ПО"),
               softwareTable(equipmentId));
    return wrapHtml(QStringLiteral("Список ПО - %1").arg(e.displayName()),
                    inner);
}

QString placeBlanc(const QString &locationId, QString *errOut)
{
    if (locationId.trimmed().isEmpty()) {
        if (errOut)
            *errOut = QStringLiteral("Не выбран объект для печати");
        return QString();
    }

    DbQuery q = dbu::select(
        "SELECT name, type, address, phone, inventory_number, "
        "       responsible_id "
        "FROM locations WHERE id = ?", { locationId });
    if (!q.next()) {
        if (errOut)
            *errOut = q.lastError().isValid()
                ? QStringLiteral("Ошибка загрузки объекта: %1")
                      .arg(q.lastError().text())
                : QStringLiteral("Объект не найден");
        return QString();
    }

    const QString name = q.value(0).toString();
    const QString type = q.value(1).toString();
    const QString respId = q.value(5).toString();

    QString boss;
    if (!respId.trimmed().isEmpty()) {
        DbQuery rq = dbu::select(
            "SELECT name, position FROM responsible_persons WHERE id = ?",
            { respId });
        if (rq.next() && !rq.value(0).toString().trimmed().isEmpty()) {
            boss = val(rq.value(0).toString());
            if (!rq.value(1).toString().trimmed().isEmpty())
                boss += QStringLiteral(" (") + val(rq.value(1).toString())
                      + QStringLiteral(")");
        }
    }

    QString inner = docHeader(QStringLiteral("Бланк объекта"));

    QList<QPair<QString, QString>> rows;
    rows << qMakePair(QStringLiteral("Наименование объекта"), val(name));
    rows << qMakePair(QStringLiteral("Тип"), val(type));
    rows << qMakePair(QStringLiteral("Путь местности"),
                      val(locationPath(locationId)));
    rows << qMakePair(QStringLiteral("Адрес"), val(q.value(2).toString()));
    rows << qMakePair(QStringLiteral("Телефон"), val(q.value(3).toString()));
    rows << qMakePair(QStringLiteral("Начальник"), val(boss));
    rows << qMakePair(QStringLiteral("Инвентарный № объекта"),
                      val(q.value(4).toString()));
    addSection(&inner, QStringLiteral("Сведения об объекте"), kvTable(rows));

    // Счётчики места (incl. вложенные локации и контейнеры - как §24).
    const QString scope =
        "WITH RECURSIVE sub(id) AS ( "
        "  SELECT ? UNION ALL "
        "  SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id ) ";
    const QString inPlace =
        " e.location_id IN (SELECT id FROM sub) "
        " OR e.container_id IN "
        "    (SELECT id FROM containers WHERE location_id IN (SELECT id FROM sub)) ";

    DbQuery cq = dbu::select(
        QStringLiteral("SELECT COUNT(*), "
                       " COALESCE(SUM(CASE WHEN COALESCE(e.is_off_balance,0)<>0 "
                       "                   THEN 1 ELSE 0 END),0), "
                       " COALESCE(SUM(CASE WHEN COALESCE(e.is_written_off,0)<>0 "
                       "                   THEN 1 ELSE 0 END),0) "
                       "FROM equipment e WHERE %1").arg(inPlace)
            .prepend(scope), { locationId });
    int total = 0, offBalance = 0, writtenOff = 0;
    if (cq.next()) {
        total      = cq.value(0).toInt();
        offBalance = cq.value(1).toInt();
        writtenOff = cq.value(2).toInt();
    }

    DbQuery rq = dbu::select(
        QStringLiteral(
            "SELECT COUNT(*) FROM repairs r "
            "LEFT JOIN equipment e ON e.id = r.equipment_id "
            "WHERE COALESCE(r.is_closed,0) = 0 "
            "  AND r.status IN ('open','in_progress') AND %1").arg(inPlace)
            .prepend(scope), { locationId });
    int openRepairs = rq.next() ? rq.value(0).toInt() : 0;

    QList<QPair<QString, QString>> stRows;
    stRows << qMakePair(QStringLiteral("Всего техники"), QString::number(total));
    stRows << qMakePair(QStringLiteral("Не на балансе"),
                        QString::number(offBalance));
    stRows << qMakePair(QStringLiteral("Списано"), QString::number(writtenOff));
    stRows << qMakePair(QStringLiteral("Открытые заявки (ремонты)"),
                        QString::number(openRepairs));
    addSection(&inner, QStringLiteral("Счётчики объекта"), kvTable(stRows));

    // Техника по типам (TipTehn -> категория).
    DbQuery tq = dbu::select(
        QStringLiteral(
            "SELECT COALESCE(NULLIF(TRIM(e.legacy_type_tag),''), et.name, "
            "                e.category, '') AS tip, COUNT(*) "
            "FROM equipment e "
            "LEFT JOIN equipment_types et ON et.id = e.type_id "
            "WHERE %1 GROUP BY tip ORDER BY tip").arg(inPlace)
            .prepend(scope), { locationId });
    QList<QStringList> typeRows;
    while (tq.next())
        typeRows.append({ val(tq.value(0).toString()),
                          QString::number(tq.value(1).toInt()) });
    addSection(&inner, QStringLiteral("Техника по типам"),
               dataTable({ QStringLiteral("Тип"), QStringLiteral("Количество") },
                         typeRows));

    // Список техники места.
    DbQuery eq = dbu::select(
        QStringLiteral(
            "SELECT et.name, e.legacy_type_tag, "
            " COALESCE(NULLIF(TRIM(e.network_name),''), "
            "          NULLIF(TRIM(e.alias),''), e.model, '') AS nm, "
            " e.model, e.inventory_number, rp.name, e.status "
            "FROM equipment e "
            "LEFT JOIN equipment_types et ON et.id = e.type_id "
            "LEFT JOIN responsible_persons rp ON rp.id = e.responsible_id "
            "WHERE %1 "
            "ORDER BY e.legacy_type_tag, nm").arg(inPlace)
            .prepend(scope), { locationId });
    QList<QStringList> listRows;
    while (eq.next()) {
        const QString tag = eq.value(1).toString();
        listRows.append({
            val(tag.isEmpty() ? eq.value(0).toString() : tag),
            val(eq.value(2).toString()),
            val(eq.value(3).toString()),
            val(eq.value(4).toString()),
            val(eq.value(5).toString()),
            statusText(eq.value(6).toString())
        });
    }
    addSection(&inner, QStringLiteral("Техника на объекте"),
               dataTable({ QStringLiteral("Тип"), QStringLiteral("Наименование"),
                           QStringLiteral("Модель"), QStringLiteral("Инв. №"),
                           QStringLiteral("Ответственный"),
                           QStringLiteral("Состояние") },
                         listRows));

    return wrapHtml(QStringLiteral("Бланк объекта - %1").arg(name), inner);
}

QString softwareListForPlace(const QString &locationId, QString *errOut)
{
    if (locationId.trimmed().isEmpty()) {
        if (errOut)
            *errOut = QStringLiteral("Не выбран объект для печати");
        return QString();
    }
    QString inner = docHeader(QStringLiteral("Список установленного ПО"));
    const QStringList pcs = pcIdsForLocation(locationId);
    if (pcs.isEmpty()) {
        inner += QStringLiteral(
            "<p class=\"norecords\">На объекте нет учтённых ПК</p>");
    } else {
        for (const QString &pc : pcs) {
            EqData e;
            if (!loadEquipment(pc, &e, nullptr))
                continue;
            inner += QStringLiteral("<h3>%1</h3>").arg(esc(e.displayName()));
            QList<QPair<QString, QString>> rows;
            rows << qMakePair(QStringLiteral("Инвентарный №"), val(e.inventory))
                 << qMakePair(QStringLiteral("Место"),
                              val(locationPath(e.locationId)));
            inner += kvTable(rows);
            inner += softwareTable(pc);
        }
    }
    return wrapHtml(QStringLiteral("Список ПО объекта"), inner);
}

QString passportsBatchForLocation(const QString &locationId, QString *errOut)
{
    const QStringList pcs = pcIdsForLocation(locationId);
    if (pcs.isEmpty()) {
        if (errOut)
            *errOut = QStringLiteral("На объекте нет несписанных ПК "
                                     "для печати паспортов (%1)")
                          .arg(locationId.left(8));
        return QString();
    }

    QStringList bodies;
    for (const QString &pc : pcs) {
        const QString doc = passportPC(pc, errOut);
        if (doc.isEmpty())
            continue; // пропущенные погрешности фиксируются errOut
        bodies << doc;
    }
    if (bodies.isEmpty())
        return QString();
    return QStringLiteral("<div>%1</div>")
        .arg(bodies.join(
            QStringLiteral("</div><div style=\"page-break-after: always;\">")));
}

QString softwareListBatchForLocation(const QString &locationId, QString *errOut)
{
    const QStringList pcs = pcIdsForLocation(locationId);
    if (pcs.isEmpty()) {
        if (errOut)
            *errOut = QStringLiteral("На объекте нет несписанных ПК");
        return QString();
    }

    QStringList bodies;
    for (const QString &pc : pcs) {
        const QString doc = softwareListForEquipment(pc, errOut);
        if (doc.isEmpty())
            continue;
        bodies << doc;
    }
    if (bodies.isEmpty())
        return QString();
    return QStringLiteral("<div>%1</div>")
        .arg(bodies.join(
            QStringLiteral("</div><div style=\"page-break-after: always;\">")));
}

bool isPc(const QString &equipmentId)
{
    DbQuery q = dbu::select(
        "SELECT COUNT(*) FROM equipment e "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE e.id = ? "
        "  AND (COALESCE(et.category,'') IN ('pc','server') "
        "    OR COALESCE(e.category,'') IN ('pc','server') "
        "    OR UPPER(COALESCE(e.legacy_type_tag,'')) = 'PC')",
        { equipmentId });
    return q.next() && q.value(0).toInt() > 0;
}

QStringList pcIdsForLocation(const QString &locationId)
{
    QStringList ids;
    if (locationId.trimmed().isEmpty())
        return ids;

    // Критерий ПК тот же, что в дереве/массовых операциях (этап 4):
    // category (pc,server) или TipTehn=PC; списанные не печатаются.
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
        "    OR COALESCE(e.category, '') IN ('pc', 'server') "
        "    OR UPPER(COALESCE(e.legacy_type_tag, '')) = 'PC') "
        "ORDER BY e.id"), { locationId });
    while (q.next())
        ids << q.value(0).toString();
    return ids;
}

// ---------------------------------------------------------------------
// Ведомость инвентаризации (этап 13)
// ---------------------------------------------------------------------
namespace {

/** Руководитель организации (app_config head_name; иначе должность с
 *  директор/руководитель из responsible_persons; иначе  - ). */
QString globalBoss()
{
    DatabaseManager &db = DatabaseManager::instance();
    QString boss = db.configValue(QStringLiteral("head_name")).trimmed();
    if (boss.isEmpty()) {
        DbQuery q = dbu::select(
            "SELECT name FROM responsible_persons "
            "WHERE LOWER(COALESCE(position,'')) LIKE '%директ%' "
            "   OR LOWER(COALESCE(position,'')) LIKE '%руководител%' "
            "ORDER BY name COLLATE NOCASE LIMIT 1");
        if (q.next())
            boss = q.value(0).toString().trimmed();
    }
    return boss.isEmpty() ? QString(kDash) : esc(boss);
}

} // namespace

QString inventorySheet(const QString &sessionId, QString *errOut)
{
    DbQuery q = dbu::select(
        "SELECT s.name, COALESCE(s.status,''), s.start_date, s.end_date, "
        "       s.location_id, s.responsible_id, COALESCE(s.notes,'') "
        "FROM inventory_sessions s WHERE s.id = ?", { sessionId });
    if (!q.next()) {
        if (errOut)
            *errOut = QStringLiteral("Сессия инвентаризации не найдена");
        return QString();
    }
    const QString name = q.value(0).toString();
    const QString locationId = q.value(4).toString();
    const QString respId = q.value(5).toString();

    QString resp = kDash;
    if (!respId.trimmed().isEmpty()) {
        DbQuery rq = dbu::select(
            "SELECT name, position FROM responsible_persons WHERE id = ?",
            { respId });
        if (rq.next()) {
            const QString pname = rq.value(0).toString();
            const QString ppos = rq.value(1).toString();
            resp = val(ppos.isEmpty() ? pname
                                      : pname + QStringLiteral(" (") + ppos
                                            + QStringLiteral(")"));
        }
    }

    QString inner = docHeader(name);
    inner += kvTable({
        { QStringLiteral("Организация"), esc(companyTitle()) },
        { QStringLiteral("Руководитель"), globalBoss() },
        { QStringLiteral("Период"),
          fmtDate(q.value(2).toString())
              + QStringLiteral("&#8230;")
              + fmtDate(q.value(3).toString()) },
        { QStringLiteral("Место"),
          locationId.trimmed().isEmpty()
              ? QStringLiteral("вся база")
              : val(locationPath(locationId)) },
        { QStringLiteral("Ответственный"), resp },
    });
    if (!q.value(6).toString().trimmed().isEmpty()) {
        addSection(&inner, QStringLiteral("Примечание"),
                   escMultiline(q.value(6).toString()));
    }

    DbQuery cq = dbu::select(
        "SELECT COUNT(*), "
        "       COALESCE(SUM(CASE WHEN presence='present' THEN 1 ELSE 0 END),0), "
        "       COALESCE(SUM(CASE WHEN presence='absent' THEN 1 ELSE 0 END),0), "
        "       COALESCE(SUM(CASE WHEN presence='unknown' THEN 1 ELSE 0 END),0), "
        "       COALESCE(SUM(CASE WHEN expected_location_id IS NULL "
        "                         THEN 1 ELSE 0 END),0) "
        "FROM inventory_lines WHERE session_id = ?", { sessionId });
    if (cq.next()) {
        addSection(&inner, QStringLiteral("Итоги"),
                   kvTable({
                       { QStringLiteral("Всего строк"), QString::number(cq.value(0).toInt()) },
                       { QStringLiteral("Есть"), QString::number(cq.value(1).toInt()) },
                       { QStringLiteral("Нет"), QString::number(cq.value(2).toInt()) },
                       { QStringLiteral("Не проверено"), QString::number(cq.value(3).toInt()) },
                       { QStringLiteral("Лишние (вне scope)"), QString::number(cq.value(4).toInt()) },
                   }));
    }

    QList<QStringList> rows;
    DbQuery lq = dbu::select(QStringLiteral(
        "SELECT COALESCE(NULLIF(e.network_name,''), NULLIF(e.alias,''), "
        "                NULLIF(e.model,''), il.equipment_id), "
        "       COALESCE(et.name, e.category,''), "
        "       COALESCE(e.inventory_number,''), COALESCE(e.serial_number,''), "
        "       il.expected_location_id, il.presence, il.actual_location_id "
        "FROM inventory_lines il "
        "LEFT JOIN equipment e ON e.id = il.equipment_id "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE il.session_id = ? "
        "ORDER BY CASE WHEN il.expected_location_id IS NULL THEN 1 ELSE 0 END, "
        "         COALESCE(et.name,''), COALESCE(e.inventory_number,'')"),
        { sessionId });
    int num = 0;
    while (lq.next()) {
        const QString expectedPath =
            lq.value(4).toString().trimmed().isEmpty()
                ? QStringLiteral("вне scope") : locationPath(lq.value(4).toString());
        const QString presence = lq.value(5).toString();
        const QString status = presence == QLatin1String("present")
            ? QStringLiteral("Есть")
            : presence == QLatin1String("absent")
                ? QStringLiteral("Нет") : QStringLiteral("Не проверено");
        const QString actualPath = locationPath(lq.value(6).toString());
        rows.append(QStringList()
            << QString::number(++num)
            << val(lq.value(0).toString())                     // техника
            << val(lq.value(1).toString())                     // тип
            << val(lq.value(2).toString())                     // инв.№
            << val(lq.value(3).toString())                     // SN
            << (expectedPath.isEmpty() ? QString(kDash) : esc(expectedPath))
            << status
            << (actualPath.isEmpty() ? QString(kDash) : esc(actualPath)));
    }
    addSection(&inner, QStringLiteral("Полный список"),
               dataTable(QStringList()
                    << QStringLiteral("№")
                    << QStringLiteral("Техника")
                    << QStringLiteral("Тип")
                    << QStringLiteral("Инв.№")
                    << QStringLiteral("Серийный")
                    << QStringLiteral("Ожидаемое место")
                    << QStringLiteral("Статус")
                    << QStringLiteral("Факт. место"),
                 rows));

    return wrapHtml(QStringLiteral("Ведомость инвентаризации - %1").arg(name),
                    inner);
}

// ---------------------------------------------------------------------
// График ППР на год (этап 14А, отчёт frmReports План ППР на год)
// ---------------------------------------------------------------------
QString pprSchedule(const QString &year, QString *errOut)
{
    if (errOut)
        errOut->clear();

    const QString y = year.trimmed().isEmpty()
        ? QString::number(QDate::currentDate().year())
        : year.trimmed();

    // Строки плана года + тип/имя/место записи (prepared SELECT).
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT p.tip_to, p.kvartal, "
        "       COALESCE(NULLIF(TRIM(e.network_name),''), "
        "                NULLIF(TRIM(e.alias),''), "
        "                NULLIF(TRIM(e.model),'')), "
        "       COALESCE(e.legacy_type_tag,''), e.location_id, p.plan_date "
        "FROM maintenance_plan p "
        "LEFT JOIN equipment e ON e.id = p.equipment_id "
        "WHERE p.year = ?"), { y });
    if (q.lastError().isValid()) {
        if (errOut)
            *errOut = QStringLiteral("Ошибка выборки плана ППР: %1")
                          .arg(q.lastError().text());
        return QString();
    }

    QList<PprScheduleRow> rows;
    while (q.next()) {
        PprScheduleRow r;
        r.to      = q.value(0).toString().trimmed();
        r.kvartal = q.value(1).toString().trimmed();
        r.name    = q.value(2).toString();
        r.type    = legacyTypeTitle(q.value(3).toString());
        const QString locId = q.value(4).toString().trimmed();
        if (!locId.isEmpty())
            r.place = locationPath(locId);   // здание -> этаж -> кабинет
        r.planDate = q.value(5).toDate();    // этап 21 (доработка п.3)
        rows.append(r);
    }

    // Сортировка по месту / типу (frmReports группирует по расположению).
    std::sort(rows.begin(), rows.end(),
              [](const PprScheduleRow &a, const PprScheduleRow &b) {
        if (a.place != b.place)
            return a.place < b.place;
        if (a.type != b.type)
            return a.type < b.type;
        if (a.name != b.name)
            return a.name < b.name;
        return a.to < b.to;
    });

    QList<QStringList> table;
    int num = 0;
    for (const PprScheduleRow &r : rows) {
        // Дата ТО вместо квартала (этап 21, доработка п.3); для строк,
        // добавленных до миграции 18, - квартал из легаси-поля.
        const QString when = r.planDate.isValid()
            ? val(r.planDate.toString(QStringLiteral("dd.MM.yyyy")))
            : esc(r.kvartal.isEmpty() ? QString(kDash)
                                      : r.kvartal + QStringLiteral(" кв."));
        table.append(QStringList()
            << QString::number(++num)
            << esc(r.type)
            << val(r.name)
            << (r.place.trimmed().isEmpty() ? QString(kDash) : esc(r.place))
            << esc(r.to)
            << when);
    }

    QString inner = docHeader(
        QStringLiteral("График плановых технических обслуживаний на %1 год")
            .arg(y));
    addSection(&inner, QStringLiteral("Техника"),
               dataTable(QStringList()
                    << QStringLiteral("№")
                    << QStringLiteral("Тип техники")
                    << QStringLiteral("Наименование")
                    << QStringLiteral("Место")
                    << QStringLiteral("ТО")
                    << QStringLiteral("Дата ТО"),
                 table));

    return wrapHtml(QStringLiteral("График ППР на %1 год").arg(y), inner);
}

} // namespace DocumentGenerator

