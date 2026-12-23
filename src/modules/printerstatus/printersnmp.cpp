#include "printersnmp.h"

#include "modules/netscan/networkscanner.h"

#include <QHash>
#include <QMap>
#include <QStringList>

#include <algorithm>

namespace {

const QString kSuppliesRoot = QStringLiteral("1.3.6.1.2.1.43.11.1.1");
const QString kPageCounterRoot = QStringLiteral("1.3.6.1.2.1.43.10.2.1.4");
const QString kSysDescrOid = QStringLiteral("1.3.6.1.2.1.1.1.0");

bool numericIndexLess(const QString &left, const QString &right)
{
    const QStringList a = left.split(QLatin1Char('.'));
    const QStringList b = right.split(QLatin1Char('.'));
    const int n = qMin(a.size(), b.size());
    for (int i = 0; i < n; ++i) {
        bool okA = false;
        bool okB = false;
        const qlonglong va = a.at(i).toLongLong(&okA);
        const qlonglong vb = b.at(i).toLongLong(&okB);
        if (okA && okB && va != vb)
            return va < vb;
        const int cmp = QString::compare(a.at(i), b.at(i));
        if (cmp != 0)
            return cmp < 0;
    }
    return a.size() < b.size();
}

QString indexSuffix(const QString &oid, const QString &root)
{
    if (!oid.startsWith(root + QLatin1Char('.')))
        return QString();
    return oid.mid(root.size() + 1);
}

} // namespace

