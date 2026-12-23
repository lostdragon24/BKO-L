// ---------------------------------------------------------------
// Этап 12A: AidaImport - разбор ini-отчётов AIDA64/Everest и
// применение снимка к БД (equipment/equipment_components).
// Источник формата: bko/MODULES/MOD_EVEREST_LOAD.vb (рус. иерархич.
// секции), MOD_ASTRA_LOAD.vb (англ. flat - не поддержан, TODO).
// ---------------------------------------------------------------

#include "aidaini.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QFile>
#include <QFileInfo>
#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStringConverter>
#include <QStringDecoder>
#include <QVector>
#include <algorithm>
#include "database/dbquery.h"

namespace AidaImport {

namespace {

// ----------------------------------------------------------------
// CP1251 -> Unicode (упрощённая таблица: важны кириллица-названия
// секций/ключей; прочее - через приближения).
// ----------------------------------------------------------------
QChar cp1251Char(unsigned char b)
{
    if (b < 0x80) return QChar(b);
    if (b < 0x90) return QChar(0x0400 + (b - 0x80));   // Ѐ..Џ (вкл. Ё)
    if (b < 0xA0) return QChar(0x0450 + (b - 0x90));   // ѐ..џ (вкл. ё)
    if (b == 0xA9) return QChar(0x00A9);
    if (b == 0xAB) return QChar(0x00AB);
    if (b == 0xB1) return QChar(0x00B1);
    if (b == 0xB7) return QChar(0x00B7);
    if (b == 0xB8) return QChar(0x0451);               // ё
    if (b == 0xB9) return QChar(0x2116);               // №
    if (b == 0xBB) return QChar(0x00BB);
    if (b < 0xC0) return QChar(0x25A0);                // прочее: не-кириллица/не-латиница
    return QChar(0x0410 + (b - 0xC0));                 // А..я
}

QString decodeCp1251(const QByteArray &raw)
{
    QString out;
    out.reserve(raw.size());
    const char *p = raw.constData();
    for (int i = 0, n = raw.size(); i < n; ++i)
        out += cp1251Char((unsigned char)p[i]);
    return out;
}

/** Декодирование файла: BOM (UTF-8/UTF-16LE/BE); без BOM - UTF-8,
 *  при ошибке декодирования -> CP1251 (старый Everest). */
QString decodeRaw(const QByteArray &raw)
{
    if (raw.size() >= 3 && (unsigned char)raw.at(0) == 0xEF
        && (unsigned char)raw.at(1) == 0xBB && (unsigned char)raw.at(2) == 0xBF) {
        QStringDecoder dec(QStringConverter::Utf8,
                           QStringConverter::Flag::Stateless);
        return dec(raw.mid(3));
    }
    if (raw.size() >= 2 && (unsigned char)raw.at(0) == 0xFF
        && (unsigned char)raw.at(1) == 0xFE) {
        QStringDecoder dec(QStringConverter::Utf16LE,
                           QStringConverter::Flag::Stateless);
        return dec(raw.mid(2));
    }
    if (raw.size() >= 2 && (unsigned char)raw.at(0) == 0xFE
        && (unsigned char)raw.at(1) == 0xFF) {
        QStringDecoder dec(QStringConverter::Utf16BE,
                           QStringConverter::Flag::Stateless);
        return dec(raw.mid(2));
    }
    // Без BOM: сначала UTF-8; невалидные последовательности -> CP1251.
    {
        QStringDecoder dec(QStringConverter::Utf8,
                           QStringConverter::Flag::Stateless);
        const QString utf8 = dec(raw);
        if (!dec.hasError())
            return utf8;
    }
    return decodeCp1251(raw);
}

// ----------------------------------------------------------------
// Ini: линейный список (section, key, value) с повторами.
// ----------------------------------------------------------------
struct IniEntry { QString section, key, value; };

class IniData
{
public:
    void add(const QString &section, const QString &key, const QString &value)
    {
        m_entries.append({section, key, value});
    }

    /** Первое значение ключа (семантика GetPrivateProfileString). */
    QString first(const QString &section, const QString &key) const
    {
        for (const IniEntry &e : m_entries)
            if (e.section == section && e.key == key)
                return e.value;
        return {};
    }

    /** Все вхождения ключа в секции (перечень при повторах). */
    QStringList all(const QString &section, const QString &key) const
    {
        QStringList out;
        for (const IniEntry &e : m_entries)
            if (e.section == section && e.key == key)
                out << e.value;
        return out;
    }

