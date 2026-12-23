#include "networkscanner.h"

#include <QAbstractSocket>
#include <QByteArray>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTextStream>
#include <QThread>
#include <QUdpSocket>
#include <QXmlStreamReader>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Небольшие утилиты
// ---------------------------------------------------------------------------

QString normalizeMac(const QString &mac)
{
    QString hex;
    hex.reserve(12);
    for (const QChar c : mac) {
        if (c.isDigit() || (c.toLower() >= QLatin1Char('a') && c.toLower() <= QLatin1Char('f')))
            hex.append(c.toLower());
    }
    if (hex.size() != 12)
        return QString();
    QStringList parts;
    for (int i = 0; i < 12; i += 2)
        parts << hex.mid(i, 2);
    return parts.join(QLatin1Char(':'));
}

bool isOwnIpv4(const QString &ip)
{
    QHostAddress target;
    if (!target.setAddress(ip) || target.protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    if (target.isLoopback())
        return true;

    // Это именно адрес локальной машины, а не просто адрес из её подсети.
    // Такой узел всегда является АРМ, с которого запущен сканер.
    for (const QHostAddress &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol
            && address.toIPv4Address() == target.toIPv4Address())
            return true;
    }
    return false;
}

bool isLocalIpv4(const QString &ip)
{
    QHostAddress target;
    if (!target.setAddress(ip) || target.protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    const quint32 targetValue = target.toIPv4Address();

    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || (flags & QNetworkInterface::IsLoopBack))
            continue;
        const QString name = iface.name().toLower();
        if (name.startsWith(QStringLiteral("docker"))
            || name.startsWith(QStringLiteral("veth"))
            || name.startsWith(QStringLiteral("br-"))
            || name.startsWith(QStringLiteral("virbr"))
            || name.startsWith(QStringLiteral("tun"))
            || name.startsWith(QStringLiteral("tap"))
            || name.startsWith(QStringLiteral("wg"))
            || name.startsWith(QStringLiteral("zt")))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const quint32 mask = entry.netmask().toIPv4Address();
            if (mask == 0)
                continue;
            if ((targetValue & mask) == (entry.ip().toIPv4Address() & mask))
                return true;
        }
    }
    return false;
}

QString cleanText(const QString &text, int maxLen)
{
    QString s = text;
    s.replace(QLatin1Char('\r'), QLatin1Char(' '));
    s.replace(QLatin1Char('\n'), QLatin1Char(' '));
    s.replace(QLatin1Char('\t'), QLatin1Char(' '));
    s = s.simplified();
    if (maxLen > 0 && s.size() > maxLen)
        s = s.left(maxLen - 1).trimmed() + QChar(0x2026);
    return s;
}

