#ifndef DB_UTILS_H
#define DB_UTILS_H

// Небольшие header-only помощники для модулей, работающих с БД.

#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QString>
#include <QStringList>
#include <QComboBox>
#include <QMessageBox>
#include <QWidget>
#include <QDate>
#include <QDateTime>
#include <QUuid>
#include "database/databasemanager.h"
#include "database/dbquery.h"

namespace dbu {

inline QString uuid() { return DatabaseManager::generateUuid(); }

inline QString nowIso() { return QDateTime::currentDateTime().toString(Qt::ISODate); }

inline QString todayIso() { return QDate::currentDate().toString(Qt::ISODate); }

/** Выполнить SELECT с параметрами; возвращает готовый DbQuery. */
inline DbQuery select(const QString& sql, const QVariantList& bindings = {})
{
    DbQuery query = DatabaseManager::instance().exec(sql, bindings);
    if (query.lastError().isValid())
        qWarning() << "dbu::select error:" << query.lastError().text() << "\n" << sql;
    return query;
}

/** Выполнить INSERT/UPDATE/DELETE с параметрами. */
inline bool execute(const QString& sql, const QVariantList& bindings = {})
{
    DbQuery query = DatabaseManager::instance().exec(sql, bindings);
    if (query.lastError().isValid()) {
        qWarning() << "dbu::execute error:" << query.lastError().text() << "\n" << sql;
        return false;
    }
    return true;
}

/** Вернуть одиночное скалярное значение. */
inline QVariant scalar(const QString& sql, const QVariantList& bindings = {})
{
    DbQuery q = select(sql, bindings);
    if (q.next())
        return q.value(0);
    return QVariant();
}

/** Заполнить комбобокс значениями id/name. Пустой пункт добавляется при addEmpty. */
inline void fillCombo(QComboBox* combo, const QString& sql,
                      const QVariantList& bindings = {},
                      const QString& emptyText = QString())
{
    if (!combo) return;
    combo->clear();
    if (!emptyText.isNull())
        combo->addItem(emptyText, QString());
    DbQuery q = select(sql, bindings);
    while (q.next())
        combo->addItem(q.value(1).toString(), q.value(0));
}

inline void showError(QWidget* parent, const QString& message)
{
    QMessageBox::critical(parent, QStringLiteral("Ошибка"), message);
}

/** Колонка порядка ввода сетевых интерфейсов: в SQLite - rowid
 *  (порядок вставки, даже если created_at совпал до секунды),
 *  в MySQL rowid отсутствует - остаётся id. */
inline QString interfaceInsertOrder()
{
    const QString driver = DatabaseManager::instance().database().driverName();
    return driver == QLatin1String("QMYSQL") ? QStringLiteral("id")
                                             : QStringLiteral("rowid");
}

/** Единый стандарт IP (обратная связь пользователя): equipment.ip_address
 *  у ВСЕХ устройств = адрес первого введённого сетевого интерфейса
 *  вкладки Сеть (порядок ввода: created_at, затем rowid). Первый
 *  интерфейс без адреса пропускается - берётся первый настроенный.
 *  Интерфейсов нет (или ни у одного нет IP) -> колонка очищается:
 *  вкладка Сеть - источник истины после любого изменения.
 *  Не вызывать при простом открытии карточки - только после
 *  добавления/правки/удаления интерфейса, импорта или миграции. */
inline bool syncEquipmentIpAddress(const QString& equipmentId)
{
    if (equipmentId.isEmpty())
        return false;
    const QVariant ip = scalar(
        QStringLiteral("SELECT ip_address FROM network_interfaces "
                       "WHERE equipment_id = ? "
                       "AND COALESCE(TRIM(ip_address), '') <> '' "
                       "ORDER BY created_at, %1 LIMIT 1")
            .arg(interfaceInsertOrder()),
        {equipmentId});
    const QString value = ip.isValid() ? ip.toString().trimmed() : QString();
    return execute(QStringLiteral("UPDATE equipment SET ip_address = ? WHERE id = ?"),
                   {value.isEmpty() ? QVariant() : QVariant(value), equipmentId});
}

/** Строгий IPv4 (SNMP-стек работает только с IPv4): четыре десятичных
 *  октета 0..255 без пробелов и лишних символов. */
inline bool isIpv4Address(const QString& ip)
{
    const QStringList parts = ip.trimmed().split(QLatin1Char('.'));
    if (parts.size() != 4)
        return false;
    for (const QString& part : parts) {
        if (part.isEmpty() || part.size() > 3)
            return false;
        bool ok = false;
        const int value = part.toInt(&ok);
        if (!ok || value < 0 || value > 255)
            return false;
    }
    return true;
}

/** Все IPv4-адреса устройства для SNMP-опроса: сначала адреса сетевых
 *  интерфейсов вкладки Сеть (порядок ввода), затем legacy-значение
 *  equipment.ip_address, если его нет среди интерфейсов. Пустые адреса,
 *  IPv6 и дубликаты пропускаются. У коммутатора ядра адресов может быть
 *  несколько (по VLAN) - опрос перебирает их до первого ответившего. */
inline QStringList equipmentSnmpIps(const QString& equipmentId)
{
    QStringList ips;
    if (equipmentId.isEmpty())
        return ips;

    const auto add = [&ips](const QString& raw) {
        const QString ip = raw.trimmed();
        if (isIpv4Address(ip) && !ips.contains(ip))
            ips << ip;
    };

    DbQuery q = select(
        QStringLiteral("SELECT ip_address FROM network_interfaces "
                       "WHERE equipment_id = ? "
                       "AND COALESCE(TRIM(ip_address), '') <> '' "
                       "ORDER BY created_at, %1")
            .arg(interfaceInsertOrder()),
        {equipmentId});
    while (q.next())
        add(q.value(0).toString());

    // Legacy-совместимость: старые карточки могли иметь только
    // equipment.ip_address, без строк в network_interfaces.
    add(scalar(QStringLiteral("SELECT ip_address FROM equipment WHERE id = ?"),
               {equipmentId}).toString());

    return ips;
}

} // namespace dbu

#endif // DB_UTILS_H