    bool empty() const { return m_entries.isEmpty(); }

private:
    QVector<IniEntry> m_entries;
};

QString unquote(QString v)
{
    v = v.trimmed();
    while (v.size() >= 2) {
        const QChar f = v.front(), l = v.back();
        if ((f == QLatin1Char('"') && l == QLatin1Char('"'))
            || (f == QLatin1Char('\'') && l == QLatin1Char('\''))
            || (f == QLatin1Char(u'«') && l == QLatin1Char(u'»'))) {
            v = v.mid(1, v.size() - 2);
        } else {
            break;
        }
    }
    return v.trimmed();
}

IniData parseIni(const QString &text)
{
    IniData ini;
    QString section;
    int pos = 0, len = text.size();
    while (pos < len) {
        int nl = text.indexOf(QLatin1Char('\n'), pos);
        const int end = nl < 0 ? len : nl;
        QString line = text.mid(pos, end - pos);
        pos = nl < 0 ? len : nl + 1;

        line = line.remove(QLatin1Char('\r')).trimmed();
        if (line.isEmpty())
            continue;
        const QChar c0 = line.front();
        if (c0 == QLatin1Char(';') || c0 == QLatin1Char('#'))
            continue;
        if (c0 == QLatin1Char('[') && line.endsWith(QLatin1Char(']'))) {
            section = line.mid(1, line.size() - 2).trimmed();
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        const QString value = unquote(line.mid(eq + 1));
        if (!key.isEmpty())
            ini.add(section, key, value);
    }
    return ini;
}

// ----------------------------------------------------------------
// Утилиты снимка
// ----------------------------------------------------------------
const QString U = QStringLiteral("\x1F"); // разделитель позиций строки

QString rowItem(const QString &row, int idx)
{
    return row.section(QLatin1Char(0x1F), idx, idx);
}

// Слоты строки снимка: 0=model, 1=spec1, 2=spec2, 3=spec3, 4=spec4,
// 5=serial, 6=vendor. Наполнение слотов spec соответствует подписям
// ComponentTypeInfo (componenttypes.h): у cpu spec1=частота/spec2=сокет,
// у motherboard spec2=чипсет, у optical spec3=скорость чтения,
// у network spec4=MAC (слот 7, при наличии - IP, writer -> spec2).
// Слот 7 используется только сетевыми адаптерами.
QString mkRow(const QString &model, const QString &spec1 = QString(),
              const QString &spec2 = QString(), const QString &spec3 = QString(),
              const QString &spec4 = QString(), const QString &serial = QString(),
              const QString &vendor = QString())
{
    QString r = model;
    r += U; r += spec1; r += U; r += spec2; r += U; r += spec3;
    r += U; r += spec4; r += U; r += serial; r += U; r += vendor;
    return r;
}

bool isDirtyOptical(const QString &name)
{
    const QStringList bad = {
        QStringLiteral("Generic STEALTH DVD SCSI CdRom Device"),
        QStringLiteral("NERO IMAGEDRIVE2 SCSI CdRom Device"),
        QStringLiteral("Generic DVD-ROM SCSI CdRom Device"),
        QStringLiteral("RW8314B IMV135U SCSI CdRom Device")
    };
    return bad.contains(name.trimmed(),
                        Qt::CaseInsensitive) || name.trimmed().isEmpty();
}

QString iniOrEmpty(const IniData &ini, const QString &s, const QString &k)
{
    return ini.first(s, k).trimmed();
}

/** Служебные значения-заглушки DMI/SPD (Default string, Unknown,
 *  None, N/A…) не должны попадать в учётные поля карточки и
 *  компонентов (обратная связь пользователя: реальные отчёты AIDA
 *  изобилуют такими строками). */
bool isDirtyValue(const QString &v)
{
    static const QStringList bad = {
        QStringLiteral("Default string"), QStringLiteral("Default string "),
        QStringLiteral("Unknown"), QStringLiteral("Неизвестно"),
        QStringLiteral("None"), QStringLiteral("N/A"),
        QStringLiteral("Not Specified"), QStringLiteral("Not Present"),
        QStringLiteral("To be filled by O.E.M."),
        QStringLiteral("System Serial Number")
    };
    const QString t = v.trimmed();
    return t.isEmpty() || bad.contains(t, Qt::CaseInsensitive);
}

/** Модель из сводки часто с хвостом - (500 ГБ, PCI-E 3.0 x4);
 *  для дедупликации накопителей сравниваем без скобочного хвоста. */
QString cleanModel(const QString &m)
{
    const int p = m.indexOf(QLatin1String(" ("));
    return (p < 0 ? m : m.left(p)).trimmed();
}

/** Сетевые адаптеры отчёта AIDA - на вкладку Сеть карточки
 *  (обратная связь: единый стандарт IP - equipment.ip_address следует
 *  за первым интерфейсом). Слоты строки снимка сети: 0=модель,
 *  4=MAC, 7=IP. Повторный импорт не плодит дубли: ключ - имя + MAC,
 *  у существующего интерфейса освежается IP. IP-адрес карточки
 *  выставляет вызывающий через dbu::syncEquipmentIpAddress().
 *  Возвращает число добавленных интерфейсов, -1 - ошибка SQL. */
int writeNetInterfaces(QSqlDatabase &db, const QString &equipmentId,
                       const QStringList &rows)
{
    int added = 0;
    for (const QString &row : rows) {
        const QString name = rowItem(row, 0).trimmed();
        const QString mac = rowItem(row, 4).trimmed();
        const QString ip = rowItem(row, 7).trimmed();
        if (name.isEmpty() && mac.isEmpty() && ip.isEmpty())
            continue;
        DbQuery ex(db);
        ex.prepare(QStringLiteral(
            "SELECT id, COALESCE(ip_address, '') FROM network_interfaces "
            "WHERE equipment_id = ? AND COALESCE(name, '') = ? "
            "AND COALESCE(mac_address, '') = ? LIMIT 1"));
        ex.addBindValue(equipmentId);
        ex.addBindValue(name);
        ex.addBindValue(mac);
        if (!ex.exec()) {
            qWarning() << "AIDA: поиск интерфейса:" << ex.lastError().text();
            return -1;
        }
        if (ex.next()) {
            const QString id = ex.value(0).toString();
            if (ex.value(1).toString() != ip) {
                DbQuery up(db);
                up.prepare(QStringLiteral(
                    "UPDATE network_interfaces SET ip_address = ? WHERE id = ?"));
                up.addBindValue(ip.isEmpty() ? QVariant() : QVariant(ip));
                up.addBindValue(id);
                if (!up.exec()) {
                    qWarning() << "AIDA: обновление интерфейса:" << up.lastError().text();
                    return -1;
                }
            }
            continue;
        }
        DbQuery ins(db);
        ins.prepare(QStringLiteral(
            "INSERT INTO network_interfaces("
            "id, equipment_id, name, ip_address, mac_address, created_at) "
            "VALUES(?,?,?,?,?, CURRENT_TIMESTAMP)"));
        ins.addBindValue(dbu::uuid());
        ins.addBindValue(equipmentId);
        ins.addBindValue(name.isEmpty() ? QVariant() : QVariant(name));
        ins.addBindValue(ip.isEmpty() ? QVariant() : QVariant(ip));
        ins.addBindValue(mac.isEmpty() ? QVariant() : QVariant(mac));
        if (!ins.exec()) {
            qWarning() << "AIDA: добавление интерфейса:" << ins.lastError().text();
            return -1;
        }
        ++added;
    }
    return added;
}

/** Названия адаптеров сводки-Суммарная информация легко мусорят
 *  (legacy-фильтры MOD_EVEREST_LOAD). */
bool isDirtyNetName(const QString &n)
{
    const QString t = n.trimmed();
    if (t.isEmpty()) return true;
    if (t == QLatin1String("Bluetooth")) return true;
    if (t.startsWith(QLatin1String("NDIS"))) return true;
    if (t.startsWith(QLatin1String("Nove"))) return true;
    return false;
}

Snapshot buildSnapshot(const IniData &ini, const QString &sourceFile)
{
    Snapshot s;
    s.sourceFile = sourceFile;

    s.computerName = iniOrEmpty(ini, QStringLiteral("Имя компьютера"),
                                QStringLiteral("Имя NetBIOS|Имя компьютера"));
    s.netName = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                           QStringLiteral("Компьютер|Имя компьютера"));
    if (s.computerName.isEmpty())
        s.computerName = s.netName;

    s.os = iniOrEmpty(ini, QStringLiteral("Операционная система"),
                      QStringLiteral("Свойства операционной системы|Название ОС"));
    const QString sp = iniOrEmpty(ini, QStringLiteral("Операционная система"),
                                  QStringLiteral("Свойства операционной системы|Пакет обновления ОС"));
    if (!sp.isEmpty())
        s.os = s.os.isEmpty() ? sp : s.os + QLatin1Char(' ') + sp;

    s.model = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                         QStringLiteral("DMI|DMI система"));
    s.systemManufacturer =
        iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                   QStringLiteral("DMI|DMI производитель системы"));
    // DMI-группа как полноправный источник (отчёты без сводки):
    // продукт/производитель/серийник системы; заглушки отфильтрованы.
    if (isDirtyValue(s.model))
        s.model = iniOrEmpty(ini, QStringLiteral("DMI"),
                             QStringLiteral("Система|Свойства системы|Продукт"));
    if (isDirtyValue(s.model))
        s.model = iniOrEmpty(ini, QStringLiteral("DMI"),
                             QStringLiteral("Система|Свойства системы|Версия"));
    if (isDirtyValue(s.model))
        s.model.clear();
    if (isDirtyValue(s.systemManufacturer))
        s.systemManufacturer = iniOrEmpty(ini, QStringLiteral("DMI"),
            QStringLiteral("Система|Свойства системы|Производитель"));
    if (isDirtyValue(s.systemManufacturer))
        s.systemManufacturer.clear();
    s.serialNumber = iniOrEmpty(ini, QStringLiteral("DMI"),
                                QStringLiteral("Система|Свойства системы|Серийный номер"));
    if (isDirtyValue(s.serialNumber))
        s.serialNumber.clear();