bool parseIpv4(const QString &text, quint32 *out)
{
    QHostAddress addr;
    if (!addr.setAddress(text.trimmed())
        || addr.protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    if (out)
        *out = addr.toIPv4Address();
    return true;
}

QString ipv4ToString(quint32 ip)
{
    QHostAddress addr;
    addr.setAddress(ip);
    return addr.toString();
}

// ---------------------------------------------------------------------------
// Определение среды запуска (ОС)
// ---------------------------------------------------------------------------

enum class ScanPlatform {
    Linux,
    Windows,
    MacOs,
    Other
};

ScanPlatform detectPlatform()
{
#if defined(Q_OS_WIN)
    return ScanPlatform::Windows;
#elif defined(Q_OS_LINUX)
    return ScanPlatform::Linux;
#elif defined(Q_OS_MACOS)
    return ScanPlatform::MacOs;
#else
    return ScanPlatform::Other;
#endif
}

/** Среда запуска, определённая один раз при первом обращении.
 *  Все платформозависимые ветки выбираются через switch (currentPlatform()). */
ScanPlatform currentPlatform()
{
    static const ScanPlatform platform = detectPlatform();
    return platform;
}

QString findNmapExecutable()
{
    const QString fromPath = QStandardPaths::findExecutable(QStringLiteral("nmap"));
    if (!fromPath.isEmpty())
        return fromPath;

    switch (currentPlatform()) {
    case ScanPlatform::Windows: {
        // Установщик Nmap под Windows не всегда добавляет себя в PATH.
        QStringList roots;
        const QString pf86 = qEnvironmentVariable("ProgramFiles(x86)");
        const QString pf = qEnvironmentVariable("ProgramFiles");
        if (!pf86.isEmpty())
            roots << pf86;
        if (!pf.isEmpty() && pf != pf86)
            roots << pf;
        for (const QString &root : roots) {
            const QString candidate =
                QDir(root).filePath(QStringLiteral("Nmap/nmap.exe"));
            if (QFileInfo::exists(candidate))
                return candidate;
        }
        break;
    }
    case ScanPlatform::Linux:
    case ScanPlatform::MacOs:
    case ScanPlatform::Other:
    default:
        break;
    }
    return QString();
}

struct PingInvocation {
    QStringList args;
    int finishTimeoutMs = 1800;
};

/** Аргументы ping для одной цели: Linux/macOS -c 1 -W 1,
 *  Windows -n 1 -w 1000 (миллисекунды). */
PingInvocation pingInvocation(const QString &target)
{
    PingInvocation invocation;
    switch (currentPlatform()) {
    case ScanPlatform::Windows:
        invocation.args = { QStringLiteral("-n"), QStringLiteral("1"),
                            QStringLiteral("-w"), QStringLiteral("1000"), target };
        invocation.finishTimeoutMs = 2500;
        break;
    case ScanPlatform::Linux:
    case ScanPlatform::MacOs:
    case ScanPlatform::Other:
    default:
        invocation.args = { QStringLiteral("-c"), QStringLiteral("1"),
                            QStringLiteral("-W"), QStringLiteral("1"), target };
        invocation.finishTimeoutMs = 1800;
        break;
    }
    return invocation;
}

// ---------------------------------------------------------------------------
// OUI / производитель по MAC
// ---------------------------------------------------------------------------

/** Файлы справочника nmap-mac-prefixes (формат "AABBCC Vendor"). */
QStringList ouiPrefixFiles()
{
    switch (currentPlatform()) {
    case ScanPlatform::Windows: {
        QStringList files;
        const QString nmap = findNmapExecutable();
        if (!nmap.isEmpty()) {
            files << QDir(QFileInfo(nmap).absolutePath())
                         .filePath(QStringLiteral("nmap-mac-prefixes"));
        }
        const QString pf86 = qEnvironmentVariable("ProgramFiles(x86)");
        const QString pf = qEnvironmentVariable("ProgramFiles");
        if (!pf86.isEmpty()) {
            files << QDir(pf86).filePath(
                QStringLiteral("Nmap/nmap-mac-prefixes"));
        }
        if (!pf.isEmpty()) {
            files << QDir(pf).filePath(
                QStringLiteral("Nmap/nmap-mac-prefixes"));
        }
        return files;
    }
    case ScanPlatform::Linux:
        return { QStringLiteral("/usr/share/nmap/nmap-mac-prefixes"),
                 QStringLiteral("/usr/local/share/nmap/nmap-mac-prefixes") };
    case ScanPlatform::MacOs:
        return { QStringLiteral("/usr/local/share/nmap/nmap-mac-prefixes"),
                 QStringLiteral("/opt/homebrew/share/nmap/nmap-mac-prefixes"),
                 QStringLiteral("/usr/share/nmap/nmap-mac-prefixes") };
    case ScanPlatform::Other:
    default:
        return {};
    }
}

/** Резервные справочники IEEE OUI (формат с "(base 16)"). */
QStringList ouiIeeeFiles()
{
    switch (currentPlatform()) {
    case ScanPlatform::Linux:
        return { QStringLiteral("/usr/share/ieee-data/oui.txt"),
                 QStringLiteral("/usr/share/misc/oui.txt") };
    case ScanPlatform::MacOs:
        return { QStringLiteral("/usr/local/share/ieee-data/oui.txt") };
    case ScanPlatform::Windows:
    case ScanPlatform::Other:
    default:
        return {};
    }
}

QHash<QString, QString> loadOuiTable()
{
    QHash<QString, QString> table;

    auto addLine = [&table](const QString &line) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            return;
        const int space = trimmed.indexOf(QLatin1Char(' '));
        if (space <= 0)
            return;
        const QString prefix = trimmed.left(space).trimmed().toUpper();
        if (prefix.size() != 6)
            return;
        bool ok = false;
        prefix.toUInt(&ok, 16);
        if (!ok)
            return;
        const QString vendor = trimmed.mid(space + 1).trimmed();
        if (!vendor.isEmpty() && !table.contains(prefix))
            table.insert(prefix, vendor);
    };

    // Основной компактный справочник nmap.
    for (const QString &path : ouiPrefixFiles()) {
        QFile nmapFile(path);
        if (!nmapFile.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        QTextStream in(&nmapFile);
        while (!in.atEnd())
            addLine(in.readLine());
        if (!table.isEmpty())
            break;
    }

    // Резервный справочник IEEE (если установлен пакет ieee-data).
    if (table.isEmpty()) {
        for (const QString &path : ouiIeeeFiles()) {
            QFile ieeeFile(path);
            if (!ieeeFile.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            QTextStream in(&ieeeFile);
            while (!in.atEnd()) {
                const QString line = in.readLine();
                const int base = line.indexOf(QStringLiteral("(base 16)"));
                if (base <= 0)
                    continue;
                const QString prefix = line.left(base).trimmed().toUpper();
                if (prefix.size() != 6)
                    continue;
                bool ok = false;
                prefix.toUInt(&ok, 16);
                if (!ok)
                    continue;
                const QString vendor = line.mid(base + 9).trimmed();
                if (!vendor.isEmpty() && !table.contains(prefix))
                    table.insert(prefix, vendor);
            }
            if (!table.isEmpty())
                break;
        }
    }
    return table;
}

QString vendorForMac(const QString &mac)
{
    static const QHash<QString, QString> table = loadOuiTable();
    QString hex;
    for (const QChar c : mac) {
        if (c.isDigit() || (c.toLower() >= QLatin1Char('a') && c.toLower() <= QLatin1Char('f')))
            hex.append(c.toLower());
    }
    if (hex.size() < 6)
        return QString();
    return table.value(hex.left(6).toUpper());
}

// ---------------------------------------------------------------------------
// BER / SNMP v1-v2c
// ---------------------------------------------------------------------------

void appendLength(QByteArray *out, int length)
{
    if (length < 0x80) {
        out->append(static_cast<char>(length));
        return;
    }
    QByteArray bytes;
    int v = length;
    while (v > 0) {
        bytes.prepend(static_cast<char>(v & 0xFF));
        v >>= 8;
    }
    out->append(static_cast<char>(0x80 | bytes.size()));
    out->append(bytes);
}

QByteArray tlv(quint8 tag, const QByteArray &value)
{
    QByteArray out;
    out.append(static_cast<char>(tag));
    appendLength(&out, value.size());
    out.append(value);
    return out;
}

QByteArray encodeInteger(qint64 value)
{
    QByteArray bytes;
    if (value == 0) {
        bytes.append('\0');
    } else {
        while (value > 0) {
            bytes.prepend(static_cast<char>(value & 0xFF));
            value >>= 8;
        }
        if (!bytes.isEmpty() && (static_cast<quint8>(bytes.at(0)) & 0x80))
            bytes.prepend('\0');
    }
    return tlv(0x02, bytes);
}

QByteArray encodeBase128(quint32 value)
{
    QByteArray tmp;
    do {
        tmp.append(static_cast<char>(value & 0x7F));
        value >>= 7;
    } while (value > 0);

    QByteArray out;
    for (int i = tmp.size() - 1; i >= 0; --i) {
        quint8 b = static_cast<quint8>(tmp.at(i));
        if (i > 0)
            b |= 0x80;
        out.append(static_cast<char>(b));
    }
    return out;
}

QByteArray encodeOid(const QString &oid)
{
    const QStringList parts = oid.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.size() < 2)
        return QByteArray();

    QVector<quint32> arcs;
    arcs.reserve(parts.size());
    for (const QString &part : parts) {
        bool ok = false;
        const quint32 value = part.toUInt(&ok);
        if (!ok)
            return QByteArray();
        arcs.append(value);
    }

    QByteArray body;
    body.append(encodeBase128(arcs.at(0) * 40 + arcs.at(1)));
    for (int i = 2; i < arcs.size(); ++i)
        body.append(encodeBase128(arcs.at(i)));
    return tlv(0x06, body);
}

bool readTlv(const QByteArray &data, int *pos, quint8 *tag, QByteArray *value)
{
    int p = *pos;
    if (p < 0 || p >= data.size())
        return false;
    const quint8 t = static_cast<quint8>(data.at(p++));
    if (p >= data.size())
        return false;
    const quint8 lenByte = static_cast<quint8>(data.at(p++));
    int len = lenByte;
    if (lenByte & 0x80) {
        const int n = lenByte & 0x7F;
        if (n == 0 || n > 4 || p + n > data.size())
            return false;
        len = 0;
        for (int i = 0; i < n; ++i)
            len = (len << 8) | static_cast<quint8>(data.at(p++));
    }
    if (len < 0 || p + len > data.size())
        return false;
    if (tag)
        *tag = t;
    if (value)
        *value = data.mid(p, len);
    *pos = p + len;
    return true;
}

qint64 decodeInteger(const QByteArray &bytes)
{
    quint64 value = 0;
    for (const char c : bytes)
        value = (value << 8) | static_cast<quint8>(c);
    return static_cast<qint64>(value);
}

/** INTEGER в SNMP - знаковый (например, уровень расходника -1/-2/-3).
 *  Counter32/Gauge32/TimeTicks остаются беззнаковыми. */
qint64 decodeSignedInteger(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return 0;
    quint64 value = 0;
    for (const char c : bytes)
        value = (value << 8) | static_cast<quint8>(c);
    const int bits = bytes.size() * 8;
    if (bits < 64 && (static_cast<quint8>(bytes.at(0)) & 0x80))
        value |= (~0ULL << bits);
    return static_cast<qint64>(value);
}

QString decodeOid(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return QString();
    QVector<quint32> arcs;
    quint32 value = 0;
    for (const char c : bytes) {
        const quint8 b = static_cast<quint8>(c);
        value = (value << 7) | (b & 0x7F);
        if (!(b & 0x80)) {
            arcs.append(value);
            value = 0;
        }
    }
    if (arcs.isEmpty())
        return QString();
    const quint32 first = arcs.first();
    QStringList parts;
    parts << QString::number(first / 40) << QString::number(first % 40);
    for (int i = 1; i < arcs.size(); ++i)
        parts << QString::number(arcs.at(i));
    return parts.join(QLatin1Char('.'));
}

QString snmpValueString(quint8 tag, const QByteArray &value)
{
    switch (tag) {
    case 0x04: { // OCTET STRING
        QString text = QString::fromUtf8(value);
        if (text.contains(QChar::ReplacementCharacter))
            text = QString::fromLatin1(value);
        return text;
    }
    case 0x02: // INTEGER (signed)
        return QString::number(decodeSignedInteger(value));
    case 0x41: // Counter32
    case 0x42: // Gauge32
    case 0x43: // TimeTicks
        return QString::number(decodeInteger(value));
    case 0x06:
        return decodeOid(value);
    case 0x40: // IpAddress
        if (value.size() == 4) {
            return QStringLiteral("%1.%2.%3.%4")
                .arg(static_cast<quint8>(value.at(0)))
                .arg(static_cast<quint8>(value.at(1)))
                .arg(static_cast<quint8>(value.at(2)))
                .arg(static_cast<quint8>(value.at(3)));
        }
        return QString();
    case 0x80: // noSuchObject
    case 0x81: // noSuchInstance
    case 0x82: // endOfMibView
        return QString();
    default:
        if (value.isEmpty())
            return QString();
        return QString::fromLatin1(value);
    }
}

struct SnmpVarBindRaw {
    QString oid;
    quint8 tag = 0;
    QByteArray value;
};

QByteArray buildSnmpRequest(int version, const QString &community,
                            const QStringList &oids, qint32 requestId,
                            quint8 pduTag = 0xA0)
{
    QByteArray varbinds;
    for (const QString &oid : oids) {
        const QByteArray encoded = encodeOid(oid);
        if (encoded.isEmpty())
            continue;
        varbinds.append(tlv(0x30, encoded + tlv(0x05, QByteArray())));
    }

    const QByteArray pduBody = encodeInteger(requestId)
        + encodeInteger(0) + encodeInteger(0) + tlv(0x30, varbinds);
    const QByteArray pdu = tlv(pduTag, pduBody);
    const QByteArray message = encodeInteger(version)
        + tlv(0x04, community.toUtf8()) + pdu;
    return tlv(0x30, message);
}

bool parseSnmpResponseRaw(const QByteArray &packet, qint32 expectedRequestId,
                          QVector<SnmpVarBindRaw> *varbinds,
                          int *errorStatus = nullptr)
{
    int pos = 0;
    quint8 tag = 0;
    QByteArray message;
    if (!readTlv(packet, &pos, &tag, &message) || tag != 0x30)
        return false;

    int p = 0;
    QByteArray field;
    if (!readTlv(message, &p, &tag, &field) || tag != 0x02)
        return false;
    if (!readTlv(message, &p, &tag, &field) || tag != 0x04)
        return false;

    QByteArray pdu;
    if (!readTlv(message, &p, &tag, &pdu) || tag != 0xA2)
        return false;

    int pp = 0;
    if (!readTlv(pdu, &pp, &tag, &field) || tag != 0x02)
        return false;
    if (decodeInteger(field) != expectedRequestId)
        return false;

    if (!readTlv(pdu, &pp, &tag, &field) || tag != 0x02)
        return false;
    const int status = static_cast<int>(decodeInteger(field));
    if (errorStatus)
        *errorStatus = status;

    if (!readTlv(pdu, &pp, &tag, &field) || tag != 0x02)
        return false;
    if (!readTlv(pdu, &pp, &tag, &field) || tag != 0x30)
        return false;
    const QByteArray varbindList = field;

    if (varbinds)
        varbinds->clear();
    int vp = 0;
    while (vp < varbindList.size()) {
        QByteArray varbind;
        if (!readTlv(varbindList, &vp, &tag, &varbind) || tag != 0x30)
            break;
        int vbPos = 0;
        QByteArray oidBytes;
        QByteArray valueBytes;
        quint8 valueTag = 0;
        if (!readTlv(varbind, &vbPos, &tag, &oidBytes) || tag != 0x06)
            continue;
        if (!readTlv(varbind, &vbPos, &valueTag, &valueBytes))
            continue;
        const QString oid = decodeOid(oidBytes);
        if (oid.isEmpty())
            continue;
        if (varbinds) {
            SnmpVarBindRaw vb;
            vb.oid = oid;
            vb.tag = valueTag;
            vb.value = valueBytes;
            varbinds->append(vb);
        }
    }
    return true;
}

bool snmpExchangeOnce(const QString &ip, const QString &community,
                      const QStringList &oids, int timeoutMs, int version,
                      quint8 pduTag, QVector<SnmpVarBindRaw> *varbinds,
                      int *errorStatus, quint16 port,
                      const std::atomic_bool *cancelled)
{
    QUdpSocket socket;
    if (!socket.bind(QHostAddress::AnyIPv4, 0))
        return false;

    qint32 requestId = static_cast<qint32>(QRandomGenerator::global()->generate() & 0x7FFFFFFF);
    if (requestId == 0)
        requestId = 1;

    const QByteArray request = buildSnmpRequest(version, community, oids,
                                                 requestId, pduTag);
    if (request.isEmpty())
        return false;

    QHostAddress target;
    if (!target.setAddress(ip))
        return false;
    if (socket.writeDatagram(request, target, port) < 0)
        return false;

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (cancelled && cancelled->load())
            return false;
        if (!socket.waitForReadyRead(50))
            continue;
        while (socket.hasPendingDatagrams()) {
            QByteArray response;
            response.resize(static_cast<int>(socket.pendingDatagramSize()));
            if (socket.readDatagram(response.data(), response.size()) < 0)
                continue;
            QVector<SnmpVarBindRaw> parsed;
            int status = 0;
            if (parseSnmpResponseRaw(response, requestId, &parsed, &status)) {
                if (varbinds)
                    *varbinds = parsed;
                if (errorStatus)
                    *errorStatus = status;
                return true;
            }
        }
    }
    return false;
}

