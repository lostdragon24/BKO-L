#ifndef NETWORKSCANNER_H
#define NETWORKSCANNER_H

// Модуль опроса диапазона сети.
//
// Сканер работает в отдельном потоке: обнаруживает узлы (nmap/ping),
// читает MAC из ARP-таблицы, по возможности определяет имя узла,
// опрашивает SNMP (v2c/v1) и определяет тип/модель/производителя.
// База данных здесь НЕ используется - сопоставление с карточками и
// добавление выполняет NetworkScanDialog в главном потоке.

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>

class QThread;

class NetworkScanner : public QObject
{
    Q_OBJECT

public:
    struct Options {
        QString startIp;
        QString endIp;
        QString community = QStringLiteral("public");
        int timeoutMs = 700;
        bool serviceScan = true;
        bool snmp = true;
        quint16 snmpPort = 161;
    };

    struct Host {
        QString ip;
        QString mac;
        QString macVendor;
        QString hostname;
        QString type;          // pc, server, printer, ups, network, other
        QString typeName;      // имя типа для equipment_types
        QString model;
        QString manufacturer;
        QString services;      // открытые порты/сервисы
        QString snmpInfo;      // sysDescr / SNMP-сведения
        bool snmpResponded = false;
    };

    /** Сырое значение varbind (нужно для MAC-адресов и других
     *  двоичных OCTET STRING, которые нельзя безопасно хранить как text). */
    struct SnmpRawValue {
        quint8 tag = 0;
        QByteArray value;
    };

    explicit NetworkScanner(QObject *parent = nullptr);

    /** Проверка и нормализация диапазона. Возвращает false и текст ошибки. */
    static bool validateRange(const QString &startIp, const QString &endIp,
                              QString *error, int maxHosts = 4096);
    /** Список IPv4-адресов диапазона (включительно). */
    static QStringList rangeAddresses(const QString &startIp, const QString &endIp,
                                      int maxHosts = 4096, QString *error = nullptr);

    /** Таблица ARP (IP -> нормализованный MAC): Linux - /proc/net/arp,
     *  Windows - `arp -a`, macOS - `arp -an`. */
    static QHash<QString, QString> arpTable();

    /** Прервать текущий скан (потокобезопасно). */
    void cancel();

    /** SNMP GET (v2c, затем v1). Публичный - используется смок-тестом. */
    static bool snmpGet(const QString &ip, const QString &community,
                        const QStringList &oids, int timeoutMs,
                        QHash<QString, QString> *values,
                        quint16 port = 161,
                        const std::atomic_bool *cancelled = nullptr);

    /** SNMP GETNEXT-обход поддерева (v2c, затем v1). Возвращает OID -> значение.
     *  Для таблиц с динамическими индексами (например, Printer MIB). */
    static bool snmpWalk(const QString &ip, const QString &community,
                         const QString &rootOid, int timeoutMs,
                         QHash<QString, QString> *values,
                         quint16 port = 161,
                         const std::atomic_bool *cancelled = nullptr,
                         int maxRows = 512);

    /** То же, но возвращает сырые BER-значения (для ifPhysAddress,
     *  dot1dTpFdbAddress и других двоичных OCTET STRING). */
    static bool snmpWalkRaw(const QString &ip, const QString &community,
                            const QString &rootOid, int timeoutMs,
                            QHash<QString, SnmpRawValue> *values,
                            quint16 port = 161,
                            const std::atomic_bool *cancelled = nullptr,
                            int maxRows = 512);

public slots:
    void start(const NetworkScanner::Options &options);

signals:
    void stageChanged(const QString &stage);
    void progressChanged(int done, int total);
    void hostDiscovered(const NetworkScanner::Host &host);
    void hostUpdated(const NetworkScanner::Host &host);
    void finished(int found, const QString &error);

private:
    void runScan(const Options &options);
    QStringList discoverWithNmap(const QStringList &addresses,
                                 QHash<QString, Host> *hosts, QString *error);
    QStringList discoverWithPing(const QStringList &addresses);
    void mergeArp(QHash<QString, Host> *hosts) const;
    void enrichHosts(QVector<Host> *hosts, const Options &options);
    void scanServices(QHash<QString, Host> *hosts);
    void parseNmapXml(const QByteArray &xml, QHash<QString, Host> *hosts,
                      bool servicesPhase) const;
    void enrichHost(Host *host, const Options &options);

    static QString vendorForMac(const QString &mac);
    static QString netbiosName(const QString &ip, int timeoutMs);
    static QString detectTypeName(const QString &type, const QString &model,
                                  const QString &descr);
    static QString cleanText(const QString &text, int maxLen = 300);

    std::atomic_bool m_cancelled{false};
};

Q_DECLARE_METATYPE(NetworkScanner::Options)
Q_DECLARE_METATYPE(NetworkScanner::Host)

#endif // NETWORKSCANNER_H