    QString mbModel =
        iniOrEmpty(ini, QStringLiteral("Системная плата"),
                   QStringLiteral("Свойства системной платы|Системная плата"));
    QString mbChip =
        iniOrEmpty(ini, QStringLiteral("Чипсет"),
                   QStringLiteral("Свойства набора микросхем (чипсета)|Чипсет системной платы"));
    if (mbChip.isEmpty())
        mbChip = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                            QStringLiteral("Системная плата|Чипсет системной платы"));
    if (isDirtyValue(mbChip))
        mbChip = iniOrEmpty(ini, QStringLiteral("Системная плата"),
                            QStringLiteral("Физическая информация о системной плате|Чипсет системной платы"));
    if (isDirtyValue(mbChip))
        mbChip.clear();
    // Обратная связь: [Системная плата] Физическая информация… -
    // подписи редактора компонентов: spec1=Сокет, spec3=Форм-фактор,
    // spec4=Слоты памяти.
    QString mbCpuSockets =
        iniOrEmpty(ini, QStringLiteral("Системная плата"),
                   QStringLiteral("Физическая информация о системной плате|Разъёмы для ЦП"));
    if (isDirtyValue(mbCpuSockets))
        mbCpuSockets.clear();
    // 1 Socket AM4 - одиночный сокет: счётчик избыточен.
    if (mbCpuSockets.startsWith(QLatin1String("1 ")))
        mbCpuSockets = mbCpuSockets.mid(2).trimmed();
    QString mbForm =
        iniOrEmpty(ini, QStringLiteral("Системная плата"),
                   QStringLiteral("Физическая информация о системной плате|Форм-фактор"));
    if (isDirtyValue(mbForm))
        mbForm.clear();
    QString mbMemSlots =
        iniOrEmpty(ini, QStringLiteral("Системная плата"),
                   QStringLiteral("Физическая информация о системной плате|Разъёмы ОЗУ"));
    if (isDirtyValue(mbMemSlots))
        mbMemSlots.clear();
    QString mbSn = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                              QStringLiteral("DMI|DMI серийный номер системной платы"));
    if (isDirtyValue(mbSn))
        mbSn = iniOrEmpty(ini, QStringLiteral("Системная плата"),
                          QStringLiteral("Свойства системной платы|Серийный номер"));
    if (isDirtyValue(mbSn))
        mbSn = iniOrEmpty(ini, QStringLiteral("DMI"),
                          QStringLiteral("Системная плата|Свойства системной платы|Серийный номер"));
    if (isDirtyValue(mbSn))
        mbSn.clear();
    QString mbVendor = iniOrEmpty(ini, QStringLiteral("Системная плата"),
                                  QStringLiteral("Производитель системной платы|Фирма"));
    if (isDirtyValue(mbVendor))
        mbVendor = iniOrEmpty(ini, QStringLiteral("Системная плата"),
                              QStringLiteral("Свойства системной платы|Производитель"));
    if (isDirtyValue(mbVendor))
        mbVendor.clear();
    if (isDirtyValue(mbModel))
        mbModel = iniOrEmpty(ini, QStringLiteral("DMI"),
                             QStringLiteral("Системная плата|Свойства системной платы|Продукт"));
    if (isDirtyValue(mbModel))
        mbModel = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                             QStringLiteral("DMI|DMI системная плата"));
    if (isDirtyValue(mbModel))
        mbModel.clear();
    // spec1 = Разъёмы для ЦП, spec2 = чипсет (подпись Чипсет),
    // spec3 = форм-фактор, spec4 = слоты памяти.
    s.motherboard << mkRow(mbModel, mbCpuSockets, mbChip, mbForm,
                           mbMemSlots, mbSn, mbVendor);

    // Процессоры: [DMI] Процессоры{n}|Свойства процессора|...
    // Берём максимум полей DMI, КРОМЕ Ядра / Потоки (обратная связь
    // пользователя): производитель/версия/сокет/частоты/серийник.
    // Частота: Текущая, при пустой/заглушке - Максимальная
    // (орапи: Текущая частота=  МГц -> фолбэк).
    for (int i = 1; i <= 8; ++i) {
        const QString sec = QStringLiteral("DMI");
        const QString base =
            QStringLiteral("Процессоры%1|Свойства процессора|").arg(i);
        const QString model = iniOrEmpty(ini, sec, base + QStringLiteral("Версия"));
        if (model.isEmpty()) continue;
        const QString cpuVendor =
            iniOrEmpty(ini, sec, base + QStringLiteral("Производитель"));
        QString freq =
            iniOrEmpty(ini, sec, base + QStringLiteral("Текущая частота"));
        // МГц (orapi) - частота без числа: считаем пустой.
        bool hasDigit = false;
        for (const QChar ch : freq)
            if (ch.isDigit()) { hasDigit = true; break; }
        if (isDirtyValue(freq) || !hasDigit)
            freq = iniOrEmpty(ini, sec, base + QStringLiteral("Максимальная частота"));
        if (isDirtyValue(freq))
            freq.clear();
        QString cpuSn = iniOrEmpty(ini, sec, base + QStringLiteral("Серийный номер"));
        if (isDirtyValue(cpuSn))
            cpuSn.clear();
        s.cpus << mkRow(model, freq,
                        iniOrEmpty(ini, sec, base + QStringLiteral("Тип разъёма")),
                        QString(), QString(), cpuSn, cpuVendor);
    }
    QString cpuSocket;
    if (!s.cpus.isEmpty())
        cpuSocket = rowItem(s.cpus.first(), 2);
    else {
        const QString cpuType =
            iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                       QStringLiteral("Системная плата|Тип ЦП"));
        if (!cpuType.isEmpty())
            s.cpus << mkRow(cpuType);
    }
    s.socket = cpuSocket;

    // Память: SPD{n} (как getRAM: SPD-слоты). Обратная связь: помимо
    // размера/скорости берём Тип памяти -> spec3 (Тип) и
    // Тип модуля -> spec4 (Форм-фактор); варианты имени ключа
    // скорости: AIDA64 Скорость памяти, hw_revizor Скорость памяти
    // (номинал) / Текущая скорость (XMP/EXPO).
    bool hasSpd = false;
    for (int i = 1; i <= 10; ++i) {
        const QString sec = QStringLiteral("SPD");
        const QString base = QStringLiteral("SPD%1|Свойства модуля памяти|").arg(i);
        const QString size = iniOrEmpty(ini, sec, base + QStringLiteral("Размер модуля"));
        if (size.isEmpty()) continue;
        hasSpd = true;
        QString model = iniOrEmpty(ini, sec, base + QStringLiteral("Имя модуля"));
        QString vendor = iniOrEmpty(ini, sec, base + QStringLiteral("Производитель DRAM"));
        if (isDirtyValue(vendor))
            vendor = iniOrEmpty(ini, QStringLiteral("DMI"),
                                QStringLiteral("Устройства памяти%1|Свойства устройства памяти|Производитель").arg(i));
        if (isDirtyValue(vendor))
            vendor.clear();
        if (model.isEmpty())
            model = size;   // legacy: поле RAM = размер модуля
        QString speed = iniOrEmpty(ini, sec, base + QStringLiteral("Скорость памяти"));
        if (isDirtyValue(speed))
            speed = iniOrEmpty(ini, sec, base + QStringLiteral("Скорость памяти (номинал)"));
        if (isDirtyValue(speed))
            speed = iniOrEmpty(ini, sec, base + QStringLiteral("Текущая скорость (XMP/EXPO)"));
        if (isDirtyValue(speed))
            speed.clear();
        QString memType = iniOrEmpty(ini, sec, base + QStringLiteral("Тип памяти"));
        if (isDirtyValue(memType))
            memType.clear();
        QString memForm = iniOrEmpty(ini, sec, base + QStringLiteral("Тип модуля"));
        if (isDirtyValue(memForm))
            memForm.clear();
        QString sn = iniOrEmpty(ini, sec, base + QStringLiteral("Серийный номер"));
        if (isDirtyValue(sn))
            sn.clear();
        s.rams << mkRow(model, size, speed, memType, memForm, sn, vendor);
    }
    if (!hasSpd) {
        // Fallback: DMI Устройства памяти{n}
        for (int i = 1; i <= 10; ++i) {
            const QString base =
                QStringLiteral("Устройства памяти%1|Свойства устройства памяти|").arg(i);
            const QString size = iniOrEmpty(ini, QStringLiteral("DMI"),
                                            base + QStringLiteral("Размер"));
            if (size.isEmpty()) continue;
            QString vendor = iniOrEmpty(ini, QStringLiteral("DMI"),
                                        base + QStringLiteral("Производитель"));
            s.rams << mkRow(size, size,
                            iniOrEmpty(ini, QStringLiteral("DMI"), base + QStringLiteral("Скорость")),
                            QString(), QString(),
                            iniOrEmpty(ini, QStringLiteral("DMI"), base + QStringLiteral("Серийный номер")),
                            vendor);
        }
    }

    // Диски: [Хранение данных Windows] -> ATA{n} -> EIDE{n} -> сводка.
    // Обратная связь: Хранение данных Windows - максимум информации
    // об накопителях (основной источник в отчётах hw_revizor, где нет
    // секции ATA). Подписи редактора: spec1=Объём, ГБ,
    // spec2=Интерфейс. Строки, где кроме Описание драйвера нет ни
    // интерфейса, ни ёмкости, ни серийника, - контроллеры и мини-порты
    // (Standard SATA AHCI Controller, Xvdd SCSI Miniport в реальных
    // отчётах AIDA64) - не накопители, пропускаем; заглушки
    // (None, 0 ГБ) фильтруем.
    for (int i = 1; i <= 8; ++i) {
        const QString sec = QStringLiteral("Хранение данных Windows");
        const QString base =
            QStringLiteral("Хранение данных Windows%1|Свойства устройства|").arg(i);
        const QString model = iniOrEmpty(ini, sec, base + QStringLiteral("Описание драйвера"));
        if (isDirtyValue(model)) continue;
        QString cap = iniOrEmpty(ini, sec, base + QStringLiteral("Форматированная ёмкость"));
        if (isDirtyValue(cap) || cap == QLatin1String("0 ГБ"))
            cap.clear();
        QString iface = iniOrEmpty(ini, sec, base + QStringLiteral("Интерфейс"));
        if (isDirtyValue(iface))
            iface.clear();
        QString sn = iniOrEmpty(ini, sec, base + QStringLiteral("Серийный номер"));
        if (isDirtyValue(sn))
            sn.clear();
        if (iface.isEmpty() && cap.isEmpty() && sn.isEmpty())
            continue;
        s.storages << mkRow(model, cap, iface, QString(), QString(), sn, QString());
    }

    // ATA{n} (включая NVMe-подгруппы реальных AIDA64-отчётов) ->
    // EIDE{n} -> сводка Хранение данных|Дисковый накопитель{n}.
    for (int i = 1; i <= 8; ++i) {
        const QString sec = QStringLiteral("ATA");
        QString model = iniOrEmpty(ini, sec,
                                   QStringLiteral("ATA%1|Свойства устройства ATA|").arg(i)
                                       + QStringLiteral("ID модели"));
        QString sn = iniOrEmpty(ini, sec,
                                QStringLiteral("ATA%1|Свойства устройства ATA|").arg(i)
                                    + QStringLiteral("Серийный номер"));
        if (model.isEmpty()) {
            model = iniOrEmpty(ini, sec,
                               QStringLiteral("ATA%1|Свойства устройства NVMe|").arg(i)
                                   + QStringLiteral("ID модели"));
            sn = iniOrEmpty(ini, sec,
                            QStringLiteral("ATA%1|Свойства устройства NVMe|").arg(i)
                                + QStringLiteral("Серийный номер"));
        }
        QString size;
        QString iface;
        QString vendor;
        if (!model.isEmpty()) {
            // Подгруппы Физических данных различаются между версиями
            // AIDA64 и типом устройства (ATA / дисковый накопитель / SSD).
            const QStringList phys = {
                QStringLiteral("ATA%1|Физические данные устройства ATA|").arg(i),
                QStringLiteral("ATA%1|Физические данные дискового накопителя|").arg(i),
                QStringLiteral("ATA%1|Физические данные SSD|").arg(i)
            };
            for (const QString &p : phys) {
                if (size.isEmpty())
                    size = iniOrEmpty(ini, sec, p + QStringLiteral("Форматированная ёмкость"));
                if (iface.isEmpty())
                    iface = iniOrEmpty(ini, sec, p + QStringLiteral("Интерфейс"));
            }
            vendor = iniOrEmpty(ini, sec,
                                QStringLiteral("ATA%1|Производитель ATA-устройства|Фирма").arg(i));
            if (vendor.isEmpty())
                vendor = iniOrEmpty(ini, sec,
                                    QStringLiteral("ATA%1|Производитель устройства|Фирма").arg(i));
        } else {
            const QString eide = QStringLiteral("EIDE%1|").arg(i)
                + QStringLiteral("Физические данные устройства EIDE|Название жёсткого диска");
            model = iniOrEmpty(ini, QStringLiteral("EIDE"), eide);
            if (!model.isEmpty()) {
                size = iniOrEmpty(ini, QStringLiteral("EIDE"),
                                  QStringLiteral("EIDE%1|Физические данные устройства EIDE|").arg(i)
                                  + QStringLiteral("Форматированная ёмкость"));
                vendor = iniOrEmpty(ini, QStringLiteral("EIDE"),
                                    QStringLiteral("EIDE%1|Производитель EIDE-устройства|Фирма").arg(i));
            }
        }
        if (model.isEmpty()) {
            const QString sum = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                           QStringLiteral("Хранение данных|Дисковый накопитель%1").arg(i));
            // Заглушки сводки (None у hw_revizor) - не накопители.
            if (!isDirtyValue(sum)) {
                // Диск уже взят из Хранения данных Windows / ATA/EIDE?
                const QString cm = cleanModel(sum);
                bool covered = false;
                for (const QString &row : s.storages) {
                    if (cleanModel(rowItem(row, 0)).compare(cm, Qt::CaseInsensitive) == 0) {
                        covered = true;
                        break;
                    }
                }
                if (!covered)
                    model = sum;
            }
        }
        if (model.isEmpty()) continue;
        s.storages << mkRow(model, size, iface, QString(), QString(),
                            sn, vendor);
    }

    // Видео: [Графический процессор] -> Видео Windows{n} -> сводка.
    // Обратная связь: точная модель карты (Asus PH-GTX1650 Series
    // против NVIDIA GeForce GTX 1650 из Видео Windows), объём,
    // тип видеопамяти (Свойства шины памяти|Тип шины -> spec2
    // Тип памяти) и производитель чипа есть только в
    // [Графическом процессоре]; остальные разделы - фолбэк, когда
    // секции нет или она пуста (hw_revizor её не эмитит).
    for (int i = 1; i <= 3; ++i) {
        const QString sec = QStringLiteral("Графический процессор");
        const QString gp = QStringLiteral("Графический процессор%1|").arg(i);
        const QString model = iniOrEmpty(
            ini, sec, gp + QStringLiteral("Свойства графического процессора|Видеоадаптер"));
        if (model.isEmpty()) continue;
        const QString vram = iniOrEmpty(
            ini, sec, gp + QStringLiteral("Свойства графического процессора|Объем видеоОЗУ"));
        QString memType = iniOrEmpty(
            ini, sec, gp + QStringLiteral("Свойства шины памяти|Тип шины"));
        if (isDirtyValue(memType))
            memType.clear();
        const QString vendor = iniOrEmpty(
            ini, sec, gp + QStringLiteral("Производитель графического процессора|Фирма"));
        s.videos << mkRow(model, vram, memType, QString(), QString(),
                          QString(), vendor);
    }
    if (s.videos.isEmpty()) {
        for (int i = 1; i <= 3; ++i) {
            const QString sec = QStringLiteral("Видео Windows");
            const QString base = QStringLiteral("Видео Windows%1|Свойства видеоадаптера|").arg(i);
            QString model = iniOrEmpty(ini, sec, base + QStringLiteral("Описание устройства"));
            const QString vram = iniOrEmpty(ini, sec, base + QStringLiteral("Объем видеоОЗУ"));
            const QString vendor = iniOrEmpty(ini, sec,
                                              QStringLiteral("Видео Windows%1|Производитель видеоадаптера|Фирма").arg(i));
            if (model.isEmpty()) {
                model = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                   QStringLiteral("Дисплей|Видеоадаптер%1").arg(i));
            }
            if (!model.isEmpty())
                s.videos << mkRow(model, vram, QString(), QString(), QString(),
                                  QString(), vendor);
        }
    }

    // Аудио: Аудио PCI / PnP{n} -> сводка Мультимедиа|Звуковой адаптер{n}
    for (int i = 1; i <= 6; ++i) {
        const QString n = QStringLiteral("Аудио PCI / PnP");
        const QString name = iniOrEmpty(ini, n, n + QString::number(i));
        if (!name.isEmpty()) {
            s.sounds << mkRow(name);
            continue;
        }
        if (i == 1) {
            const QString alt = iniOrEmpty(ini, n, n);
            if (!alt.isEmpty()) {
                s.sounds << mkRow(alt);
                continue;
            }
        }
        const QString s2 = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                      QStringLiteral("Мультимедиа|Звуковой адаптер%1").arg(i));
        if (!s2.isEmpty()) {
            s.sounds << mkRow(s2);
            continue;
        }
        break;   // i-й ни в одной из веток - дальше искать некого
    }

    // Оптика: Оптические накопители{n} (фильтр Generic/NERO - как VB)
    for (int i = 1; i <= 4; ++i) {
        const QString sec = QStringLiteral("Оптические накопители");
        const QString pre = QStringLiteral("Оптические накопители%1|").arg(i);
        QString model = iniOrEmpty(ini, sec, pre + QStringLiteral("Свойства оптического накопителя|Описание устройства"));
        if (model.isEmpty())
            model = iniOrEmpty(ini, sec, QStringLiteral("Оптические накопители%1").arg(i));
        if (isDirtyOptical(model)) continue;
        s.opticals << mkRow(model,
                            QString(), QString(),
                            iniOrEmpty(ini, sec, pre + QStringLiteral("Свойства оптического накопителя|Скорость")),
                            QString(), QString(),
                            iniOrEmpty(ini, sec, pre + QStringLiteral("Производитель устройства|Фирма")));
    }
    for (int i = 1; i <= 2; ++i) {
        if (!s.opticals.isEmpty()) break;
        const QString alt = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                       QStringLiteral("Хранение данных|Оптический накопитель%1").arg(i));
        if (!alt.isEmpty() && !isDirtyOptical(alt))
            s.opticals << mkRow(alt);
    }

    // Сеть: Сеть Windows{n} (skip "PPP Adapter")
    for (int i = 1; i <= 4; ++i) {
        const QString sec = QStringLiteral("Сеть Windows");
        const QString pre = QStringLiteral("Сеть Windows%1|").arg(i);
        const QString model = iniOrEmpty(ini, sec, pre + QStringLiteral("Свойства сетевого адаптера|Сетевой адаптер"));
        if (model.isEmpty() || model == QLatin1String("PPP Adapter.")
            || model == QLatin1String("PPP Adapter"))
            continue;
        // Слоты сети: spec4 = MAC (подпись MAC), слот 7 = IP
        // (-> spec2 IP-адрес в редакторе компонентов).
        const QString netMac =
            iniOrEmpty(ini, sec, pre + QStringLiteral("Свойства сетевого адаптера|Аппаратный адрес"));
        // IP: разные варианты AIDA64 - IP / маска подсети (10.0.0.5/24,
        // актуальные отчёты), Адрес IP, IP адрес, legacy Маска IP /
        // Подсети (MOD_EVEREST_LOAD). Берём часть до слэша; чистая маска
        // (без  /  в legacy-поле) IP не признаётся.
        QString netIpRaw = iniOrEmpty(ini, sec,
            pre + QStringLiteral("Адреса сетевого адаптера|IP / маска подсети"));
        if (netIpRaw.isEmpty())
            netIpRaw = iniOrEmpty(ini, sec,
                pre + QStringLiteral("Адреса сетевого адаптера|Адрес IP"));
        if (netIpRaw.isEmpty())
            netIpRaw = iniOrEmpty(ini, sec,
                pre + QStringLiteral("Адреса сетевого адаптера|IP адрес"));
        QString netIp = netIpRaw.trimmed();
        if (netIp.isEmpty()) {
            const QString maskKey = iniOrEmpty(ini, sec,
                pre + QStringLiteral("Адреса сетевого адаптера|Маска IP / Подсети"))
                .trimmed();
            if (maskKey.contains(QLatin1Char('/')))
                netIp = maskKey.left(maskKey.indexOf(QLatin1Char('/'))).trimmed();
        }
        const int ipSlash = netIp.indexOf(QLatin1Char('/'));
        if (ipSlash > 0)
            netIp = netIp.left(ipSlash);
        netIp = netIp.trimmed();
        if (netIp.contains(QLatin1Char(' ')))
            netIp = netIp.section(QLatin1Char(' '), 0, 0).trimmed();
        const QString netVendor =
            iniOrEmpty(ini, sec, pre + QStringLiteral("Производитель сетевого адаптера|Фирма"));
        QString net = mkRow(model, QString(), QString(), QString(),
                            netMac, QString(), netVendor);
        if (!netIp.isEmpty())
            net += U + netIp;
        s.netAdapters << net;
    }
    // Fallback сводки: Сеть|Сетевой адаптер{n} (+ Первый адрес IP/MAC)
    for (int i = 1; i <= 3; ++i) {
        if (!s.netAdapters.isEmpty()) break;
        const QString n = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                     QStringLiteral("Сеть|Сетевой адаптер%1").arg(i));
        if (isDirtyNetName(n)) continue;
        s.netAdapters << mkRow(n);
        const QString ip = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                      QStringLiteral("Сеть|Первичный адрес IP"));
        const QString mac = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                       QStringLiteral("Сеть|Первичный адрес MAC"));
        QString first = s.netAdapters.takeFirst();
        first = mkRow(rowItem(first, 0), QString(), QString(), QString(),
                      mac, QString(), QString());
        if (!ip.isEmpty())
            first += U + ip;
        s.netAdapters.prepend(first);
    }

    // Монитор(ы): Монитор{n} -> Устройства Windows -> Дисплей|Монитор{n}.
    // Обратная связь: мониторов может быть больше одного (видеостены
    // в АСУТП - 4 и более) - берём ВСЕ Монитор{n}, не только первый.
    for (int i = 1; i <= 10; ++i) {
        const QString pre = QStringLiteral("Монитор%1|Свойства монитора|").arg(i);
        QString model = iniOrEmpty(ini, QStringLiteral("Монитор"), pre + QStringLiteral("Имя монитора"));
        QString sn = iniOrEmpty(ini, QStringLiteral("Монитор"), pre + QStringLiteral("Серийный номер"));
        QString type = iniOrEmpty(ini, QStringLiteral("Монитор"), pre + QStringLiteral("Тип монитора"));
        if (isDirtyValue(sn))
            sn.clear();
        if (isDirtyValue(type))
            type.clear();
        const QString vendor = iniOrEmpty(ini, QStringLiteral("Монитор"),
                                          QStringLiteral("Монитор%1|Производитель монитора|Фирма").arg(i));
        if (model == QStringLiteral("Модуль подключения монитора [NoDB]")) {
            model = iniOrEmpty(ini, QStringLiteral("Монитор"),
                               QStringLiteral("Монитор%1|Свойства монитора|ID монитора").arg(i));
        }
        if (!model.isEmpty()) {
            // Слоты монитора: spec3 = тип (подпись Тип матрицы).
            s.monitor << mkRow(model, QString(), QString(), type,
                               QString(), sn, vendor);
        }
    }
    if (s.monitor.isEmpty()) {
        const QStringList rows = {
            QStringLiteral("Мониторы1"), QStringLiteral("Monitors1"),
            QStringLiteral("Monitor1")
        };
        for (const QString &r : rows) {
            const QString m = iniOrEmpty(ini, QStringLiteral("Устройства Windows"),
                                         r + QStringLiteral("|Свойства устройства|Описание драйвера"));
            if (!m.isEmpty()) {
                s.monitor << mkRow(m);
                break;
            }
        }
    }
    if (s.monitor.isEmpty()) {
        // Видеостены: в сводке тоже нумерация Дисплей|Монитор{n}.
        for (int i = 1; i <= 10; ++i) {
            const QString m = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                         QStringLiteral("Дисплей|Монитор%1").arg(i));
            if (!m.isEmpty())
                s.monitor << mkRow(m);
        }
    }
    // Пустые строки не оставляем.
    s.monitor.erase(std::remove_if(s.monitor.begin(), s.monitor.end(),
                                   [](const QString &row) {
                                       return rowItem(row, 0).isEmpty();
                                   }),
                    s.monitor.end());

    s.keyboard = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                            QStringLiteral("Ввод|Клавиатура"));
    if (s.keyboard.isEmpty())
        s.keyboard = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                                QStringLiteral("Ввод|Клавиатура1"));
    s.mouse = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                         QStringLiteral("Ввод|Мышь"));
    if (s.mouse.isEmpty())
        s.mouse = iniOrEmpty(ini, QStringLiteral("Суммарная информация"),
                             QStringLiteral("Ввод|Мышь1"));

    // Установленные программы (MOD_EVEREST_LOAD:1032+): ключи
    // Установленные программы{N} в секции [Установленные программы],
    // атрибуты той же секции: <имя>|Версия/Publisher/Издатель/Дата.
    for (int n = 1; n <= 400; ++n) {
        QString name = iniOrEmpty(ini, QStringLiteral("Установленные программы"),
            QStringLiteral("Установленные программы%1").arg(n)).trimmed();
        if (name.isEmpty())
            continue;
        QString version = iniOrEmpty(ini, QStringLiteral("Установленные программы"),
                                     name + QStringLiteral("|Версия")).trimmed();
        QString publisher = iniOrEmpty(ini, QStringLiteral("Установленные программы"),
                                       name + QStringLiteral("|Publisher")).trimmed();
        if (publisher.isEmpty())
            publisher = iniOrEmpty(ini, QStringLiteral("Установленные программы"),
                                   name + QStringLiteral("|Издатель")).trimmed();
        // Legacy: имя Пакет<1.2.3> -> версия из угловых скобок.
        if (version.isEmpty() && name.contains(QLatin1Char('<'))
            && name.endsWith(QLatin1Char('>'))) {
            const int lt = name.indexOf(QLatin1Char('<'));
            version = name.mid(lt + 1, name.size() - lt - 2);
            name = name.left(lt).trimmed();
        }
        // Дата: <N/A>/пусто -> сегодня; 26.08.2026 … -> ISO.
        QString date = iniOrEmpty(ini, QStringLiteral("Установленные программы"),
                                  name + QStringLiteral("|Дата")).trimmed();
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        if (date.isEmpty() || date == QStringLiteral("<N/A>")) {
            date = today;
        } else {
            const QString head = date.split(QChar::fromLatin1(' ')).value(0);
            const QDate d = QDate::fromString(head, QStringLiteral("dd.MM.yyyy"));
            date = d.isValid() ? d.toString(Qt::ISODate) : today;
        }
        s.software << mkRow(name, version, publisher, date);
    }

    return s;
}

} // anonymous namespace