bool snmpGetOnce(const QString &ip, const QString &community,
                 const QStringList &oids, int timeoutMs, int version,
                 QHash<QString, QString> *values, quint16 port,
                 const std::atomic_bool *cancelled)
{
    QVector<SnmpVarBindRaw> varbinds;
    int status = 0;
    if (!snmpExchangeOnce(ip, community, oids, timeoutMs, version, 0xA0,
                          &varbinds, &status, port, cancelled))
        return false;
    if (status != 0)
        return false;
    if (values) {
        for (const SnmpVarBindRaw &vb : varbinds)
            values->insert(vb.oid, snmpValueString(vb.tag, vb.value));
    }
    return true;
}

QVector<quint32> oidArcs(const QString &oid)
{
    QVector<quint32> arcs;
    const QStringList parts = oid.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    arcs.reserve(parts.size());
    for (const QString &part : parts) {
        bool ok = false;
        const quint32 arc = part.toUInt(&ok);
        if (!ok)
            return QVector<quint32>();
        arcs.append(arc);
    }
    return arcs;
}

int compareOid(const QString &left, const QString &right)
{
    const QVector<quint32> a = oidArcs(left);
    const QVector<quint32> b = oidArcs(right);
    const int n = qMin(a.size(), b.size());
    for (int i = 0; i < n; ++i) {
        if (a.at(i) != b.at(i))
            return a.at(i) < b.at(i) ? -1 : 1;
    }
    if (a.size() == b.size())
        return 0;
    return a.size() < b.size() ? -1 : 1;
}

bool oidUnderRoot(const QString &oid, const QString &root)
{
    return oid == root || oid.startsWith(root + QLatin1Char('.'));
}

// ---------------------------------------------------------------------------
// Запуск внешних команд
// ---------------------------------------------------------------------------

struct ProcessResult {
    QByteArray out;
    QByteArray err;
    int exitCode = -1;
    bool started = false;
    bool cancelled = false;
    QString error;
};

ProcessResult runProcess(const QString &program, const QStringList &args,
                         int timeoutMs, const std::atomic_bool *cancelled)
{
    ProcessResult result;
    if (program.isEmpty()) {
        result.error = QStringLiteral("команда не найдена");
        return result;
    }

    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(program, args);
    if (!process.waitForStarted(5000)) {
        result.error = process.errorString();
        return result;
    }
    result.started = true;

    QElapsedTimer timer;
    timer.start();
    while (process.state() != QProcess::NotRunning) {
        if (cancelled && cancelled->load()) {
            result.cancelled = true;
            process.kill();
            process.waitForFinished(2000);
            break;
        }
        if (timeoutMs > 0 && timer.elapsed() > timeoutMs) {
            result.error = QStringLiteral("таймаут выполнения команды");
            process.kill();
            process.waitForFinished(2000);
            break;
        }
        process.waitForFinished(100);
        // Забираем накопленный вывод, чтобы не переполнить pipe-буфер
        // на больших диапазонах (XML nmap может быть объёмным).
        result.out += process.readAllStandardOutput();
        result.err += process.readAllStandardError();
    }

    result.out += process.readAllStandardOutput();
    result.err += process.readAllStandardError();
    result.exitCode = process.exitCode();
    if (!result.cancelled && result.error.isEmpty() && process.exitStatus() == QProcess::CrashExit)
        result.error = QStringLiteral("команда завершилась аварийно");
    return result;
}

