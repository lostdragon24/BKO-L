#ifndef DOCUMENTTEMPLATES_H
#define DOCUMENTTEMPLATES_H

// Этап 6: печатная система - аналог MOD_OPENOFFICE legacy-BKO
// (spec frmComputers §25).
//
// Оригинал заполнял шаблоны Word/OpenOffice (.dot/.odt из каталога
// blanks\) через DAO/OOo-вызовы: OOO_SEND_PK / WRD_SEND_PK (Паспорт
// Компьютера), PASSWORD_MFU / PASSWORD_NET / PASSWORD_OTH (паспорта
// оргтехники), blanks_my_o / blanks_my_wrd (бланк объекта),
// SoftInstallToolStripMenuItem / ПаспортКомпьютераToolStripMenuItem
// (пачечная печать по месту).
//
// В Linux-порте печатаем через HTML + QPrintPreviewDialog
// (modules/printing/printpreview), никаких OOo-вызовов.
//
// Класс UI-independent: только собирает HTML-строки по данным SQLite
// (prepared statements, только чтение). Печатный диалог разбирает HTML
// в QTextDocument; Сохранить HTML пишет результат в UTF-8.
//
// Использованные таблицы: equipment (+ legacy-поля карточки,
// паритет KOMPY), equipment_components (CPU/RAM/HDD/... компоненты),
// network_interfaces, guarantees, software_installations,
// equipment_users, notes, repairs, cartridges, locations,
// responsible_persons, suppliers, manufacturers, app_config.

#include <QString>
#include <QStringList>

namespace DocumentGenerator {

/** Наименование организации (app_config company_name -> org), запасное Организация. */
QString companyTitle();

/** Общий CSS печатного документа (шрифты, таблицы, разделы). */
QString stylesheet();

/**
 * Паспорт компьютера (аналог OOO_SEND_PK / WRD_SEND_PK §25):
 * общие данные, расположение, аппаратная конфигурация
 * (equipment_components по секциям), сеть, гарантия, приобретение,
 * ПО, пользователи, открытые ремонты, подключённая периферия, заметки.
 */
QString passportPC(const QString &equipmentId, QString *errOut = nullptr);

/**
 * Паспорт оргтехники - МФУ/принтера/сетевого/прочего
 * (аналог PASSWORD_MFU / PASSWORD_NET / PASSWORD_OTH §25).
 * Заголовок выбирается по category/TipTehn записи.
 */
QString passportPeripheral(const QString &equipmentId, QString *errOut = nullptr);

/**
 * Список установленного ПО одной записи (аналог печати
 * SoftInstallToolStripMenuItem для текущего ПК).
 */
QString softwareListForEquipment(const QString &equipmentId,
                                 QString *errOut = nullptr);

/**
 * Бланк объекта (аналог blanks_my_o / blanks_my_wrd, кнопка
 * btnOfficeSend spec §11): свойства места, счётчики, техника
 * по типам и сплошным списком.
 */
QString placeBlanc(const QString &locationId, QString *errOut = nullptr);

/** Список установленного ПО по всем ПК места (спр.: §18 SoftInstall). */
QString softwareListForPlace(const QString &locationId, QString *errOut = nullptr);

/**
 * Пачка паспортов всех (несписанных) ПК места со <страничными
 * разрывами> - аналог ПаспортКомпьютераToolStripMenuItem (§25).
 */
QString passportsBatchForLocation(const QString &locationId,
                                  QString *errOut = nullptr);

/** Пачка списков ПО всех ПК места (аналог SoftInstall по месту §18/§25). */
QString softwareListBatchForLocation(const QString &locationId,
                                     QString *errOut = nullptr);

/**
 * Ведомость инвентаризации (этап 13): шапка (организация, руководитель,
 * имя сессии, период, scope-место, ответственный), итоги сессии
 * (всего/есть/нет/не проверено/лишние) и полный список строк
 * inventory_lines (№/техника (тип)/инв.№/SN/ожид. место/статус/факт. место).
 */
QString inventorySheet(const QString &sessionId, QString *errOut = nullptr);

/**
 * Расписка о приёме техники в ремонт (аналог SRASP, spec §8.4/§8.9/§25):
 * шапка (организация, город, дата), стороны (сервис-центр/мастер ↔
 * сдатчик), таблица техники, неисправность, комплектность, стоимость,
 * подписи сторон, дата приёма. Пустые секции -> нет данных.
 */
QString repairReceipt(const QString &repairId, QString *errOut = nullptr);

/**
 * Документ по заявке (аналог SRASP2(id, doc), spec §25):
 *   docType = order - Наряд-заказ: перечень работ (repair_events)
 *                       и запчастей (repair_parts), суммы, подписи;
 *   docType = pass  - Материальный пропуск: перечень передаваемых
 *                       ценностей (запчасти), кому/откуда, подписи.
 * Неизвестный docType трактуется как order. Пустые секции -> нет данных.
 */
QString repairOrder(const QString &repairId, const QString &docType,
                    QString *errOut = nullptr);

/**
 * График ППР на год (этап 14А, отчёт frmReports План ППР на год):
 * шапка (organization, График плановых технических обслуживаний на
 * год), таблица № | Тип техники | Наименование | Место | ТО | Квартал
 * по строкам maintenance_plan выбранного года. Тип техники - русская
 * подпись legacy_type_tag (TipTehn), место - полный путь локации.
 */
QString pprSchedule(const QString &year, QString *errOut = nullptr);

/** Запись - ПК/сервер? (category pc/server либо TipTehn=PC). */
bool isPc(const QString &equipmentId);

/** id несписанных ПК места со вложенными локациями (критерий дерева). */
QStringList pcIdsForLocation(const QString &locationId);

} // namespace DocumentGenerator

#endif // DOCUMENTTEMPLATES_H