// ----------------------------------------------------------------
// API
// ----------------------------------------------------------------

Snapshot parse(const QString &path, QString &errOut)
{
    errOut.clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        errOut = QStringLiteral("не открыт: %1").arg(f.errorString());
        return Snapshot{};
    }
    const IniData ini = parseIni(decodeRaw(f.readAll()));
    f.close();
    if (ini.empty()) {
        errOut = QStringLiteral("пустой/нечитаемый ini: %1").arg(path);
        return Snapshot{};
    }
    return buildSnapshot(ini, QFileInfo(path).fileName());
}

// ----------------------------------------------------------------
// БД-хелперы apply/createFrom
// ----------------------------------------------------------------
namespace {

/** Тип по умолчанию для AIDA-импорта - АРМ (Рабочая станция).
 *  Отчёт AIDA собирается только с компьютера, поэтому любая
 *  импортированная карточка - рабочая станция (обратная связь
 *  пользователя). Разрешение: сначала сид-UUID словаря типов,
 *  затем имя (переименование/пересоздание типа пользователем);
 *  пусто - если типа нет вовсе. */
QString defaultArmTypeId(const QSqlDatabase &db)
{
    DbQuery q(db);
    q.exec(QStringLiteral(
        "SELECT id FROM equipment_types "
        "WHERE id = '00000000-0000-0000-0000-000000000001' "
        "   OR name = 'АРМ (Рабочая станция)' "
        "ORDER BY (name = 'АРМ (Рабочая станция)') DESC LIMIT 1"));
    return q.next() ? q.value(0).toString() : QString();
}

// ---------------------------------------------------------------------
// Этап 14Г: установленное ПО из AIDA. Слоты строки
// снимка software: 0=имя, 1=версия, 2=издатель, 3=дата (ISO).
// Дозапись без дублей (сравнение по имени ПО, NOCASE); идемпотентно.
// ---------------------------------------------------------------------
int writeSoftwareRows(const QSqlDatabase &db, const QStringList &rows,
                      const QString &equipmentId, QString *errOut)
{
    QSet<QString> existing;
    {
        DbQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT software_name FROM software_installations "
            "WHERE equipment_id = ?"));
        q.addBindValue(equipmentId);
        if (!q.exec()) {
            if (errOut)
                *errOut = QStringLiteral("чтение ПО: %1").arg(q.lastError().text());
            return -1;
        }
        while (q.next())
            existing << q.value(0).toString().toLower();
    }

    int inserted = 0;
    for (const QString &row : rows) {
        const QString name = rowItem(row, 0).trimmed();
        if (name.isEmpty())
            continue;
        if (existing.contains(name.toLower()))
            continue;

        // Каталог ПО - по имени (как BKO-импорт, findOrCreateSoftwareCatalog).
        QString catalogId;
        {
            DbQuery cq(db);
            cq.prepare(QStringLiteral(
                "SELECT id FROM software_catalog WHERE name=? COLLATE NOCASE LIMIT 1"));
            cq.addBindValue(name);
            if (cq.exec() && cq.next())
                catalogId = cq.value(0).toString();
        }
        if (catalogId.isEmpty()) {
            catalogId = dbu::uuid();
            DbQuery ci(db);
            ci.prepare(QStringLiteral(
                "INSERT INTO software_catalog(id, name, publisher) VALUES(?,?,?)"));
            ci.addBindValue(catalogId);
            ci.addBindValue(name);
            ci.addBindValue(rowItem(row, 2).trimmed().isEmpty()
                                ? QVariant() : QVariant(rowItem(row, 2).trimmed()));
            if (!ci.exec())
                catalogId.clear();
        }

        const QString publisher = rowItem(row, 2).trimmed();
        const QString date = rowItem(row, 3).trimmed();
        const QString version = rowItem(row, 1).trimmed();
        DbQuery ins(db);
        ins.prepare(QStringLiteral(
            "INSERT INTO software_installations("
            "id, equipment_id, software_id, software_name, publisher, "
            "install_date, notes, status) "
            "VALUES(?,?,?,?,?,?,?, 'installed')"));
        ins.addBindValue(dbu::uuid());
        ins.addBindValue(equipmentId);
        ins.addBindValue(catalogId.isEmpty() ? QVariant() : QVariant(catalogId));
        ins.addBindValue(name);
        ins.addBindValue(publisher.isEmpty() ? QVariant() : QVariant(publisher));
        ins.addBindValue(date.isEmpty() ? QVariant() : QVariant(date));
        // Версию из отчёта вида справочника ПО нет в installations -
        // храним в примечании (видно на вкладке ПО).
        ins.addBindValue(version.isEmpty()
                             ? QVariant() : QVariant(QStringLiteral("Версия: %1").arg(version)));
        if (!ins.exec()) {
            if (errOut)
                *errOut = QStringLiteral("INSERT ПО %1: %2")
                              .arg(name, ins.lastError().text());
            return -1;
        }
        existing << name.toLower();
        ++inserted;
    }
    return inserted;
}