QString netbiosNameFromOutput(const QString &output)
{
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (!line.contains(QStringLiteral("<00>"))
            || line.contains(QStringLiteral("<GROUP>")))
            continue;
        const int lt = line.indexOf(QLatin1Char('<'));
        if (lt <= 0)
            continue;
        const QString name = line.left(lt).trimmed();
        if (!name.isEmpty() && name != QLatin1String("*"))
            return name;
    }
    return QString();
}

QString typeFromServices(const NetworkScanner::Host &host)
{
    const QString services = host.services.toLower();
    const QString descr = host.snmpInfo.toLower();
    const QString vendor = host.macVendor.toLower();
    const QString hostname = host.hostname.toLower();

    if (services.contains(QStringLiteral("9100"))
        || services.contains(QStringLiteral("jetdirect"))
        || services.contains(QStringLiteral("515/")))
        return QStringLiteral("printer");

    if (services.contains(QStringLiteral("445/"))
        || services.contains(QStringLiteral("3389/")))
        return QStringLiteral("pc");

    if (descr.contains(QStringLiteral("ups"))
        || vendor.contains(QStringLiteral("apc"))
        || vendor.contains(QStringLiteral("eaton"))
        || vendor.contains(QStringLiteral("schneider electric")))
        return QStringLiteral("ups");

    if (descr.contains(QStringLiteral("printer"))
        || descr.contains(QStringLiteral("laserjet"))
        || descr.contains(QStringLiteral("jetdirect"))
        || descr.contains(QStringLiteral("workcentre"))
        || descr.contains(QStringLiteral("mfp")))
        return QStringLiteral("printer");

    if (vendor.contains(QStringLiteral("canon"))
        || vendor.contains(QStringLiteral("xerox"))
        || vendor.contains(QStringLiteral("brother"))
        || vendor.contains(QStringLiteral("epson"))
        || vendor.contains(QStringLiteral("kyocera"))
        || vendor.contains(QStringLiteral("ricoh"))
        || vendor.contains(QStringLiteral("lexmark")))
        return QStringLiteral("printer");

    if (descr.contains(QStringLiteral("switch"))
        || descr.contains(QStringLiteral("router"))
        || descr.contains(QStringLiteral("routeros"))
        || descr.contains(QStringLiteral("nx-os"))
        || descr.contains(QStringLiteral("ios software")))
        return QStringLiteral("network");

    if (vendor.contains(QStringLiteral("cisco"))
        || vendor.contains(QStringLiteral("mikrotik"))
        || vendor.contains(QStringLiteral("ubiquiti"))
        || vendor.contains(QStringLiteral("zyxel"))
        || vendor.contains(QStringLiteral("d-link"))
        || vendor.contains(QStringLiteral("tp-link"))
        || vendor.contains(QStringLiteral("juniper"))
        || vendor.contains(QStringLiteral("huawei"))
        || vendor.contains(QStringLiteral("aruba"))
        || vendor.contains(QStringLiteral("zte"))
        || vendor.contains(QStringLiteral("netgear"))
        || vendor.contains(QStringLiteral("linksys"))
        || vendor.contains(QStringLiteral("tenda"))
        || vendor.contains(QStringLiteral("keenetic"))
        || vendor.contains(QStringLiteral("eltex"))
        || vendor.contains(QStringLiteral("qtech"))
        || vendor.contains(QStringLiteral("bdcom"))
        || vendor.contains(QStringLiteral("ruckus"))
        || vendor.contains(QStringLiteral("fortinet"))
        || vendor.contains(QStringLiteral("extreme networks"))
        || vendor.contains(QStringLiteral("avaya"))
        || vendor.contains(QStringLiteral("brocade"))
        || vendor.contains(QStringLiteral("meraki"))
        || vendor.contains(QStringLiteral("dahua"))
        || vendor.contains(QStringLiteral("hikvision"))
        || vendor.contains(QStringLiteral("axis")))
        return QStringLiteral("network");

    if (vendor.contains(QStringLiteral("dell"))
        || vendor.contains(QStringLiteral("lenovo"))
        || vendor.contains(QStringLiteral("asus"))
        || vendor.contains(QStringLiteral("acer"))
        || vendor.contains(QStringLiteral("apple"))
        || vendor.contains(QStringLiteral("samsung"))
        || vendor.contains(QStringLiteral("micro-star"))
        || vendor.contains(QStringLiteral("gigabyte")))
        return QStringLiteral("pc");

    if (descr.contains(QStringLiteral("windows")))
        return QStringLiteral("pc");
    if (descr.contains(QStringLiteral("linux")))
        return QStringLiteral("server");

    if (hostname.contains(QStringLiteral("printer"))
        || hostname.contains(QStringLiteral("print"))
        || hostname.contains(QStringLiteral("mfp")))
        return QStringLiteral("printer");
    if (hostname.contains(QStringLiteral("ups")))
        return QStringLiteral("ups");
    if (hostname.contains(QStringLiteral("switch"))
        || hostname.contains(QStringLiteral("router")))
        return QStringLiteral("network");
    if (hostname.contains(QStringLiteral("srv"))
        || hostname.contains(QStringLiteral("server")))
        return QStringLiteral("server");
    if (hostname.contains(QStringLiteral("pc"))
        || hostname.contains(QStringLiteral("arm"))
        || hostname.contains(QStringLiteral("ws"))
        || hostname.contains(QStringLiteral("desktop"))
        || hostname.contains(QStringLiteral("laptop"))
        || hostname.contains(QStringLiteral("notebook")))
        return QStringLiteral("pc");

    if (services.contains(QStringLiteral("22/")))
        return QStringLiteral("server");
    return QStringLiteral("other");
}

} // namespace

// ---------------------------------------------------------------------------
// NetworkScanner
// ---------------------------------------------------------------------------

NetworkScanner::NetworkScanner(QObject *parent)
    : QObject(parent)
{
}

void NetworkScanner::cancel()
{
    m_cancelled.store(true);
}

bool NetworkScanner::validateRange(const QString &startIp, const QString &endIp,
                                   QString *error, int maxHosts)
{
    quint32 start = 0;
    quint32 end = 0;
    if (!parseIpv4(startIp, &start)) {
        if (error)
            *error = QStringLiteral("Начальный адрес должен быть корректным IPv4.");
        return false;
    }
    if (!parseIpv4(endIp, &end)) {
        if (error)
            *error = QStringLiteral("Конечный адрес должен быть корректным IPv4.");
        return false;
    }
    if (start > end) {
        if (error)
            *error = QStringLiteral("Начальный адрес больше конечного.");
        return false;
    }
    const quint64 count = static_cast<quint64>(end) - start + 1;
    if (maxHosts > 0 && count > static_cast<quint64>(maxHosts)) {
        if (error)
            *error = QStringLiteral("Диапазон слишком большой: %1 адресов (максимум %2).")
                         .arg(count).arg(maxHosts);
        return false;
    }
    return true;
}

QStringList NetworkScanner::rangeAddresses(const QString &startIp, const QString &endIp,
                                           int maxHosts, QString *error)
{
    QStringList result;
    if (!validateRange(startIp, endIp, error, maxHosts))
        return result;

    quint32 start = 0;
    quint32 end = 0;
    parseIpv4(startIp, &start);
    parseIpv4(endIp, &end);
    for (quint64 value = start; value <= end; ++value)
        result << ipv4ToString(static_cast<quint32>(value));
    return result;
}

void NetworkScanner::start(const NetworkScanner::Options &options)
{
    m_cancelled.store(false);
    runScan(options);
}