PrinterPollResult PrinterSnmp::poll(const QString &ip, const QString &community,
                                    int timeoutMs, quint16 port,
                                    const std::atomic_bool *cancelled,
                                    const QVector<PrinterOidRule> &customOids)
{
    PrinterPollResult result;
    result.target = ip.trimmed();
    if (result.target.isEmpty()) {
        result.error = QStringLiteral("Не задан IP-адрес устройства.");
        return result;
    }
    if (cancelled && cancelled->load()) {
        result.error = QStringLiteral("Опрос отменён.");
        return result;
    }

    const QString comm = community.trimmed().isEmpty()
        ? QStringLiteral("public") : community.trimmed();

    // Пользовательские правила: нормализуем OID и отбрасываем выключенные.
    // Правила расходников полностью заменяют стандартный обход Printer MIB;
    // правило счётчика страниц можно использовать и со стандартным обходом.
    QVector<PrinterOidRule> rules;
    for (PrinterOidRule rule : customOids) {
        if (!rule.enabled)
            continue;
        const QString oid = normalizeOid(rule.oid);
        if (oid.isEmpty())
            continue;
        rule.oid = oid;
        rule.maxOid = normalizeOid(rule.maxOid);
        if (rule.role.isEmpty())
            rule.role = QStringLiteral("supply");
        if (rule.unit != QLatin1String("absolute"))
            rule.unit = QStringLiteral("percent");
        rule.label = rule.label.trimmed();
        rules.append(rule);
    }

    const PrinterOidRule *pageRule = nullptr;
    QVector<PrinterOidRule> supplyRules;
    for (const PrinterOidRule &rule : rules) {
        if (rule.role == QLatin1String("page_counter")) {
            if (!pageRule)
                pageRule = &rule;
        } else {
            supplyRules.append(rule);
        }
    }

    auto readPageCounter = [&](const QHash<QString, QString> &values) {
        if (!pageRule)
            return;
        bool ok = false;
        const qint64 value = values.value(pageRule->oid).trimmed()
                                 .toLongLong(&ok);
        if (ok && value >= 0)
            result.pageCounter = value;
    };

    if (!supplyRules.isEmpty()) {
        QStringList oids;
        for (const PrinterOidRule &rule : supplyRules) {
            oids << rule.oid;
            if (!rule.maxOid.isEmpty())
                oids << rule.maxOid;
        }
        if (pageRule)
            oids << pageRule->oid;
        oids.removeDuplicates();

        QHash<QString, QString> values;
        NetworkScanner::snmpGet(ip, comm, oids, timeoutMs, &values,
                                port, cancelled);

        // Часть агентов отвечает только на один varbind в запросе (и
        // некоторые прошивки так себя ведут). Недостающие OID добираем
        // поштучно; если не ответил даже первый - считаем опрос неудачным.
        for (const QString &oid : oids) {
            if (values.contains(oid) && !values.value(oid).isEmpty())
                continue;
            QHash<QString, QString> one;
            if (!NetworkScanner::snmpGet(ip, comm, { oid }, timeoutMs, &one,
                                         port, cancelled)) {
                if (values.isEmpty()) {
                    result.error = QStringLiteral(
                        "SNMP не отвечает на настроенные OID устройства.");
                    return result;
                }
                continue;
            }
            values.insert(one);
        }

        for (int i = 0; i < supplyRules.size(); ++i) {
            const PrinterOidRule &rule = supplyRules.at(i);
            const QString raw = values.value(rule.oid).trimmed();
            if (raw.isEmpty())
                continue;
            bool ok = false;
            const qint64 level = raw.toLongLong(&ok);
            if (!ok)
                continue;

            PrinterSupply s;
            s.indexSuffix = QStringLiteral("oid-%1").arg(i + 1);
            s.supplyType = rule.supplyType;
            s.supplyClass = rule.supplyClass;
            s.description = rule.label.isEmpty()
                ? QStringLiteral("OID %1").arg(rule.oid)
                : rule.label;
            s.unit = rule.unit == QLatin1String("percent") ? 19 : 0;
            s.level = level;

            if (rule.unit == QLatin1String("absolute")
                && !rule.maxOid.isEmpty()) {
                bool maxOk = false;
                const qint64 max = values.value(rule.maxOid).trimmed()
                                       .toLongLong(&maxOk);
                if (maxOk && max > 0)
                    s.maxCapacity = max;
            }

            if (s.unit == 19 && level >= 0) {
                s.percent = qBound(0.0, static_cast<double>(level), 100.0);
            } else if (s.maxCapacity > 0 && level >= 0) {
                const double value = 100.0 * static_cast<double>(level)
                                     / static_cast<double>(s.maxCapacity);
                s.percent = qBound(0.0, value, 100.0);
            }

            // Некоторые устройства для бункера отдают не заполнение, а
            // остаток. Инверсия приводит значение к шкале чем больше,
            // тем хуже, которую ожидает statusKey для receptacle.
            if (rule.invert && s.percent >= 0.0)
                s.percent = 100.0 - s.percent;

            if (s.percent < 0.0 && level == -3)
                s.status = QStringLiteral("some");
            else
                s.status = statusKey(s.supplyType, s.supplyClass, s.percent);

            result.supplies.append(s);
        }

        if (result.supplies.isEmpty()) {
            result.error = QStringLiteral(
                "Ни один настроенный OID расходника не вернул числовое "
                "значение. Проверьте OID в карточке устройства.");
            return result;
        }

        readPageCounter(values);
        result.ok = true;
        return result;
    }

    // Для стандартного Printer MIB сначала проверяем, что SNMP вообще
    // отвечает: так таймаут одного устройства не превращается в восемь
    // последовательных таймаутов. При пользовательских OID эта проверка
    // не нужна - устройство может не отдавать даже sysDescr.
    QHash<QString, QString> sys;
    if (!NetworkScanner::snmpGet(ip, comm, { kSysDescrOid }, timeoutMs,
                                 &sys, port, cancelled)) {
        result.error = QStringLiteral(
            "SNMP не отвечает (проверьте IP, community и доступность).");
        return result;
    }

    QMap<QString, PrinterSupply> supplies;
    int walkedColumns = 0;

    auto walk = [&](const QString &root, QHash<QString, QString> *values) {
        QHash<QString, QString> parsed;
        if (!NetworkScanner::snmpWalk(ip, comm, root, timeoutMs, &parsed,
                                      port, cancelled))
            return false;
        ++walkedColumns;
        if (values)
            *values = parsed;
        return true;
    };

    auto mergeColumn = [&supplies](const QHash<QString, QString> &values,
                                   const QString &root, auto apply) {
        for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
            const QString suffix = indexSuffix(it.key(), root);
            if (suffix.isEmpty())
                continue;
            apply(supplies[suffix], it.value());
        }
    };

    QHash<QString, QString> values;
    if (walk(kSuppliesRoot + QStringLiteral(".2"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".2"),
                    [](PrinterSupply &s, const QString &v) {
                        s.markerIndex = v.toLongLong();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".3"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".3"),
                    [](PrinterSupply &s, const QString &v) {
                        s.colorantIndex = v.toLongLong();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".4"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".4"),
                    [](PrinterSupply &s, const QString &v) {
                        s.supplyClass = v.toLongLong();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".5"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".5"),
                    [](PrinterSupply &s, const QString &v) {
                        s.supplyType = v.toLongLong();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".6"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".6"),
                    [](PrinterSupply &s, const QString &v) {
                        s.description = v.trimmed();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".7"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".7"),
                    [](PrinterSupply &s, const QString &v) {
                        s.unit = v.toLongLong();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".8"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".8"),
                    [](PrinterSupply &s, const QString &v) {
                        s.maxCapacity = v.toLongLong();
                    });

    values.clear();
    if (walk(kSuppliesRoot + QStringLiteral(".9"), &values))
        mergeColumn(values, kSuppliesRoot + QStringLiteral(".9"),
                    [](PrinterSupply &s, const QString &v) {
                        s.level = v.toLongLong();
                    });

    // Счётчик страниц не должен маскировать полный отказ таблицы
    // расходников: иначе UI сохранил бы пустой набор и потерял последние
    // известные значения.
    const int suppliesWalked = walkedColumns;

    QHash<QString, QString> pageValues;
    if (walk(kPageCounterRoot, &pageValues)) {
        for (auto it = pageValues.constBegin(); it != pageValues.constEnd(); ++it) {
            bool ok = false;
            const qint64 value = it.value().toLongLong(&ok);
            if (ok && value > result.pageCounter)
                result.pageCounter = value;
        }
    }

    // Пользовательский счётчик страниц имеет приоритет над стандартным,
    // но не мешает стандартному обходу расходников.
    if (pageRule) {
        QHash<QString, QString> customPage;
        if (NetworkScanner::snmpGet(ip, comm, { pageRule->oid }, timeoutMs,
                                    &customPage, port, cancelled))
            readPageCounter(customPage);
    }

    if (suppliesWalked == 0) {
        result.error = QStringLiteral(
            "SNMP отвечает, но таблицу расходников прочитать не удалось.");
        return result;
    }

    for (auto it = supplies.begin(); it != supplies.end(); ++it) {
        PrinterSupply &s = it.value();
        s.indexSuffix = it.key();

        if (s.description.isEmpty()) {
            const QString type = typeName(static_cast<int>(s.supplyType));
            s.description = type == QStringLiteral("Расходник")
                ? QStringLiteral("Расходник %1").arg(s.indexSuffix)
                : QStringLiteral("%1 %2").arg(type, s.indexSuffix);
        }

        if (s.maxCapacity > 0 && s.level >= 0) {
            const double value = 100.0 * static_cast<double>(s.level)
                                 / static_cast<double>(s.maxCapacity);
            s.percent = qBound(0.0, value, 100.0);
        } else if (s.unit == 19 && s.level >= 0 && s.level <= 100) {
            // prtMarkerSuppliesSupplyUnit percent(19): некоторые агенты
            // отдают уровень сразу в процентах, без maxCapacity.
            s.percent = static_cast<double>(s.level);
        }

        if (s.percent < 0.0 && s.level == -3)
            s.status = QStringLiteral("some");
        else
            s.status = statusKey(static_cast<int>(s.supplyType),
                                 static_cast<int>(s.supplyClass), s.percent);

        if (s.description.isEmpty() && s.supplyType == 0
            && s.level == 0 && s.maxCapacity == 0)
            continue;

        result.supplies.append(s);
    }

    std::sort(result.supplies.begin(), result.supplies.end(),
              [](const PrinterSupply &a, const PrinterSupply &b) {
                  return numericIndexLess(a.indexSuffix, b.indexSuffix);
              });

    // Пустая таблица не должна затирать последние известные значения:
    // для печатающего устройства это почти всегда признак неполной
    // реализации Printer MIB, а не отсутствия расходников.
    if (result.supplies.isEmpty()) {
        result.error = QStringLiteral(
            "SNMP отвечает, но не сообщает данные расходников.");
        return result;
    }

    result.ok = true;
    return result;
}

