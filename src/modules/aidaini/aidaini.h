#pragma once
// ---------------------------------------------------------------
// Этап 12A: парсер ini-отчётов AIDA64 / Everest (legacy
// MOD_EVEREST_LOAD / MOD_ASTRA_LOAD), БЕЗ UI.
//
// Формат: секции [..], ключи-деревья вида "А|Б|В=value" (VB IniFile
// GetString(section, "Ключ|Подключ|Поле")). Повтор ключа в секции -
// перечень (значения собираются по порядку вхождения).
// ---------------------------------------------------------------

#include <QString>
#include <QStringList>

namespace AidaImport {

// Снимок конфигурации ПК, разобранный из отчёта. Поля-списки хранят
// позиции по договорённости (0-based):
//   cpus[i]        = {model, mhz, socket, vendor}
//   rams[i]        = {model, size, freq, sn, vendor}
//   storages[i]    = {model, size, sn, vendor}
//   videos[i]      = {model, vram, vendor}
//   opticals[i]    = {model, speed, vendor}
//   sounds[i]      = {model, vendor}
//   netAdapters[i] = слоты mkRow: 0=model, spec1..4 (у сети MAC - spec4),
//                    5=serial, 6=vendor, 7=IP (-> notes оборудования)
//   monitor        = {model, spec3=тип, sn, vendor}
//   software[i]    = {name, version, publisher, date(ISO)}
//   keyboard/mouse = имя
struct Snapshot {
    QString computerName;       // Имя NetBIOS|Имя компьютера  (txtSNAME)
    QString netName;            // Компьютер|Имя компьютера (сводка)
    QString os;                 // Название ОС + пакет обновления
    QString model;              // DMI|DMI система
    QString systemManufacturer; // DMI|DMI производитель системы
    QString serialNumber;       // DMI|Система|Свойства системы|Серийный номер
    QString socket;             // DMI|Процессоры1|Свойства процессора|Тип разъёма

    QStringList cpus;
    QStringList motherboard; // {model, сокет, чипсет, форм-фактор, слоты ОЗУ, sn, vendor}
    QStringList rams;
    QStringList storages;
    QStringList videos;
    QStringList opticals;
    QStringList sounds;
    QStringList netAdapters;

    QStringList monitor;
    QString keyboard;
    QString mouse;

    // Этап 14Г: установленное ПО из AIDA (legacy-секция
    // Установленные программы, MOD_EVEREST_LOAD:1032+).
    QStringList software;

    QString sourceFile;         // имя файла-источника (для note/log)
};

struct ApplyResult {
    bool ok = false;       // БД-операции прошли (или snapshot пуст - skipped)
    bool changed = false;  // было реальное изменение (note/log пишутся только при true)
    QString error;
    int updated = 0;       // обновлённых строк (карточка + компоненты)
    int inserted = 0;      // вставленных компонент
    int softwareInserted = 0; // вставленных записей ПО
    int skipped = 0;       // позиций снимка, не повлиявших на БД (уже такие)
};

struct CreateResult {
    bool ok = false;
    QString error;
    QString equipmentId;
    int components = 0;
    int software = 0;      // записей ПО, добавленных при создании
};

/** Разобрать ini-отчёт. Кодировки: UTF-8/UTF-16LE/UTF-16BE по BOM;
 *  без BOM - UTF-8, при невалидных последовательностях -> CP1251.
 *  errOut пуст при успехе. */
Snapshot parse(const QString &path, QString &errOut);

/** Применить снимок к существующей карточке (UPDATE).
 *  - карточка: имя/ОС/модель/производитель/сокет - при отличии; SN карточки
 *    заполняется только если пуст; MAC/IP - с первичного адаптера;
 *  - компоненты (cpu/ram/storage/gpu/motherboard/sound/optical/network/
 *    monitor/keyboard/mouse): у карточки нет типа -> INSERT; есть -> первая
 *    строка (position=1) обновляется (модель/spec), SN строки НЕ затирается;
 *    недостающие позиции снимка INSERT-ятся, повторный вызов не дублирует;
 *  - note Обновлено из AIDA (<файл>) + logAction(aida_update) - ТОЛЬКО
 *    при изменениях. */
ApplyResult apply(const Snapshot &snapshot, const QString &equipmentId);

/** Создать новую карточку ПК из снимка (legacy type PC, category pc,
 *  имя=computerName, модели/сн, все компоненты; ответственный/телефон
 *  пустые) - образец INSERT: mainwindow.cpp. */
CreateResult createFrom(const Snapshot &snapshot, const QString &locationId);

} // namespace AidaImport