void NetworkScanner::runScan(const Options &options)
{
    QString error;
    const QStringList addresses = rangeAddresses(options.startIp, options.endIp,
                                                4096, &error);
    if (addresses.isEmpty()) {
        emit finished(0, error);
        return;
    }

    emit stageChanged(QStringLiteral("Поиск узлов в диапазоне…"));
    const QString nmap = findNmapExecutable();
    const QString ping = QStandardPaths::findExecutable(QStringLiteral("ping"));
    if (nmap.isEmpty() && ping.isEmpty()) {
        emit finished(0, QStringLiteral("Не найдены утилиты nmap и ping. "
                                        "Установите nmap для полноценного сканирования."));
        return;
    }
    QHash<QString, Host> hosts;

    QStringList up;
    if (!nmap.isEmpty()) {
        up = discoverWithNmap(addresses, &hosts, &error);
        if (up.isEmpty() && !m_cancelled.load()) {
            emit stageChanged(QStringLiteral("nmap не обнаружил узлы, пробуем ping…"));
            up = discoverWithPing(addresses);
        }
    } else {
        emit stageChanged(QStringLiteral("nmap не найден, используется ping…"));
        up = discoverWithPing(addresses);
    }

    if (m_cancelled.load()) {
        emit finished(0, QStringLiteral("Сканирование отменено."));
        return;
    }
    if (up.isEmpty()) {
        emit finished(0, error.isEmpty()
                             ? QStringLiteral("В диапазоне не найдено активных узлов.")
                             : error);
        return;
    }

    for (const QString &ip : up) {
        if (!hosts.contains(ip)) {
            Host host;
            host.ip = ip;
            hosts.insert(ip, host);
        }
    }
    mergeArp(&hosts);

    // nmap без root часто не оставляет MAC в своём XML. Для узлов
    // локального сегмента 'прогреваем' ARP коротким ping-запросом,
    // иначе тип устройства по OUI определить нельзя. Для удалённых
    // подсетей MAC не запрашиваем - там в ARP был бы MAC шлюза.
    QVector<QString> needArp;
    for (auto it = hosts.constBegin(); it != hosts.constEnd(); ++it) {
        if (it.value().mac.isEmpty() && isLocalIpv4(it.key()))
            needArp.append(it.key());
    }
    if (!needArp.isEmpty() && !m_cancelled.load()) {
        const QString pingExe = QStandardPaths::findExecutable(QStringLiteral("ping"));
        if (!pingExe.isEmpty()) {
            emit stageChanged(QStringLiteral("Уточнение MAC-адресов…"));
            std::atomic<int> next{0};
            const int workers = std::max(4, std::min(32, QThread::idealThreadCount() * 2));
            std::vector<std::thread> pool;
            pool.reserve(workers);
            for (int i = 0; i < workers; ++i) {
                pool.emplace_back([&]() {
                    while (!m_cancelled.load()) {
                        const int index = next.fetch_add(1);
                        if (index >= needArp.size())
                            break;
                        runProcess(pingExe,
                                   pingInvocation(needArp.at(index)).args,
                                   2500, &m_cancelled);
                    }
                });
            }
            for (std::thread &thread : pool)
                thread.join();
            mergeArp(&hosts);
        }
    }

    QVector<Host> ordered;
    ordered.reserve(hosts.size());
    for (auto it = hosts.constBegin(); it != hosts.constEnd(); ++it)
        ordered.append(it.value());
    std::sort(ordered.begin(), ordered.end(), [](const Host &a, const Host &b) {
        quint32 ia = 0;
        quint32 ib = 0;
        parseIpv4(a.ip, &ia);
        parseIpv4(b.ip, &ib);
        return ia < ib;
    });
    for (const Host &host : ordered) {
        if (m_cancelled.load())
            break;
        emit hostDiscovered(host);
    }

    if (options.serviceScan && !nmap.isEmpty() && !m_cancelled.load()) {
        emit stageChanged(QStringLiteral("Определение сервисов (nmap -sV)…"));
        scanServices(&hosts);
        QVector<Host> afterService;
        for (auto it = hosts.constBegin(); it != hosts.constEnd(); ++it)
            afterService.append(it.value());
        std::sort(afterService.begin(), afterService.end(), [](const Host &a, const Host &b) {
            quint32 ia = 0;
            quint32 ib = 0;
            parseIpv4(a.ip, &ia);
            parseIpv4(b.ip, &ib);
            return ia < ib;
        });
        for (const Host &host : afterService) {
            if (m_cancelled.load())
                break;
            emit hostUpdated(host);
        }
    }

    if (!m_cancelled.load()) {
        emit stageChanged(options.snmp ? QStringLiteral("Опрос SNMP и определение имён…")
                                       : QStringLiteral("Определение имён узлов…"));
        QVector<Host> forEnrich;
        for (auto it = hosts.constBegin(); it != hosts.constEnd(); ++it)
            forEnrich.append(it.value());
        std::sort(forEnrich.begin(), forEnrich.end(), [](const Host &a, const Host &b) {
            quint32 ia = 0;
            quint32 ib = 0;
            parseIpv4(a.ip, &ia);
            parseIpv4(b.ip, &ib);
            return ia < ib;
        });
        enrichHosts(&forEnrich, options);
    }

    emit finished(hosts.size(),
                  m_cancelled.load() ? QStringLiteral("Сканирование отменено.") : QString());
}

QStringList NetworkScanner::discoverWithNmap(const QStringList &addresses,
                                             QHash<QString, Host> *hosts,
                                             QString *error)
{
    const QString nmap = findNmapExecutable();
    if (nmap.isEmpty()) {
        if (error)
            *error = QStringLiteral("nmap не найден.");
        return QStringList();
    }

    QTemporaryFile input(QDir::tempPath() + QStringLiteral("/bko-netscan-XXXXXX.txt"));
    if (!input.open()) {
        if (error)
            *error = QStringLiteral("Не удалось создать временный файл для nmap.");
        return QStringList();
    }
    {
        QTextStream out(&input);
        for (const QString &ip : addresses)
            out << ip << '\n';
    }
    input.close();

    const QStringList args = {
        QStringLiteral("-sn"),
        QStringLiteral("-R"),
        QStringLiteral("-T4"),
        QStringLiteral("--max-retries"), QStringLiteral("1"),
        QStringLiteral("-oX"), QStringLiteral("-"),
        QStringLiteral("-iL"), input.fileName()
    };
    const ProcessResult result = runProcess(nmap, args, 300000, &m_cancelled);
    if (result.cancelled)
        return QStringList();
    if (result.out.isEmpty()) {
        if (error)
            *error = result.error.isEmpty()
                         ? QStringLiteral("nmap не вернул результаты.")
                         : result.error;
        return QStringList();
    }

    parseNmapXml(result.out, hosts, false);
    QStringList up;
    for (auto it = hosts->constBegin(); it != hosts->constEnd(); ++it) {
        if (!it.value().ip.isEmpty())
            up << it.value().ip;
    }
    std::sort(up.begin(), up.end(), [](const QString &a, const QString &b) {
        quint32 ia = 0;
        quint32 ib = 0;
        parseIpv4(a, &ia);
        parseIpv4(b, &ib);
        return ia < ib;
    });
    return up;
}

QStringList NetworkScanner::discoverWithPing(const QStringList &addresses)
{
    const QString ping = QStandardPaths::findExecutable(QStringLiteral("ping"));
    if (ping.isEmpty())
        return QStringList();

    QVector<QString> found;
    std::mutex mutex;
    std::atomic<int> next{0};
    const int workers = std::max(4, std::min(32, QThread::idealThreadCount() * 2));

    auto worker = [&]() {
        while (!m_cancelled.load()) {
            const int index = next.fetch_add(1);
            if (index >= addresses.size())
                break;
            const PingInvocation invocation = pingInvocation(addresses.at(index));
            QProcess process;
            process.start(ping, invocation.args);
            if (!process.waitForStarted(2000))
                continue;
            if (!process.waitForFinished(invocation.finishTimeoutMs)) {
                process.kill();
                process.waitForFinished(500);
                continue;
            }
            if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
                std::lock_guard<std::mutex> lock(mutex);
                found.append(addresses.at(index));
            }
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(workers));
    for (int i = 0; i < workers; ++i)
        threads.emplace_back(worker);
    for (std::thread &thread : threads)
        thread.join();

    QStringList result;
    for (const QString &ip : found)
        result << ip;
    std::sort(result.begin(), result.end(), [](const QString &a, const QString &b) {
        quint32 ia = 0;
        quint32 ib = 0;
        parseIpv4(a, &ia);
        parseIpv4(b, &ib);
        return ia < ib;
    });
    return result;
}