PrinterPollResult PrinterSnmp::poll(const QStringList &ips,
                                    const QString &community,
                                    int timeoutMs, quint16 port,
                                    const std::atomic_bool *cancelled,
                                    const QVector<PrinterOidRule> &customOids)
{
    QStringList targets;
    for (const QString &raw : ips) {
        const QString ip = raw.trimmed();
        if (!ip.isEmpty() && !targets.contains(ip))
            targets << ip;
    }

    PrinterPollResult last;
    if (targets.isEmpty()) {
        last.error = QStringLiteral("Не задан IP-адрес устройства.");
        return last;
    }

    QStringList details;
    for (const QString &target : targets) {
        if (cancelled && cancelled->load()) {
            last.error = QStringLiteral("Опрос отменён.");
            return last;
        }
        PrinterPollResult one = poll(target, community, timeoutMs, port,
                                     cancelled, customOids);
        one.target = target;
        if (one.ok)
            return one;
        last = one;
        details << QStringLiteral("%1 — %2").arg(
            target, one.error.isEmpty()
                        ? QStringLiteral("нет ответа") : one.error);
    }

    last.target = targets.last();
    last.error = QStringLiteral(
        "SNMP не отвечает ни по одному адресу (%1).\n%2")
        .arg(targets.join(QStringLiteral(", ")),
             details.join(QLatin1Char('\n')));
    return last;
}

