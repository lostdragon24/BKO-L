#ifndef PRINTERSNMP_H
#define PRINTERSNMP_H

// Опрос расходников печатающих устройств по стандартному Printer MIB
// (1.3.6.1.2.1.43.11.1.1). Модуль не работает с БД: результат опроса
// сохраняет PrinterSuppliesStore, а UI вызывает его из фонового потока.

#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

#include <atomic>

struct PrinterSupply {
    QString indexSuffix;       // точный суффикс индекса Printer MIB
    qint64 markerIndex = 0;
    qint64 colorantIndex = 0;
    qint64 supplyClass = 0;    // prtMarkerSuppliesClass
    qint64 supplyType = 0;     // prtMarkerSuppliesType
    QString description;       // как называет расходник само устройство
    qint64 unit = 0;           // prtMarkerSuppliesUnit
    qint64 maxCapacity = 0;
    qint64 level = 0;
    double percent = -1.0;     // < 0 - рассчитать/получить не удалось
    QString status;            // ok/low/empty/full/near_full/some/unknown
};

struct PrinterPollResult {
    bool ok = false;
    QString error;
    QString target;            // IP, по которому получен ответ
    QVector<PrinterSupply> supplies;
    qint64 pageCounter = -1;   // prtMarkerLifeCount, если удалось получить
};

/** Пользовательское OID-правило устройства. Нужно для принтеров/МФУ,
 *  которые не отдают стандартный Printer MIB. Роль supply описывает один
 *  расходник, role=page_counter - счётчик страниц. */
struct PrinterOidRule {
    QString label;
    QString oid;
    QString role = QStringLiteral("supply");
    int supplyType = 21;       // по умолчанию тонер-картридж
    int supplyClass = 3;       // supplyThatIsConsumed
    QString unit = QStringLiteral("percent"); // percent | absolute
    QString maxOid;            // только для absolute, необязателен
    bool invert = false;       // остаток -> заполнение (для бункера)
    bool enabled = true;
    int sortOrder = 0;
};

class PrinterSnmp
{
public:
    /** Опрос одного устройства. v1/v2c, без root-прав.
     *  Если customOids содержит включённые правила расходников, вместо
     *  стандартного обхода Printer MIB опрашиваются только они. */
    static PrinterPollResult poll(const QString &ip, const QString &community,
                                  int timeoutMs = 900, quint16 port = 161,
                                  const std::atomic_bool *cancelled = nullptr,
                                  const QVector<PrinterOidRule> &customOids
                                      = QVector<PrinterOidRule>());

    /** Перебрать IP-адреса устройства (например, VLAN-интерфейсы
     *  коммутатора) до первого, ответившего по SNMP. */
    static PrinterPollResult poll(const QStringList &ips,
                                  const QString &community,
                                  int timeoutMs = 900, quint16 port = 161,
                                  const std::atomic_bool *cancelled = nullptr,
                                  const QVector<PrinterOidRule> &customOids
                                      = QVector<PrinterOidRule>());

    /** Нормализовать числовой OID: убрать пробелы/ведущую точку и
     *  проверить формат. Пустая строка - OID некорректен. */
    static QString normalizeOid(const QString &oid);

    /** Человекочитаемое название типа расходника. */
    static QString typeName(int supplyType);

    /** Человекочитаемое состояние (OK/Мало/Пусто/...). */
    static QString statusName(const QString &status);

    /** Канонический статус по уровню и типу расходника. */
    static QString statusKey(int supplyType, int supplyClass, double percent);
};

#endif // PRINTERSNMP_H