namespace {

QHash<QString, QString> parseLinuxArpOutput(const QString &content)
{
    QHash<QString, QString> result;
    const QStringList lines = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (int lineIndex = 1; lineIndex < lines.size(); ++lineIndex) {
        const QString line = lines.at(lineIndex).trimmed();
        const QStringList fields = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                              Qt::SkipEmptyParts);
        if (fields.size() < 4)
            continue;
        const QString ip = fields.at(0);
        const QString flags = fields.at(2);
        const QString mac = normalizeMac(fields.at(3));
        if (mac.isEmpty() || mac == QStringLiteral("00:00:00:00:00:00"))
            continue;
        if (flags == QStringLiteral("0x0"))
            continue;
        result.insert(ip, mac);
    }
    return result;
}

/** Вывод `arp -a` в Windows:
 *    Internet Address      Physical Address      Type
 *    192.168.1.1           aa-bb-cc-dd-ee-ff     dynamic
 *  Заголовки и строки интерфейсов отсеиваются проверкой IPv4. */
QHash<QString, QString> parseWindowsArpOutput(const QString &content)
{
    QHash<QString, QString> result;
    const QStringList lines = content.split(
        QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        const QStringList fields = rawLine.trimmed().split(
            QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (fields.size() < 2)
            continue;
        if (!parseIpv4(fields.at(0), nullptr))
            continue;
        const QString mac = normalizeMac(fields.at(1));
        if (mac.isEmpty() || mac == QStringLiteral("00:00:00:00:00:00"))
            continue;
        result.insert(fields.at(0), mac);
    }
    return result;
}

/** Вывод `arp -an` в macOS/BSD:
 *    ? (192.168.1.1) at aa:bb:cc:dd:ee:ff on en0 ifscope [ethernet] */
QHash<QString, QString> parseBsdArpOutput(const QString &content)
{
    QHash<QString, QString> result;
    static const QRegularExpression re(QStringLiteral(
        "\\(([0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+)\\)\\s+at\\s+([0-9A-Fa-f:]+)"));
    const QStringList lines = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QRegularExpressionMatch match = re.match(line);
        if (!match.hasMatch())
            continue;
        const QString mac = normalizeMac(match.captured(2));
        if (mac.isEmpty() || mac == QStringLiteral("00:00:00:00:00:00"))
            continue;
        result.insert(match.captured(1), mac);
    }
    return result;
}

QHash<QString, QString> arpTableFromCommand(const QString &executable,
                                            const QStringList &args,
                                            bool bsdFormat)
{
    const QString exe = QStandardPaths::findExecutable(executable);
    if (exe.isEmpty())
        return QHash<QString, QString>();
    const ProcessResult run = runProcess(exe, args, 5000, nullptr);
    if (!run.started || run.out.isEmpty())
        return QHash<QString, QString>();
    const QString content = QString::fromLocal8Bit(run.out);
    return bsdFormat ? parseBsdArpOutput(content)
                     : parseWindowsArpOutput(content);
}

} // namespace

QHash<QString, QString> NetworkScanner::arpTable()
{
    switch (currentPlatform()) {
    case ScanPlatform::Linux: {
        QFile file(QStringLiteral("/proc/net/arp"));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return QHash<QString, QString>();
        // /proc/net/arp сообщает size() == 0, поэтому QTextStream::atEnd()
        // сразу возвращает true. Читаем файл целиком и разбираем строки сами.
        return parseLinuxArpOutput(QString::fromLocal8Bit(file.readAll()));
    }
    case ScanPlatform::Windows:
        return arpTableFromCommand(QStringLiteral("arp"),
                                   { QStringLiteral("-a") }, false);
    case ScanPlatform::MacOs:
        return arpTableFromCommand(QStringLiteral("arp"),
                                   { QStringLiteral("-an") }, true);
    case ScanPlatform::Other:
    default:
        return arpTableFromCommand(QStringLiteral("arp"),
                                   { QStringLiteral("-an") }, true);
    }
}

void NetworkScanner::mergeArp(QHash<QString, Host> *hosts) const
{
    const QHash<QString, QString> table = arpTable();
    for (auto it = table.constBegin(); it != table.constEnd(); ++it) {
        auto hostIt = hosts->find(it.key());
        if (hostIt == hosts->end())
            continue;
        if (hostIt.value().mac.isEmpty()) {
            hostIt.value().mac = it.value();
            if (hostIt.value().macVendor.isEmpty())
                hostIt.value().macVendor = vendorForMac(it.value());
        }
    }
}

void NetworkScanner::parseNmapXml(const QByteArray &xmlData,
                                  QHash<QString, Host> *hosts,
                                  bool servicesPhase) const
{
    QXmlStreamReader xml(xmlData);
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != QStringLiteral("host"))
            continue;

        Host host;
        bool up = false;
        QString currentPort;
        QString currentProto;
        bool currentPortOpen = false;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isEndElement() && xml.name() == QStringLiteral("host"))
                break;
            if (xml.isEndElement() && xml.name() == QStringLiteral("port")) {
                currentPort.clear();
                currentProto.clear();
                currentPortOpen = false;
                continue;
            }
            if (!xml.isStartElement())
                continue;

            const QString name = xml.name().toString();
            if (name == QStringLiteral("status")) {
                if (xml.attributes().value(QStringLiteral("state")) == QStringLiteral("up"))
                    up = true;
            } else if (name == QStringLiteral("address")) {
                const QString addrType = xml.attributes().value(QStringLiteral("addrtype")).toString();
                const QString addr = xml.attributes().value(QStringLiteral("addr")).toString();
                if (addrType == QStringLiteral("ipv4") && host.ip.isEmpty())
                    host.ip = addr;
                else if (addrType == QStringLiteral("mac")) {
                    host.mac = normalizeMac(addr);
                    host.macVendor = xml.attributes().value(QStringLiteral("vendor")).toString().trimmed();
                }
            } else if (name == QStringLiteral("hostname")) {
                if (host.hostname.isEmpty())
                    host.hostname = xml.attributes().value(QStringLiteral("name")).toString().trimmed();
            } else if (name == QStringLiteral("port")) {
                currentPort = xml.attributes().value(QStringLiteral("portid")).toString();
                currentProto = xml.attributes().value(QStringLiteral("protocol")).toString();
                currentPortOpen = false;
            } else if (name == QStringLiteral("state") && !currentPort.isEmpty()) {
                const QString state = xml.attributes().value(QStringLiteral("state")).toString();
                currentPortOpen = (state == QStringLiteral("open")
                                   || state == QStringLiteral("open|filtered"));
            } else if (name == QStringLiteral("service") && !currentPort.isEmpty()
                       && currentPortOpen) {
                QString service = currentPort + QLatin1Char('/')
                    + (currentProto.isEmpty() ? QStringLiteral("tcp") : currentProto);
                const QString serviceName = xml.attributes().value(QStringLiteral("name")).toString();
                const QString product = xml.attributes().value(QStringLiteral("product")).toString();
                const QString version = xml.attributes().value(QStringLiteral("version")).toString();
                if (!serviceName.isEmpty())
                    service += QLatin1Char(' ') + serviceName;
                if (!product.isEmpty()) {
                    service += QStringLiteral(" (") + product;
                    if (!version.isEmpty())
                        service += QLatin1Char(' ') + version;
                    service += QLatin1Char(')');
                }
                if (!host.services.contains(service))
                    host.services += (host.services.isEmpty() ? QString() : QStringLiteral("; ")) + service;
                if (host.model.isEmpty() && !product.isEmpty()) {
                    host.model = product;
                    if (!version.isEmpty())
                        host.model += QLatin1Char(' ') + version;
                }
            }
        }

        if (!up || host.ip.isEmpty())
            continue;
        if (host.macVendor.isEmpty() && !host.mac.isEmpty())
            host.macVendor = vendorForMac(host.mac);

        auto it = hosts->find(host.ip);
        if (it == hosts->end()) {
            hosts->insert(host.ip, host);
        } else {
            Host &dst = it.value();
            if (dst.mac.isEmpty())
                dst.mac = host.mac;
            if (dst.macVendor.isEmpty())
                dst.macVendor = host.macVendor;
            if (dst.hostname.isEmpty())
                dst.hostname = host.hostname;
            if (dst.model.isEmpty())
                dst.model = host.model;
            if (!host.services.isEmpty()) {
                if (!dst.services.isEmpty())
                    dst.services += QStringLiteral("; ");
                dst.services += host.services;
            }
            if (!servicesPhase && dst.ip.isEmpty())
                dst.ip = host.ip;
        }
    }
}