QString PrinterSnmp::normalizeOid(const QString &oid)
{
    QString text = oid.trimmed();
    while (text.startsWith(QLatin1Char('.')))
        text.remove(0, 1);
    if (text.isEmpty())
        return QString();

    const QStringList parts = text.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.size() < 2)
        return QString();
    for (const QString &part : parts) {
        bool ok = false;
        part.toUInt(&ok);
        if (!ok || part.isEmpty())
            return QString();
    }
    return parts.join(QLatin1Char('.'));
}

QString PrinterSnmp::typeName(int supplyType)
{
    // Значения prtMarkerSuppliesType (RFC 3805, PrtMarkerSuppliesTypeTC);
    // нумерация после 7 не совпадает с порядком человеческих названий.
    switch (supplyType) {
    case 3:  return QStringLiteral("Тонер");
    case 4:  return QStringLiteral("Отработка");
    case 5:  return QStringLiteral("Чернила");
    case 6:  return QStringLiteral("Чернильный картридж");
    case 7:  return QStringLiteral("Лента");
    case 8:  return QStringLiteral("Отработанные чернила");
    case 9:  return QStringLiteral("Барабан");
    case 10: return QStringLiteral("Девелопер");
    case 11: return QStringLiteral("Масло фьюзера");
    case 12: return QStringLiteral("Твёрдый воск");
    case 13: return QStringLiteral("Восковая лента");
    case 14: return QStringLiteral("Отработанный воск");
    case 15: return QStringLiteral("Фьюзер");
    case 16: return QStringLiteral("Коронный провод");
    case 17: return QStringLiteral("Фитиль фьюзера");
    case 18: return QStringLiteral("Узел очистки");
    case 19: return QStringLiteral("Очистка фьюзера");
    case 20: return QStringLiteral("Узел переноса");
    case 21: return QStringLiteral("Тонер-картридж");
    case 22: return QStringLiteral("Масло фьюзера");
    case 23: return QStringLiteral("Вода");
    case 24: return QStringLiteral("Отработанная вода");
    case 25: return QStringLiteral("Добавка к воде");
    case 26: return QStringLiteral("Отработанная бумага");
    case 27: return QStringLiteral("Переплёт");
    case 28: return QStringLiteral("Обвязка");
    case 29: return QStringLiteral("Проволока для сшивания");
    case 30: return QStringLiteral("Термоплёнка");
    case 31: return QStringLiteral("Упаковочная бумага");
    case 32: return QStringLiteral("Скрепки");
    case 33: return QStringLiteral("Вкладыши");
    case 34: return QStringLiteral("Обложки");
    default: return QStringLiteral("Расходник");
    }
}

QString PrinterSnmp::statusName(const QString &status)
{
    if (status == QStringLiteral("ok"))
        return QStringLiteral("OK");
    if (status == QStringLiteral("low"))
        return QStringLiteral("Мало");
    if (status == QStringLiteral("empty"))
        return QStringLiteral("Пусто");
    if (status == QStringLiteral("full"))
        return QStringLiteral("Заполнен");
    if (status == QStringLiteral("near_full"))
        return QStringLiteral("Скоро замена");
    if (status == QStringLiteral("some"))
        return QStringLiteral("Есть остаток");
    return QStringLiteral("Нет данных");
}

QString PrinterSnmp::statusKey(int supplyType, int supplyClass, double percent)
{
    if (percent < 0.0)
        return QStringLiteral("unknown");

    // Бункер отработки/заполняемый резервуар: чем больше, тем хуже.
    // supplyClass=4 - receptacleThatIsFilled (RFC 3805); типы 4/8/14/24/26 -
    // соответствующие 'отработанные' расходники.
    const bool receptacle = (supplyClass == 4
                             || supplyType == 4 || supplyType == 8
                             || supplyType == 14 || supplyType == 24
                             || supplyType == 26);
    if (receptacle) {
        if (percent >= 90.0)
            return QStringLiteral("full");
        if (percent >= 75.0)
            return QStringLiteral("near_full");
        return QStringLiteral("ok");
    }

    if (percent <= 0.0)
        return QStringLiteral("empty");
    if (percent <= 10.0)
        return QStringLiteral("low");
    return QStringLiteral("ok");
}