QString findOrCreateManufacturer(const QSqlDatabase &db, const QString &name)
{
    const QString n = name.trimmed();
    if (n.isEmpty())
        return QString();
    DbQuery q(db);
    q.prepare(QStringLiteral("SELECT id FROM manufacturers WHERE name=? COLLATE NOCASE LIMIT 1"));
    q.addBindValue(n);
    if (q.exec() && q.next())
        return q.value(0).toString();
    const QString id = dbu::uuid();
    DbQuery ins(db);
    ins.prepare(QStringLiteral("INSERT INTO manufacturers(id, name) VALUES(?, ?)"));
    ins.addBindValue(id);
    ins.addBindValue(n);
    if (!ins.exec())
        return QString();
    return id;
}

} // anonymous namespace

ApplyResult apply(const Snapshot &snap, const QString &equipmentId)
{
    ApplyResult res;
    if (equipmentId.isEmpty()) {
        res.error = QStringLiteral("не указан equipment_id");
        return res;
    }
    if (!snap.computerName.isEmpty() || !snap.netName.isEmpty()
        || !snap.os.isEmpty() || !snap.model.isEmpty()
        || !snap.systemManufacturer.isEmpty() || !snap.serialNumber.isEmpty()
        || !snap.socket.isEmpty() || !snap.cpus.isEmpty() || !snap.rams.isEmpty()
        || !snap.storages.isEmpty() || !snap.videos.isEmpty()
        || !snap.opticals.isEmpty() || !snap.sounds.isEmpty()
        || !snap.netAdapters.isEmpty() || !snap.monitor.isEmpty()
        || !snap.keyboard.isEmpty() || !snap.mouse.isEmpty()
        || !snap.software.isEmpty()) {
        // содержимое есть - продолжаем
    } else {
        res.ok = true;      // skipped: пустой снимок не трогает БД
        return res;
    }

    QSqlDatabase db = DatabaseManager::instance().database();
    DbQuery sel(db);
    sel.prepare(QStringLiteral(
        "SELECT network_name, os, model, system_model, system_manufacturer, "
        "serial_number, socket, type_id, ip_address, mac_address FROM equipment "
        "WHERE id = ?"));
    sel.addBindValue(equipmentId);
    if (!sel.exec() || !sel.next()) {
        res.error = QStringLiteral("техника не найдена: %1").arg(equipmentId);
        return res;
    }
    const QSqlRecord card = sel.record();

    // card-значения для сравнения ("" для NULL)
    const auto v = [&card](int idx) {
        return card.isNull(idx) ? QString() : card.value(idx).toString();
    };

    if (!db.transaction()) {
        res.error = QStringLiteral("транзакция: %1").arg(db.lastError().text());
        return res;
    }
    QStringList sets;   // "col = ?"
    QVariantList binds;
    bool changed = false;

    // Карточка: имя/ОС/модель/производитель/сокет - при отличии;
    // SN - только если пусто (не затирать); MAC/IP - с адаптера 1.
    const QString name = snap.computerName.isEmpty() ? snap.netName : snap.computerName;
    struct CardField { const char *col; const QString &val; bool onlyIfEmpty; };
    const QVector<CardField> fields = {
        {"network_name", name, false},
        {"os", snap.os, false},
        {"model", snap.model, false},
        {"system_model", snap.model, false},
        {"system_manufacturer", snap.systemManufacturer, false},
        {"socket", snap.socket, false},
        {"serial_number", snap.serialNumber, true},
    };
    for (const CardField &f : fields) {
        if (f.val.isEmpty())
            continue;
        const QString old = v(card.indexOf(QLatin1String(f.col)));
        if (f.onlyIfEmpty && !old.isEmpty())
            continue;
        if (old == f.val)
            continue;
        sets << QStringLiteral("%1 = ?").arg(QLatin1String(f.col));
        binds << f.val;
        changed = true;
        ++res.updated;
    }
    if (!snap.netAdapters.isEmpty()) {
        const QString mac = rowItem(snap.netAdapters.first(), 4).trimmed();
        const QString ip = rowItem(snap.netAdapters.first(), 7).trimmed();
        if (!mac.isEmpty() && v(card.indexOf(QStringLiteral("mac_address"))) != mac) {
            sets << QStringLiteral("mac_address = ?");
            binds << mac;
            changed = true;
            ++res.updated;
        }
        if (!ip.isEmpty() && v(card.indexOf(QStringLiteral("ip_address"))) != ip) {
            sets << QStringLiteral("ip_address = ?");
            binds << ip;
            changed = true;
            ++res.updated;
        }
    }

    // Тип по умолчанию: карточка без типа получает АРМ (Рабочая
    // станция) (отчёт AIDA собирается только с компьютера);
    // заданный пользователем тип не затирается.
    if (card.isNull(card.indexOf(QStringLiteral("type_id")))) {
        const QString armId = defaultArmTypeId(db);
        if (!armId.isEmpty()) {
            sets << QStringLiteral("type_id = ?");
            binds << armId;
            changed = true;
            ++res.updated;
        }
    }

    // Применение карточных полей
    if (!sets.isEmpty()) {
        DbQuery up(db);
        up.prepare(QStringLiteral("UPDATE equipment SET %1 WHERE id = ?")
                       .arg(sets.join(QStringLiteral(", "))));
        for (const QVariant &bv : binds)
            up.addBindValue(bv);
        up.addBindValue(equipmentId);
        if (!up.exec()) {
            res.error = QStringLiteral("UPDATE equipment: %1")
                            .arg(up.lastError().text());
            db.rollback();
            return res;
        }
    }

    // ----------------------------------------------------------------
    // Компоненты. Слоты строки снимка (mkRow): 0=model, 1=spec1,
    // 2=spec2, 3=spec3, 4=spec4, 5=serial, 6=vendor, 7=IP (только
    // network -> spec2 IP-адрес). Наполнение spec1..4 согласовано с
    // подписями полей редактора (componenttypes.h).
    // Позиция i снимка ↔ i-я строка типа в БД (по position, created_at):
    // модель/spec обновляются при отличии, SN строки не затирается;
    // недостающие позиции - INSERT (повторный apply дубликатов не создаёт).
    // ----------------------------------------------------------------
    struct CompPlan { const char *type; QStringList rows; };
    QVector<CompPlan> plans;
    plans << CompPlan{"cpu", snap.cpus}
          << CompPlan{"motherboard", snap.motherboard}
          << CompPlan{"ram", snap.rams}
          << CompPlan{"storage", snap.storages}
          << CompPlan{"gpu", snap.videos}
          << CompPlan{"sound", snap.sounds}
          << CompPlan{"optical", snap.opticals}
          << CompPlan{"network", snap.netAdapters}
          << CompPlan{"monitor", snap.monitor}
          << CompPlan{"keyboard", snap.keyboard.isEmpty()
                     ? QStringList() : QStringList{mkRow(snap.keyboard)}}
          << CompPlan{"mouse", snap.mouse.isEmpty()
                     ? QStringList() : QStringList{mkRow(snap.mouse)}};

    for (const CompPlan &plan : plans) {
        if (plan.rows.isEmpty())
            continue;

        DbQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT id, model, spec1, spec2, spec3, spec4, serial_number, "
            "manufacturer_id FROM equipment_components "
            "WHERE equipment_id = ? "
            "AND component_type = ? ORDER BY position, created_at"));
        q.addBindValue(equipmentId);
        q.addBindValue(QLatin1String(plan.type));
        if (!q.exec()) {
            res.error = QStringLiteral("чтение компонентов %1: %2")
                            .arg(QLatin1String(plan.type), q.lastError().text());
            db.rollback();
            return res;
        }
        QStringList exIds, exModels, exSpec1, exSpec2, exSpec3, exSpec4, exSn,
            exMan;
        while (q.next()) {
            exIds << q.value(0).toString();
            exModels << q.value(1).toString();
            exSpec1 << q.value(2).toString();
            exSpec2 << q.value(3).toString();
            exSpec3 << q.value(4).toString();
            exSpec4 << q.value(5).toString();
            exSn << q.value(6).toString();
            exMan << q.value(7).toString();
        }

        for (int i = 0, n = plan.rows.size(); i < n; ++i) {
            const bool isNetwork = plan.type == QLatin1String("network");
            const QString row = plan.rows.at(i);
            const QString model = rowItem(row, 0).trimmed();
            const QString spec1 = rowItem(row, 1).trimmed();
            const QString spec2 = rowItem(row, 2).trimmed();
            const QString spec3 = rowItem(row, 3).trimmed();
            const QString spec4 = rowItem(row, 4).trimmed();
            const QString sn = rowItem(row, 5).trimmed();
            const QString vendor = rowItem(row, 6).trimmed();
            const QString netIp = isNetwork ? rowItem(row, 7).trimmed() : QString();
            // Обратная связь: IP сетевого адаптера хранится в spec2
            // (IP-адрес в редакторе компонентов), а не в notes.
            // Эффективный spec2 для сети - IP из слота 7 снимка.
            const QString effSpec2 = isNetwork && !netIp.isEmpty()
                ? netIp : spec2;
            if (model.isEmpty() && effSpec2.isEmpty() && spec1.isEmpty()
                && spec3.isEmpty() && spec4.isEmpty() && sn.isEmpty()) {
                ++res.skipped;   // пустая позиция снимка
                continue;
            }

            if (i >= exIds.size()) {
                // Слот свободен -> INSERT недостающей позиции.
                // Слоты снимка: 0=model, 1..4=spec1..4, 5=serial, 6=vendor,
                // 7=IP (только network -> spec2 IP-адрес).
                const QString cid = dbu::uuid();
                DbQuery ins(db);
                ins.prepare(QStringLiteral(
                    "INSERT INTO equipment_components("
                    "id, equipment_id, component_type, model, serial_number, "
                    "position, spec1, spec2, spec3, spec4, manufacturer_id, "
                    "status) "
                    "VALUES(?,?,?,?,?,?,?,?,?,?,?, 'installed')"));
                ins.addBindValue(cid);
                ins.addBindValue(equipmentId);
                ins.addBindValue(QLatin1String(plan.type));
                ins.addBindValue(model.isEmpty() ? QVariant() : QVariant(model));
                ins.addBindValue(sn.isEmpty() ? QVariant() : QVariant(sn));
                ins.addBindValue(i + 1);
                ins.addBindValue(spec1.isEmpty() ? QVariant() : QVariant(spec1));
                ins.addBindValue(effSpec2.isEmpty() ? QVariant() : QVariant(effSpec2));
                ins.addBindValue(spec3.isEmpty() ? QVariant() : QVariant(spec3));
                ins.addBindValue(spec4.isEmpty() ? QVariant() : QVariant(spec4));
                ins.addBindValue(findOrCreateManufacturer(db, vendor));
                if (!ins.exec()) {
                    res.error = QStringLiteral("INSERT компоненты %1: %2")
                                    .arg(QLatin1String(plan.type),
                                         ins.lastError().text());
                    db.rollback();
                    return res;
                }
                ++res.inserted;
                changed = true;
                continue;
            }

            // Обновление существующей строки позиции i: изменяем только
            // поля, где снимок что-то даёт; снятое пустое НЕ затирает.
            QString oldModel = exModels.at(i);
            QString oldSpec1 = exSpec1.at(i);
            QString oldSpec2 = exSpec2.at(i);
            QString oldSpec3 = exSpec3.at(i);
            QString oldSpec4 = exSpec4.at(i);
            QString oldSn = exSn.at(i);
            QString oldMan = exMan.at(i);
            QString manId = vendor.isEmpty() ? oldMan
                                             : findOrCreateManufacturer(db, vendor);
            if (manId == oldMan && model == oldModel && spec1 == oldSpec1
                && effSpec2 == oldSpec2 && spec3 == oldSpec3 && spec4 == oldSpec4
                && (sn.isEmpty() || !oldSn.isEmpty()))
                continue;    // идентично - изменений нет

            QStringList cSets;
            QVariantList cBinds;
            if (!model.isEmpty() && model != oldModel) {
                cSets << QStringLiteral("model = ?");
                cBinds << model;
            }
            if (!spec1.isEmpty() && spec1 != oldSpec1) {
                cSets << QStringLiteral("spec1 = ?");
                cBinds << spec1;
            }
            if (!effSpec2.isEmpty() && effSpec2 != oldSpec2) {
                cSets << QStringLiteral("spec2 = ?");
                cBinds << effSpec2;
            }
            if (!spec3.isEmpty() && spec3 != oldSpec3) {
                cSets << QStringLiteral("spec3 = ?");
                cBinds << spec3;
            }
            if (!spec4.isEmpty() && spec4 != oldSpec4) {
                cSets << QStringLiteral("spec4 = ?");
                cBinds << spec4;
            }
            if (!vendor.isEmpty() && manId != oldMan) {
                cSets << QStringLiteral("manufacturer_id = ?");
                cBinds << manId;
            }
            // SN - только если у строки ещё нет серийника
            if (!sn.isEmpty() && oldSn.isEmpty()) {
                cSets << QStringLiteral("serial_number = ?");
                cBinds << sn;
            }
            // IP сетевого адаптера больше не пишется в notes: он хранится
            // в spec2 (IP-адрес) и обновляется веткой spec2 выше
            // (смена IP тоже доезжает - effSpec2 участвует в сравнении).
            if (cSets.isEmpty()) {
                ++res.skipped;   // всё совпадает
                continue;
            }

            DbQuery up(db);
            up.prepare(QStringLiteral(
                "UPDATE equipment_components SET %1 WHERE id = ?")
                .arg(cSets.join(QStringLiteral(", "))));
            for (const QVariant &bv : cBinds)
                up.addBindValue(bv);
            up.addBindValue(exIds.at(i));
            if (!up.exec()) {
                res.error = QStringLiteral("UPDATE компоненты %1: %2")
                                .arg(QLatin1String(plan.type),
                                     up.lastError().text());
                db.rollback();
                return res;
            }
            ++res.updated;
            changed = true;
        }
    }

    // Сеть: адаптеры отчёта - на вкладку Сеть; единый стандарт IP -
    // карточка следует за первым настроенным интерфейсом.
    if (!snap.netAdapters.isEmpty()) {
        if (writeNetInterfaces(db, equipmentId, snap.netAdapters) < 0) {
            res.error = QStringLiteral("сетевые интерфейсы: ошибка записи");
            db.rollback();
            return res;
        }
        dbu::syncEquipmentIpAddress(equipmentId);
    }

    // Этап 14Г (баг №2): установленные программы - дозапись без дублей.
    if (!snap.software.isEmpty()) {
        QString swErr;
        const int soft = writeSoftwareRows(db, snap.software, equipmentId, &swErr);
        if (soft < 0) {
            res.error = swErr;
            db.rollback();
            return res;
        }
        if (soft > 0) {
            res.softwareInserted = soft;
            changed = true;
        }
    }

    if (!changed) {
        db.rollback();   // только чтение - никаких note/log
        res.ok = true;
        return res;
    }

    // updated_at карточки
    {
        DbQuery touch(db);
        touch.prepare(QStringLiteral(
            "UPDATE equipment SET updated_at = ? WHERE id = ?"));
        touch.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
        touch.addBindValue(equipmentId);
        touch.exec();
    }

    // note Обновлено из AIDA (<файл>) - авторская строка импорта
    {
        DbQuery note(db);
        note.prepare(QStringLiteral(
            "INSERT INTO notes(id, equipment_id, date, author, text) "
            "VALUES(?,?,?,?,?)"));
        note.addBindValue(dbu::uuid());
        note.addBindValue(equipmentId);
        note.addBindValue(QDate::currentDate().toString(Qt::ISODate));
        note.addBindValue(QStringLiteral("AIDA"));
        note.addBindValue(QStringLiteral("Обновлено из AIDA (%1)")
                              .arg(snap.sourceFile.isEmpty()
                                       ? QStringLiteral("файл")
                                       : snap.sourceFile));
        if (!note.exec()) {
            res.error = QStringLiteral("INSERT note: %1")
                            .arg(note.lastError().text());
            db.rollback();
            return res;
        }
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("aida_update"), QStringLiteral("equipment"), equipmentId,
        QStringLiteral("файл: %1, обновл.; %2, вставл. %3; ПО: %4")
            .arg(snap.sourceFile).arg(res.updated).arg(res.inserted)
            .arg(res.softwareInserted));

    db.commit();
    res.ok = true;
    res.changed = true;
    return res;
}