void NetworkScanner::scanServices(QHash<QString, Host> *hosts)
{
    const QString nmap = findNmapExecutable();
    if (nmap.isEmpty() || hosts->isEmpty())
        return;

    QTemporaryFile input(QDir::tempPath() + QStringLiteral("/bko-netscan-svc-XXXXXX.txt"));
    if (!input.open())
        return;
    {
        QTextStream out(&input);
        for (auto it = hosts->constBegin(); it != hosts->constEnd(); ++it)
            out << it.key() << '\n';
    }
    input.close();

    const QStringList args = {
        QStringLiteral("-sT"),
        QStringLiteral("-sV"),
        QStringLiteral("--version-light"),
        QStringLiteral("-T4"),
        QStringLiteral("--max-retries"), QStringLiteral("1"),
        QStringLiteral("--host-timeout"), QStringLiteral("12s"),
        QStringLiteral("-p"), QStringLiteral("21,22,23,80,139,443,445,515,631,3389,9100"),
        QStringLiteral("-oX"), QStringLiteral("-"),
        QStringLiteral("-iL"), input.fileName()
    };
    const ProcessResult result = runProcess(nmap, args, 900000, &m_cancelled);
    if (result.cancelled || result.out.isEmpty())
        return;
    parseNmapXml(result.out, hosts, true);
}

void NetworkScanner::enrichHosts(QVector<Host> *hosts, const Options &options)
{
    if (hosts->isEmpty())
        return;

    const int workers = std::max(4, std::min(16, QThread::idealThreadCount() * 2));
    std::atomic<int> next{0};
    std::atomic<int> done{0};

    auto worker = [&]() {
        while (!m_cancelled.load()) {
            const int index = next.fetch_add(1);
            if (index >= hosts->size())
                break;
            enrichHost(&(*hosts)[index], options);
            emit hostUpdated((*hosts)[index]);
            emit progressChanged(done.fetch_add(1) + 1, hosts->size());
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(workers));
    for (int i = 0; i < workers; ++i)
        threads.emplace_back(worker);
    for (std::thread &thread : threads)
        thread.join();
}

void NetworkScanner::enrichHost(Host *host, const Options &options)
{
    if (!host || m_cancelled.load())
        return;

    QString snmpType;
    if (options.snmp) {
        const QStringList oids = {
            QStringLiteral("1.3.6.1.2.1.1.1.0"),   // sysDescr
            QStringLiteral("1.3.6.1.2.1.1.2.0"),   // sysObjectID
            QStringLiteral("1.3.6.1.2.1.1.5.0"),   // sysName
            QStringLiteral("1.3.6.1.2.1.1.6.0"),   // sysLocation
            QStringLiteral("1.3.6.1.2.1.33.1.1.1.0"), // upsIdentManufacturer
            QStringLiteral("1.3.6.1.2.1.33.1.1.2.0"), // upsIdentModel
            QStringLiteral("1.3.6.1.2.1.33.1.1.3.0"), // upsIdentName
            QStringLiteral("1.3.6.1.2.1.25.3.2.1.3.1"), // hrDeviceDescr.1
            QStringLiteral("1.3.6.1.2.1.43.5.1.1.16.1"), // prtGeneralPrinterName.1
            QStringLiteral("1.3.6.1.2.1.47.1.1.1.1.12.1"), // entPhysicalMfgName.1
            QStringLiteral("1.3.6.1.2.1.47.1.1.1.1.13.1")  // entPhysicalModelName.1
        };
        QHash<QString, QString> values;
        if (snmpGet(host->ip, options.community, oids, options.timeoutMs,
                    &values, options.snmpPort, &m_cancelled)) {
            host->snmpResponded = true;
            auto val = [&values](const char *oid) {
                return cleanText(values.value(QString::fromLatin1(oid)), 300);
            };
            const QString sysDescr = val("1.3.6.1.2.1.1.1.0");
            const QString sysName = val("1.3.6.1.2.1.1.5.0");
            const QString sysObjectId = val("1.3.6.1.2.1.1.2.0");
            const QString upsMfr = val("1.3.6.1.2.1.33.1.1.1.0");
            const QString upsModel = val("1.3.6.1.2.1.33.1.1.2.0");
            const QString upsName = val("1.3.6.1.2.1.33.1.1.3.0");
            const QString hrDescr = val("1.3.6.1.2.1.25.3.2.1.3.1");
            const QString prtName = val("1.3.6.1.2.1.43.5.1.1.16.1");
            const QString entMfr = val("1.3.6.1.2.1.47.1.1.1.1.12.1");
            const QString entModel = val("1.3.6.1.2.1.47.1.1.1.1.13.1");

            if (!sysDescr.isEmpty())
                host->snmpInfo = sysDescr;
            if (host->hostname.isEmpty() && !sysName.isEmpty())
                host->hostname = sysName;
            if (!upsMfr.isEmpty())
                host->manufacturer = upsMfr;
            if (!upsModel.isEmpty())
                host->model = upsModel;
            if (host->hostname.isEmpty() && !upsName.isEmpty())
                host->hostname = upsName;
            if (host->model.isEmpty() && !entModel.isEmpty())
                host->model = entModel;
            if (host->manufacturer.isEmpty() && !entMfr.isEmpty())
                host->manufacturer = entMfr;
            if (host->model.isEmpty() && !hrDescr.isEmpty())
                host->model = hrDescr;
            if (host->hostname.isEmpty() && !prtName.isEmpty())
                host->hostname = prtName;

            const QString snmpText = (sysDescr + QLatin1Char(' ') + hrDescr
                                      + QLatin1Char(' ') + prtName).toLower();
            if (!upsMfr.isEmpty() || !upsModel.isEmpty())
                snmpType = QStringLiteral("ups");
            else if (!prtName.isEmpty()
                     || snmpText.contains(QStringLiteral("printer"))
                     || snmpText.contains(QStringLiteral("laserjet"))
                     || snmpText.contains(QStringLiteral("jetdirect"))
                     || snmpText.contains(QStringLiteral("workcentre"))
                     || snmpText.contains(QStringLiteral("mfp")))
                snmpType = QStringLiteral("printer");
            if (!sysObjectId.isEmpty() && host->manufacturer.isEmpty()) {
                if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.9.")))
                    host->manufacturer = QStringLiteral("Cisco");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.11.")))
                    host->manufacturer = QStringLiteral("HP");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.253.")))
                    host->manufacturer = QStringLiteral("Xerox");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.367.")))
                    host->manufacturer = QStringLiteral("Kyocera");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.318.")))
                    host->manufacturer = QStringLiteral("APC");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.534.")))
                    host->manufacturer = QStringLiteral("Eaton");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.890.")))
                    host->manufacturer = QStringLiteral("Zyxel");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.14988.")))
                    host->manufacturer = QStringLiteral("MikroTik");
                else if (sysObjectId.startsWith(QStringLiteral("1.3.6.1.4.1.4413.")))
                    host->manufacturer = QStringLiteral("Ubiquiti");
            }
        }
    }

    host->type = typeFromServices(*host);
    if (!snmpType.isEmpty())
        host->type = snmpType;
    if (isOwnIpv4(host->ip)) {
        // Сканирующая машина - рабочее место администратора, даже если
        // на ней открыт SSH или не видны порты 445/3389.
        host->type = QStringLiteral("pc");
        if (host->hostname.isEmpty() || host->hostname == host->ip)
            host->hostname = QHostInfo::localHostName();
    }
    if (host->manufacturer.isEmpty())
        host->manufacturer = host->macVendor;
    if (host->model.isEmpty() && !host->snmpInfo.isEmpty()
        && (host->type == QStringLiteral("printer")
            || host->type == QStringLiteral("ups")
            || host->type == QStringLiteral("network")))
        host->model = cleanText(host->snmpInfo, 120);
    if (!host->hostname.isEmpty() && host->hostname == host->ip)
        host->hostname.clear();
    if (host->hostname.isEmpty() && !host->ip.isEmpty()
        && (host->type == QStringLiteral("pc") || host->type == QStringLiteral("server"))) {
        host->hostname = netbiosName(host->ip, 2500);
    }

    host->typeName = detectTypeName(host->type, host->model,
                                    host->snmpInfo + QLatin1Char(' ')
                                        + host->manufacturer + QLatin1Char(' ')
                                        + host->macVendor);
    host->model = cleanText(host->model, 200);
    host->manufacturer = cleanText(host->manufacturer, 120);
    host->hostname = cleanText(host->hostname, 120);
    host->services = cleanText(host->services, 300);
    host->snmpInfo = cleanText(host->snmpInfo, 300);
}

QString NetworkScanner::netbiosName(const QString &ip, int timeoutMs)
{
    QString program;
    QStringList args;
    switch (currentPlatform()) {
    case ScanPlatform::Windows:
        // nbtstat входит в состав Windows; формат строк <00> UNIQUE
        // разбирает тот же netbiosNameFromOutput().
        program = QStandardPaths::findExecutable(QStringLiteral("nbtstat"));
        args = { QStringLiteral("-A"), ip };
        break;
    case ScanPlatform::Linux:
    case ScanPlatform::MacOs:
    case ScanPlatform::Other:
    default:
        program = QStandardPaths::findExecutable(QStringLiteral("nmblookup"));
        args = { QStringLiteral("-A"), ip };
        break;
    }
    if (program.isEmpty())
        return QString();
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(1500))
        return QString();
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(500);
        return QString();
    }
    return netbiosNameFromOutput(QString::fromLocal8Bit(process.readAllStandardOutput()));
}

QString NetworkScanner::detectTypeName(const QString &type, const QString &model,
                                       const QString &descr)
{
    const QString text = (model + QLatin1Char(' ') + descr).toLower();
    if (type == QStringLiteral("pc")) {
        if (text.contains(QStringLiteral("ноутбук"))
            || text.contains(QStringLiteral("laptop"))
            || text.contains(QStringLiteral("notebook")))
            return QStringLiteral("Ноутбук");
        return QStringLiteral("АРМ (Рабочая станция)");
    }
    if (type == QStringLiteral("server"))
        return QStringLiteral("Сервер");
    if (type == QStringLiteral("printer")) {
        if (text.contains(QStringLiteral("мфу"))
            || text.contains(QStringLiteral("mfp"))
            || text.contains(QStringLiteral("mfu"))
            || text.contains(QStringLiteral("multifunction")))
            return QStringLiteral("МФУ");
        return QStringLiteral("Принтер");
    }
    if (type == QStringLiteral("ups"))
        return QStringLiteral("ИБП");
    if (type == QStringLiteral("network")) {
        if (text.contains(QStringLiteral("router"))
            || text.contains(QStringLiteral("маршрутизатор")))
            return QStringLiteral("Маршрутизатор");
        if (text.contains(QStringLiteral("камера"))
            || text.contains(QStringLiteral("camera"))
            || text.contains(QStringLiteral("hikvision"))
            || text.contains(QStringLiteral("dahua"))
            || text.contains(QStringLiteral("axis"))
            || text.contains(QStringLiteral("ipc")))
            return QStringLiteral("IP камера");
        return QStringLiteral("Коммутатор");
    }
    return QStringLiteral("Прочее оборудование");
}

QString NetworkScanner::cleanText(const QString &text, int maxLen)
{
    return ::cleanText(text, maxLen);
}

QString NetworkScanner::vendorForMac(const QString &mac)
{
    return ::vendorForMac(mac);
}

bool NetworkScanner::snmpGet(const QString &ip, const QString &community,
                             const QStringList &oids, int timeoutMs,
                             QHash<QString, QString> *values,
                             quint16 port, const std::atomic_bool *cancelled)
{
    if (ip.isEmpty() || oids.isEmpty())
        return false;
    for (int version : { 1, 0 }) {
        QHash<QString, QString> parsed;
        if (snmpGetOnce(ip, community, oids, timeoutMs, version,
                        &parsed, port, cancelled)) {
            if (values)
                *values = parsed;
            return true;
        }
        if (cancelled && cancelled->load())
            return false;
    }
    return false;
}

bool NetworkScanner::snmpWalkRaw(const QString &ip, const QString &community,
                                 const QString &rootOid, int timeoutMs,
                                 QHash<QString, SnmpRawValue> *values,
                                 quint16 port,
                                 const std::atomic_bool *cancelled,
                                 int maxRows)
{
    if (ip.isEmpty() || rootOid.isEmpty() || maxRows <= 0)
        return false;

    for (int version : { 1, 0 }) {
        QHash<QString, SnmpRawValue> parsed;
        QString current = rootOid;
        bool failed = false;

        for (int row = 0; row < maxRows; ++row) {
            if (cancelled && cancelled->load())
                return false;

            QVector<SnmpVarBindRaw> varbinds;
            int status = 0;
            if (!snmpExchangeOnce(ip, community, { current }, timeoutMs, version,
                                  0xA1, &varbinds, &status, port, cancelled)) {
                failed = true;
                break;
            }

            // SNMPv1 на конце таблицы отвечает noSuchName (2).
            if (status == 2)
                break;
            if (status != 0 || varbinds.isEmpty()) {
                failed = true;
                break;
            }

            const SnmpVarBindRaw &vb = varbinds.first();
            if (vb.tag == 0x80 || vb.tag == 0x81 || vb.tag == 0x82)
                break;
            // Агент вернул OID вне запрошенного поддерева - обход закончен.
            if (!oidUnderRoot(vb.oid, rootOid)
                || compareOid(vb.oid, current) <= 0)
                break;

            SnmpRawValue raw;
            raw.tag = vb.tag;
            raw.value = vb.value;
            parsed.insert(vb.oid, raw);
            current = vb.oid;
        }

        if (!failed) {
            if (values)
                *values = parsed;
            return true;
        }
        if (cancelled && cancelled->load())
            return false;
    }
    return false;
}

bool NetworkScanner::snmpWalk(const QString &ip, const QString &community,
                              const QString &rootOid, int timeoutMs,
                              QHash<QString, QString> *values,
                              quint16 port, const std::atomic_bool *cancelled,
                              int maxRows)
{
    QHash<QString, SnmpRawValue> raw;
    if (!snmpWalkRaw(ip, community, rootOid, timeoutMs, &raw, port, cancelled,
                     maxRows))
        return false;

    if (values) {
        values->clear();
        for (auto it = raw.cbegin(); it != raw.cend(); ++it)
            values->insert(it.key(),
                           snmpValueString(it.value().tag, it.value().value));
    }
    return true;
}