CreateResult createFrom(const Snapshot &snap, const QString &locationId)
{
    CreateResult res;
    QSqlDatabase db = DatabaseManager::instance().database();
    QString name = snap.computerName.isEmpty() ? snap.netName
                                               : snap.computerName;
    if (name.isEmpty() && snap.cpus.isEmpty() && snap.rams.isEmpty()
        && snap.software.isEmpty()) {
        res.error = QStringLiteral("снимок пуст - создание отклонено");
        return res;
    }
    if (name.isEmpty())
        name = QStringLiteral("NoName");    // как legacy txtSNAME
    if (!db.transaction()) {
        res.error = QStringLiteral("транзакция: %1").arg(db.lastError().text());
        return res;
    }

    const QString id = dbu::uuid();
    const QString armId = defaultArmTypeId(db);
    DbQuery ins(db);
    ins.prepare(QStringLiteral(
        "INSERT INTO equipment(id, type_id, category, legacy_type_tag, model, "
        "system_model, system_manufacturer, network_name, alias, os, socket, "
        "serial_number, ip_address, mac_address, location_id) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    ins.addBindValue(id);
    ins.addBindValue(armId.isEmpty() ? QVariant() : QVariant(armId));
    ins.addBindValue(QStringLiteral("pc"));          // category pc
    ins.addBindValue(QStringLiteral("PC"));          // legacy TipTehn
    ins.addBindValue(snap.model.isEmpty() ? QVariant() : QVariant(snap.model));
    ins.addBindValue(snap.model.isEmpty() ? QVariant() : QVariant(snap.model));
    ins.addBindValue(snap.systemManufacturer.isEmpty()
                         ? QVariant() : QVariant(snap.systemManufacturer));
    ins.addBindValue(name);
    ins.addBindValue(name);                          // alias = PSEVDONIM
    ins.addBindValue(snap.os.isEmpty() ? QVariant() : QVariant(snap.os));
    ins.addBindValue(snap.socket.isEmpty() ? QVariant() : QVariant(snap.socket));
    ins.addBindValue(snap.serialNumber.isEmpty()
                         ? QVariant() : QVariant(snap.serialNumber));
    const QString ip = snap.netAdapters.isEmpty()
                           ? QString() : rowItem(snap.netAdapters.first(), 7);
    const QString mac = snap.netAdapters.isEmpty()
                            ? QString() : rowItem(snap.netAdapters.first(), 4);
    ins.addBindValue(ip.isEmpty() ? QVariant() : QVariant(ip));
    ins.addBindValue(mac.isEmpty() ? QVariant() : QVariant(mac));
    ins.addBindValue(locationId.isEmpty() ? QVariant() : QVariant(locationId));
    if (!ins.exec()) {
        res.error = QStringLiteral("INSERT equipment: %1")
                        .arg(ins.lastError().text());
        db.rollback();
        return res;
    }

    // Сеть: адаптеры отчёта - на вкладку Сеть (IP/MAC первого
    // адаптера уже записаны в карточку INSERT-ом выше).
    if (!snap.netAdapters.isEmpty()
        && writeNetInterfaces(db, id, snap.netAdapters) < 0) {
        res.error = QStringLiteral("сетевые интерфейсы: ошибка записи");
        db.rollback();
        return res;
    }

    const auto addComp = [&](const char *type, const QString &row, int pos) {
        const QString model = rowItem(row, 0).trimmed();
        const QString spec1 = rowItem(row, 1).trimmed();
        const QString spec2 = rowItem(row, 2).trimmed();
        const QString spec3 = rowItem(row, 3).trimmed();
        const QString spec4 = rowItem(row, 4).trimmed();
        const QString sn = rowItem(row, 5).trimmed();
        const QString vendor = rowItem(row, 6).trimmed();
        const bool isNetwork = QLatin1String("network") == type;
        const QString netIp = isNetwork ? rowItem(row, 7).trimmed() : QString();
        // Обратная связь: IP сетевого адаптера хранится в spec2
        // (IP-адрес в редакторе компонентов), а не в notes.
        const QString effSpec2 = isNetwork && !netIp.isEmpty()
            ? netIp : spec2;
        if (model.isEmpty() && effSpec2.isEmpty() && spec1.isEmpty()
            && spec3.isEmpty() && spec4.isEmpty() && sn.isEmpty())
            return;
        DbQuery c(db);
        c.prepare(QStringLiteral(
            "INSERT INTO equipment_components("
            "id, equipment_id, component_type, model, serial_number, position, "
            "spec1, spec2, spec3, spec4, manufacturer_id, status) "
            "VALUES(?,?,?,?,?,?,?,?,?,?,?, 'installed')"));
        c.addBindValue(dbu::uuid());
        c.addBindValue(id);
        c.addBindValue(QLatin1String(type));
        c.addBindValue(model.isEmpty() ? QVariant() : QVariant(model));
        c.addBindValue(sn.isEmpty() ? QVariant() : QVariant(sn));
        c.addBindValue(pos);
        c.addBindValue(spec1.isEmpty() ? QVariant() : QVariant(spec1));
        c.addBindValue(effSpec2.isEmpty() ? QVariant() : QVariant(effSpec2));
        c.addBindValue(spec3.isEmpty() ? QVariant() : QVariant(spec3));
        c.addBindValue(spec4.isEmpty() ? QVariant() : QVariant(spec4));
        c.addBindValue(findOrCreateManufacturer(db, vendor));
        if (c.exec())
            ++res.components;
    };
    for (int i = 0; i < snap.cpus.size(); ++i)
        addComp("cpu", snap.cpus.at(i), i + 1);
    for (int i = 0; i < snap.motherboard.size(); ++i)
        addComp("motherboard", snap.motherboard.at(i), i + 1);
    for (int i = 0; i < snap.rams.size(); ++i)
        addComp("ram", snap.rams.at(i), i + 1);
    for (int i = 0; i < snap.storages.size(); ++i)
        addComp("storage", snap.storages.at(i), i + 1);
    for (int i = 0; i < snap.videos.size(); ++i)
        addComp("gpu", snap.videos.at(i), i + 1);
    for (int i = 0; i < snap.sounds.size(); ++i)
        addComp("sound", snap.sounds.at(i), i + 1);
    for (int i = 0; i < snap.opticals.size(); ++i)
        addComp("optical", snap.opticals.at(i), i + 1);
    for (int i = 0; i < snap.netAdapters.size(); ++i)
        addComp("network", snap.netAdapters.at(i), i + 1);
    for (int i = 0; i < snap.monitor.size(); ++i)
        addComp("monitor", snap.monitor.at(i), i + 1);
    if (!snap.keyboard.isEmpty())
        addComp("keyboard", mkRow(snap.keyboard), 1);
    if (!snap.mouse.isEmpty())
        addComp("mouse", mkRow(snap.mouse), 1);

    // Этап 14Г (баг №2): установленное ПО из отчёта.
    if (!snap.software.isEmpty()) {
        QString swErr;
        res.software = writeSoftwareRows(db, snap.software, id, &swErr);
        if (res.software < 0) {
            res.error = swErr;
            db.rollback();
            return res;
        }
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("aida_import"), QStringLiteral("equipment"), id,
        QStringLiteral("создано из отчёта: %1, компонентов: %2, ПО: %3")
            .arg(snap.sourceFile).arg(res.components).arg(res.software));

    db.commit();
    res.equipmentId = id;
    res.ok = true;
    return res;
}

} // namespace AidaImport
