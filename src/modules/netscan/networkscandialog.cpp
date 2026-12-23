#include "networkscandialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QAbstractSocket>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QDateTime>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QThread>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

enum Column {
    ColSelect = 0,
    ColIp,
    ColMac,
    ColMacVendor,
    ColHostname,
    ColType,
    ColModel,
    ColManufacturer,
    ColServices,
    ColExisting,
    ColStatus,
    ColumnCount
};

QString normalizedMac(const QString &mac)
{
    QString hex;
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

QVariant nullIfEmpty(const QString &text)
{
    const QString trimmed = text.trimmed();
    return trimmed.isEmpty() ? QVariant() : QVariant(trimmed);
}

QString firstHostLabel(const QString &hostname)
{
    QString name = hostname.trimmed();
    if (name.endsWith(QLatin1Char('.')))
        name.chop(1);
    return name.section(QLatin1Char('.'), 0, 0);
}

} // namespace

NetworkScanDialog::NetworkScanDialog(QWidget *parent)
    : QDialog(parent)
{
    qRegisterMetaType<NetworkScanner::Options>("NetworkScanner::Options");
    qRegisterMetaType<NetworkScanner::Host>("NetworkScanner::Host");

    setupUi();
    prefillRange();

    m_thread = new QThread(this);
    m_scanner = new NetworkScanner;
    m_scanner->moveToThread(m_thread);

    connect(this, &NetworkScanDialog::startRequested,
            m_scanner, &NetworkScanner::start);
    connect(m_scanner, &NetworkScanner::stageChanged,
            this, &NetworkScanDialog::onStageChanged);
    connect(m_scanner, &NetworkScanner::progressChanged,
            this, &NetworkScanDialog::onProgressChanged);
    connect(m_scanner, &NetworkScanner::hostDiscovered,
            this, &NetworkScanDialog::onHostDiscovered);
    connect(m_scanner, &NetworkScanner::hostUpdated,
            this, &NetworkScanDialog::onHostUpdated);
    connect(m_scanner, &NetworkScanner::finished,
            this, &NetworkScanDialog::onScanFinished);
    m_thread->start();
}

NetworkScanDialog::~NetworkScanDialog()
{
    if (m_scanner)
        m_scanner->cancel();
    if (m_thread) {
        m_thread->quit();
        if (!m_thread->wait(5000)) {
            m_thread->terminate();
            m_thread->wait(1000);
        }
    }
    delete m_scanner;
    m_scanner = nullptr;
}

void NetworkScanDialog::setupUi()
{
    setWindowTitle(QStringLiteral("Опрос сети"));
    resize(1280, 760);

    auto *mainLayout = new QVBoxLayout(this);

    auto *paramsGroup = new QGroupBox(QStringLiteral("Диапазон и параметры"), this);
    auto *params = new QGridLayout(paramsGroup);

    m_startEdit = new QLineEdit(paramsGroup);
    m_startEdit->setPlaceholderText(QStringLiteral("192.168.1.1"));
    m_startEdit->setClearButtonEnabled(true);
    m_endEdit = new QLineEdit(paramsGroup);
    m_endEdit->setPlaceholderText(QStringLiteral("192.168.1.254"));
    m_endEdit->setClearButtonEnabled(true);
    m_communityEdit = new QLineEdit(QStringLiteral("public"), paramsGroup);
    m_communityEdit->setToolTip(QStringLiteral("SNMP v1/v2c community (обычно public)"));
    m_timeoutSpin = new QSpinBox(paramsGroup);
    m_timeoutSpin->setRange(200, 5000);
    m_timeoutSpin->setSingleStep(100);
    m_timeoutSpin->setValue(700);
    m_timeoutSpin->setSuffix(QStringLiteral(" мс"));
    m_timeoutSpin->setToolTip(QStringLiteral("Таймаут одного SNMP-запроса"));

    m_serviceCheck = new QCheckBox(QStringLiteral("Определять сервисы (nmap -sV)"), paramsGroup);
    m_serviceCheck->setChecked(true);
    m_serviceCheck->setToolTip(QStringLiteral("Определение открытых портов и моделей может занять время"));
    m_snmpCheck = new QCheckBox(QStringLiteral("Опрос SNMP"), paramsGroup);
    m_snmpCheck->setChecked(true);

    m_scanButton = new QPushButton(QStringLiteral("Сканировать"), paramsGroup);
    m_scanButton->setDefault(true);
    m_stopButton = new QPushButton(QStringLiteral("Остановить"), paramsGroup);
    m_stopButton->setEnabled(false);

    params->addWidget(new QLabel(QStringLiteral("Начало:"), paramsGroup), 0, 0);
    params->addWidget(m_startEdit, 0, 1);
    params->addWidget(new QLabel(QStringLiteral("Конец:"), paramsGroup), 0, 2);
    params->addWidget(m_endEdit, 0, 3);
    params->addWidget(m_scanButton, 0, 4);
    params->addWidget(new QLabel(QStringLiteral("SNMP community:"), paramsGroup), 1, 0);
    params->addWidget(m_communityEdit, 1, 1);
    params->addWidget(new QLabel(QStringLiteral("Таймаут:"), paramsGroup), 1, 2);
    params->addWidget(m_timeoutSpin, 1, 3);
    params->addWidget(m_stopButton, 1, 4);
    params->addWidget(m_serviceCheck, 2, 1);
    params->addWidget(m_snmpCheck, 2, 2);
    params->setColumnStretch(1, 1);
    params->setColumnStretch(3, 1);

    auto *note = new QLabel(
        QStringLiteral("Сканируйте только те сети, на которые у вас есть полномочия. "
                       "MAC-адреса видны только в локальном сегменте."),
        paramsGroup);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral(
        "QLabel { color: #8a6d3b; background: #fcf8e3; "
        "border: 1px solid #faebcc; border-radius: 4px; padding: 6px; }"));
    params->addWidget(note, 3, 0, 1, 5);

    mainLayout->addWidget(paramsGroup);

    auto *statusLayout = new QHBoxLayout;
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->setTextVisible(true);
    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setMinimumWidth(350);
    statusLayout->addWidget(m_progress, 1);
    statusLayout->addWidget(m_statusLabel, 2);
    mainLayout->addLayout(statusLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Выбор"),
        QStringLiteral("IP"),
        QStringLiteral("MAC"),
        QStringLiteral("Производитель MAC"),
        QStringLiteral("Имя"),
        QStringLiteral("Тип"),
        QStringLiteral("Модель"),
        QStringLiteral("Производитель"),
        QStringLiteral("Сервисы / SNMP"),
        QStringLiteral("В базе"),
        QStringLiteral("Статус")
    });
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColServices, QHeaderView::Stretch);
    m_table->setColumnWidth(ColSelect, 60);
    m_table->setColumnWidth(ColIp, 110);
    m_table->setColumnWidth(ColMac, 135);
    mainLayout->addWidget(m_table, 1);

    auto *buttons = new QHBoxLayout;
    m_selectAllButton = new QPushButton(QStringLiteral("Выбрать новые"), this);
    m_clearButton = new QPushButton(QStringLiteral("Снять выбор"), this);
    m_addButton = new QPushButton(QStringLiteral("Добавить выбранные"), this);
    m_ignoreButton = new QPushButton(QStringLiteral("Игнорировать выбранные"), this);
    m_closeButton = new QPushButton(QStringLiteral("Закрыть"), this);
    m_addButton->setEnabled(false);
    m_ignoreButton->setEnabled(false);
    auto *hint = new QLabel(
        QStringLiteral("Отметьте галочками новые узлы, затем <b>Добавить выбранные</b> "
                       "или <b>Игнорировать выбранные</b>."), this);
    hint->setStyleSheet(QStringLiteral("color: #666;"));
    buttons->addWidget(hint);
    buttons->addSpacing(12);
    buttons->addWidget(m_selectAllButton);
    buttons->addWidget(m_clearButton);
    buttons->addStretch(1);
    buttons->addWidget(m_addButton);
    buttons->addWidget(m_ignoreButton);
    buttons->addWidget(m_closeButton);
    mainLayout->addLayout(buttons);

    connect(m_scanButton, &QPushButton::clicked, this, &NetworkScanDialog::startScan);
    connect(m_stopButton, &QPushButton::clicked, this, &NetworkScanDialog::stopScan);
    connect(m_addButton, &QPushButton::clicked, this, &NetworkScanDialog::addSelected);
    connect(m_ignoreButton, &QPushButton::clicked, this, &NetworkScanDialog::ignoreSelected);
    connect(m_selectAllButton, &QPushButton::clicked, this, &NetworkScanDialog::selectAllNew);
    connect(m_clearButton, &QPushButton::clicked, this, &NetworkScanDialog::clearSelection);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    connect(m_table, &QTableWidget::itemChanged, this, &NetworkScanDialog::updateButtons);
}

void NetworkScanDialog::prefillRange()
{
    QString start = QStringLiteral("192.168.1.1");
    QString end = QStringLiteral("192.168.1.254");

    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || (flags & QNetworkInterface::IsLoopBack))
            continue;
        const QString ifaceName = iface.name().toLower();
        if (ifaceName.startsWith(QStringLiteral("docker"))
            || ifaceName.startsWith(QStringLiteral("veth"))
            || ifaceName.startsWith(QStringLiteral("br-"))
            || ifaceName.startsWith(QStringLiteral("virbr"))
            || ifaceName.startsWith(QStringLiteral("tun"))
            || ifaceName.startsWith(QStringLiteral("tap"))
            || ifaceName.startsWith(QStringLiteral("wg"))
            || ifaceName.startsWith(QStringLiteral("zt")))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const quint32 ip = entry.ip().toIPv4Address();
            const quint32 mask = entry.netmask().toIPv4Address();
            if (mask == 0 || ip == 0)
                continue;
            quint32 first = (ip & mask) + 1;
            quint32 last = (ip & mask) | (~mask);
            if (last > first)
                --last;
            if (first > last || last - first + 1 > 4096) {
                // Слишком большой сегмент - предлагаем привычный /24
                // вокруг локального адреса.
                first = (ip & 0xFFFFFF00u) + 1;
                last = (ip & 0xFFFFFF00u) | 0xFEu;
            }
            if (first > last)
                continue;

            QHostAddress a;
            QHostAddress b;
            a.setAddress(first);
            b.setAddress(last);
            start = a.toString();
            end = b.toString();
            m_startEdit->setText(start);
            m_endEdit->setText(end);
            return;
        }
    }

    m_startEdit->setText(start);
    m_endEdit->setText(end);
}

void NetworkScanDialog::startScan()
{
    if (m_scanning)
        return;

    QString error;
    if (!NetworkScanner::validateRange(m_startEdit->text(), m_endEdit->text(), &error)) {
        QMessageBox::warning(this, QStringLiteral("Сканирование сети"), error);
        return;
    }

    resetResults();
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(QStringLiteral("Запуск сканирования…"));
    m_progress->setRange(0, 0);

    NetworkScanner::Options options;
    options.startIp = m_startEdit->text().trimmed();
    options.endIp = m_endEdit->text().trimmed();
    options.community = m_communityEdit->text().trimmed();
    if (options.community.isEmpty())
        options.community = QStringLiteral("public");
    options.timeoutMs = m_timeoutSpin->value();
    options.serviceScan = m_serviceCheck->isChecked();
    options.snmp = m_snmpCheck->isChecked();

    setScanning(true);
    emit startRequested(options);
}

void NetworkScanDialog::stopScan()
{
    if (!m_scanning)
        return;
    m_stopButton->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("Остановка сканирования…"));
    if (m_scanner)
        m_scanner->cancel();
}

void NetworkScanDialog::onStageChanged(const QString &stage)
{
    if (m_scanning)
        m_statusLabel->setText(stage);
}

void NetworkScanDialog::onProgressChanged(int done, int total)
{
    if (total <= 0)
        return;
    if (m_progress->maximum() != total)
        m_progress->setRange(0, total);
    m_progress->setValue(done);
    if (m_scanning)
        m_statusLabel->setText(QStringLiteral("Опрос узлов: %1 из %2").arg(done).arg(total));
}

void NetworkScanDialog::onHostDiscovered(const NetworkScanner::Host &host)
{
    const int row = rowForIp(host.ip);
    if (row >= 0)
        updateHostRow(host);
    else
        addHostRow(host);
}

void NetworkScanDialog::onHostUpdated(const NetworkScanner::Host &host)
{
    const int row = rowForIp(host.ip);
    if (row < 0) {
        addHostRow(host);
        return;
    }

    RowInfo &info = m_rows[row];
    info.host = host;
    if (!info.added && !info.ignored) {
        QString label;
        const QString existing = findExisting(host, &label);
        if (!existing.isEmpty()) {
            info.existingId = existing;
            info.existingLabel = label;
            info.status = QStringLiteral("В базе");
        } else {
            info.existingId.clear();
            info.existingLabel.clear();
            info.status = QStringLiteral("Новое");
        }
    }
    refreshRow(row);
    updateButtons();
}

void NetworkScanDialog::onScanFinished(int found, const QString &error)
{
    m_scanning = false;
    setScanning(false);
    m_progress->setRange(0, 100);
    m_progress->setValue(error.isEmpty() ? 100 : 0);
    if (!error.isEmpty()) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #b00020;"));
        m_statusLabel->setText(error);
    } else {
        m_statusLabel->setStyleSheet(QString());
        m_statusLabel->setText(QStringLiteral("Готово: найдено узлов - %1.").arg(found));
    }
    updateButtons();
}

void NetworkScanDialog::addSelected()
{
    const int count = checkedNewCount();
    if (count <= 0)
        return;
    if (QMessageBox::question(this, QStringLiteral("Добавление техники"),
                              QStringLiteral("Добавить выбранные узлы в базу: %1?").arg(count),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;

    QStringList errors;
    int added = 0;
    for (int row = 0; row < m_rows.size(); ++row) {
        if (!isRowChecked(row))
            continue;
        RowInfo &info = m_rows[row];
        if (info.status != QStringLiteral("Новое") || info.added || info.ignored)
            continue;

        QString error;
        if (addHostToDatabase(info.host, &error)) {
            info.added = true;
            info.status = QStringLiteral("Добавлено");
            info.existingLabel = QStringLiteral("Добавлено из сканера");
            ++added;
        } else {
            QString label;
            const QString existing = findExisting(info.host, &label);
            if (!existing.isEmpty()) {
                info.existingId = existing;
                info.existingLabel = label;
                info.status = QStringLiteral("В базе");
            }
            errors << QStringLiteral("%1: %2").arg(info.host.ip, error);
        }
        refreshRow(row);
    }

    updateButtons();
    if (added > 0)
        m_statusLabel->setText(QStringLiteral("Добавлено карточек: %1.").arg(added));
    if (!errors.isEmpty()) {
        QString text = errors.mid(0, 8).join(QLatin1Char('\n'));
        if (errors.size() > 8)
            text += QStringLiteral("\n…");
        QMessageBox::warning(this, QStringLiteral("Добавление техники"), text);
    }
}

void NetworkScanDialog::ignoreSelected()
{
    int ignored = 0;
    for (int row = 0; row < m_rows.size(); ++row) {
        if (!isRowChecked(row))
            continue;
        RowInfo &info = m_rows[row];
        if (info.status != QStringLiteral("Новое") || info.added)
            continue;
        info.ignored = true;
        info.status = QStringLiteral("Игнорировано");
        refreshRow(row);
        ++ignored;
    }
    updateButtons();
    if (ignored > 0)
        m_statusLabel->setText(QStringLiteral("Игнорировано узлов: %1.").arg(ignored));
}

void NetworkScanDialog::selectAllNew()
{
    m_table->blockSignals(true);
    for (int row = 0; row < m_rows.size(); ++row) {
        const RowInfo &info = m_rows[row];
        if (info.status == QStringLiteral("Новое") && !info.added && !info.ignored)
            setRowChecked(row, true);
    }
    m_table->blockSignals(false);
    updateButtons();
}

void NetworkScanDialog::clearSelection()
{
    m_table->blockSignals(true);
    for (int row = 0; row < m_rows.size(); ++row)
        setRowChecked(row, false);
    m_table->blockSignals(false);
    updateButtons();
}

void NetworkScanDialog::updateButtons()
{
    const int checked = checkedNewCount();
    m_scanButton->setEnabled(!m_scanning);
    m_stopButton->setEnabled(m_scanning);
    m_addButton->setEnabled(!m_scanning && checked > 0);
    m_ignoreButton->setEnabled(!m_scanning && checked > 0);
    m_selectAllButton->setEnabled(!m_scanning && !m_rows.isEmpty());
    m_clearButton->setEnabled(!m_scanning && !m_rows.isEmpty());
}

void NetworkScanDialog::closeEvent(QCloseEvent *event)
{
    if (m_scanning) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Сканирование сети"),
            QStringLiteral("Идёт сканирование. Остановить его и закрыть окно?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
        if (m_scanner)
            m_scanner->cancel();
    }
    QDialog::closeEvent(event);
}

void NetworkScanDialog::resetResults()
{
    m_rows.clear();
    m_rowByIp.clear();
    m_table->setRowCount(0);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_statusLabel->clear();
    updateButtons();
}

void NetworkScanDialog::addHostRow(const NetworkScanner::Host &host)
{
    if (host.ip.isEmpty() || m_rowByIp.contains(host.ip))
        return;

    RowInfo info;
    info.host = host;
    QString label;
    const QString existing = findExisting(host, &label);
    if (!existing.isEmpty()) {
        info.existingId = existing;
        info.existingLabel = label;
        info.status = QStringLiteral("В базе");
    } else {
        info.status = QStringLiteral("Новое");
    }

    const int row = m_rows.size();
    m_rows.append(info);
    m_rowByIp.insert(host.ip, row);
    m_table->insertRow(row);
    refreshRow(row);
    updateButtons();
}

void NetworkScanDialog::updateHostRow(const NetworkScanner::Host &host)
{
    onHostUpdated(host);
}

void NetworkScanDialog::refreshRow(int row)
{
    if (row < 0 || row >= m_rows.size())
        return;
    RowInfo &info = m_rows[row];

    const bool wasChecked = isRowChecked(row);
    const bool checkable = (info.status == QStringLiteral("Новое")
                            && !info.added && !info.ignored);

    auto ensureItem = [this, row](int column) {
        QTableWidgetItem *item = m_table->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            m_table->setItem(row, column, item);
        }
        return item;
    };

    QTableWidgetItem *check = ensureItem(ColSelect);
    check->setFlags(checkable
                        ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable)
                        : (Qt::ItemIsEnabled | Qt::ItemIsSelectable));
    check->setCheckState(checkable && wasChecked ? Qt::Checked : Qt::Unchecked);
    check->setText(checkable ? QString() : QStringLiteral("-"));
    check->setTextAlignment(Qt::AlignCenter);
    check->setData(Qt::UserRole, info.host.ip);

    auto setCell = [&](int column, const QString &text) {
        QTableWidgetItem *item = ensureItem(column);
        item->setText(text);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    };

    setCell(ColIp, info.host.ip);
    setCell(ColMac, info.host.mac.isEmpty() ? QStringLiteral("-") : info.host.mac);
    setCell(ColMacVendor, info.host.macVendor.isEmpty() ? QStringLiteral("-")
                                                        : info.host.macVendor);
    setCell(ColHostname, info.host.hostname.isEmpty() ? QStringLiteral("-")
                                                      : info.host.hostname);
    setCell(ColType, info.host.typeName.isEmpty() ? QStringLiteral("-")
                                                  : info.host.typeName);
    setCell(ColModel, info.host.model.isEmpty() ? QStringLiteral("-") : info.host.model);
    setCell(ColManufacturer, info.host.manufacturer.isEmpty() ? QStringLiteral("-")
                                                              : info.host.manufacturer);

    QString services = info.host.services;
    if (!info.host.snmpInfo.isEmpty()) {
        if (!services.isEmpty())
            services += QStringLiteral("; ");
        services += QStringLiteral("SNMP: ") + info.host.snmpInfo;
    }
    setCell(ColServices, services.isEmpty() ? QStringLiteral("-") : services);
    ensureItem(ColServices)->setToolTip(services);

    setCell(ColExisting, info.existingLabel.isEmpty() ? QStringLiteral("-")
                                                      : info.existingLabel);
    setCell(ColStatus, info.status);

    QColor background = Qt::white;
    QColor foreground = Qt::black;
    if (info.status == QStringLiteral("В базе")) {
        background = QColor(232, 245, 233);
    } else if (info.status == QStringLiteral("Добавлено")) {
        background = QColor(238, 238, 238);
    } else if (info.status == QStringLiteral("Игнорировано")) {
        background = QColor(245, 245, 245);
        foreground = QColor(120, 120, 120);
    }

    for (int column = 0; column < ColumnCount; ++column) {
        QTableWidgetItem *item = ensureItem(column);
        item->setBackground(background);
        item->setForeground(foreground);
    }
}

int NetworkScanDialog::rowForIp(const QString &ip) const
{
    return m_rowByIp.value(ip, -1);
}

QString NetworkScanDialog::findExisting(const NetworkScanner::Host &host, QString *label) const
{
    auto makeLabel = [](const DbQuery &query, const QString &reason) {
        QString name = query.value(1).toString().trimmed();
        if (name.isEmpty())
            name = QStringLiteral("Без имени");
        QString result = name;
        const QString type = query.value(2).toString().trimmed();
        if (!type.isEmpty())
            result += QStringLiteral(" · ") + type;
        if (reason == QStringLiteral("mac")) {
            result += QStringLiteral(" · по MAC");
            const QString ip = query.value(3).toString().trimmed();
            if (!ip.isEmpty())
                result += QStringLiteral(", IP: ") + ip;
        } else if (reason == QStringLiteral("name")) {
            result += QStringLiteral(" · по имени");
        } else {
            result += QStringLiteral(" · по IP");
        }
        return result;
    };

    const QString nameExpr = QStringLiteral(
        "COALESCE(NULLIF(TRIM(e.network_name),''),"
        " NULLIF(TRIM(e.alias),''),"
        " NULLIF(TRIM(e.inventory_number),''),"
        " NULLIF(TRIM(e.model),''),"
        " 'Без имени')");

    if (!host.ip.isEmpty()) {
        DbQuery query = dbu::select(
            QStringLiteral(
                "SELECT e.id, %1, COALESCE(et.name,''), "
                "COALESCE(e.ip_address,''), COALESCE(e.mac_address,'') "
                "FROM equipment e "
                "LEFT JOIN equipment_types et ON et.id = e.type_id "
                "WHERE TRIM(COALESCE(e.ip_address,'')) = ? "
                "   OR EXISTS (SELECT 1 FROM network_interfaces ni "
                "              WHERE ni.equipment_id = e.id "
                "                AND TRIM(COALESCE(ni.ip_address,'')) = ?) "
                "ORDER BY CASE WHEN TRIM(COALESCE(e.ip_address,'')) = ? THEN 0 ELSE 1 END "
                "LIMIT 1").arg(nameExpr),
            { host.ip, host.ip, host.ip });
        if (query.next()) {
            if (label)
                *label = makeLabel(query, QStringLiteral("ip"));
            return query.value(0).toString();
        }
    }

    const QString mac = normalizedMac(host.mac);
    if (!mac.isEmpty()) {
        DbQuery query = dbu::select(
            QStringLiteral(
                "SELECT e.id, %1, COALESCE(et.name,''), "
                "COALESCE(e.ip_address,''), COALESCE(e.mac_address,'') "
                "FROM equipment e "
                "LEFT JOIN equipment_types et ON et.id = e.type_id "
                "WHERE LOWER(REPLACE(TRIM(COALESCE(e.mac_address,'')),'-',':')) = ? "
                "   OR EXISTS (SELECT 1 FROM network_interfaces ni "
                "              WHERE ni.equipment_id = e.id "
                "                AND LOWER(REPLACE(TRIM(COALESCE(ni.mac_address,'')),'-',':')) = ?) "
                "   OR EXISTS (SELECT 1 FROM network_ports np "
                "              WHERE np.equipment_id = e.id "
                "                AND LOWER(REPLACE(TRIM(COALESCE(np.mac,'')),'-',':')) = ?) "
                "LIMIT 1").arg(nameExpr),
            { mac, mac, mac });
        if (query.next()) {
            if (label)
                *label = makeLabel(query, QStringLiteral("mac"));
            return query.value(0).toString();
        }
    }

    const QString hostname = host.hostname.trimmed();
    if (!hostname.isEmpty() && hostname.compare(QStringLiteral("localhost"),
                                                Qt::CaseInsensitive) != 0) {
        const QString shortName = firstHostLabel(hostname);
        DbQuery query = dbu::select(
            QStringLiteral(
                "SELECT e.id, %1, COALESCE(et.name,''), "
                "COALESCE(e.ip_address,''), COALESCE(e.mac_address,'') "
                "FROM equipment e "
                "LEFT JOIN equipment_types et ON et.id = e.type_id "
                "WHERE TRIM(COALESCE(e.network_name,'')) = ? COLLATE NOCASE "
                "   OR TRIM(COALESCE(e.network_name,'')) = ? COLLATE NOCASE "
                "   OR TRIM(COALESCE(e.alias,'')) = ? COLLATE NOCASE "
                "LIMIT 1").arg(nameExpr),
            { hostname, shortName, hostname });
        if (query.next()) {
            if (label)
                *label = makeLabel(query, QStringLiteral("name"));
            return query.value(0).toString();
        }
    }

    return QString();
}

bool NetworkScanDialog::addHostToDatabase(const NetworkScanner::Host &host, QString *error)
{
    QString existingLabel;
    const QString existing = findExisting(host, &existingLabel);
    if (!existing.isEmpty()) {
        if (error)
            *error = QStringLiteral("уже есть в базе: %1").arg(existingLabel);
        return false;
    }

    const QString typeId = typeIdForHost(host);
    if (typeId.isEmpty()) {
        if (error)
            *error = QStringLiteral("не найден подходящий тип техники");
        return false;
    }

    QString category = dbu::scalar(
        QStringLiteral("SELECT category FROM equipment_types WHERE id = ?"),
        { typeId }).toString().trimmed();
    if (category.isEmpty())
        category = host.type.isEmpty() ? QStringLiteral("other") : host.type;

    const QString manufacturerId = manufacturerIdFor(host.manufacturer);
    const QString id = dbu::uuid();
    const QString community = m_communityEdit->text().trimmed().isEmpty()
        ? QStringLiteral("public") : m_communityEdit->text().trimmed();

    QStringList noteParts;
    noteParts << QStringLiteral("Добавлено сканером сети %1")
                     .arg(QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm")));
    if (!host.ip.isEmpty())
        noteParts << QStringLiteral("IP: %1").arg(host.ip);
    if (!host.mac.isEmpty())
        noteParts << QStringLiteral("MAC: %1").arg(host.mac);
    if (!host.macVendor.isEmpty())
        noteParts << QStringLiteral("производитель MAC: %1").arg(host.macVendor);
    if (!host.services.isEmpty())
        noteParts << QStringLiteral("сервисы: %1").arg(host.services);
    if (!host.snmpInfo.isEmpty())
        noteParts << QStringLiteral("SNMP: %1").arg(host.snmpInfo);
    const QString notes = noteParts.join(QStringLiteral("; "));

    const bool inserted = dbu::execute(
        QStringLiteral(
            "INSERT INTO equipment(id, type_id, category, model, manufacturer_id, "
            "network_name, ip_address, mac_address, status, snmp_enabled, "
            "snmp_community, notes, created_at, updated_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, 'working', ?, ?, ?, "
            "       CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)"),
        { id,
          typeId,
          category,
          nullIfEmpty(host.model),
          nullIfEmpty(manufacturerId),
          nullIfEmpty(host.hostname),
          nullIfEmpty(host.ip),
          nullIfEmpty(host.mac),
          host.snmpResponded ? 1 : 0,
          host.snmpResponded ? QVariant(community) : QVariant(),
          notes });
    if (!inserted) {
        if (error)
            *error = QStringLiteral("не удалось создать карточку техники");
        return false;
    }

    const QString interfaceId = dbu::uuid();
    dbu::execute(
        QStringLiteral(
            "INSERT INTO network_interfaces(id, equipment_id, name, ip_address, "
            "mac_address, notes) VALUES(?, ?, ?, ?, ?, ?)"),
        { interfaceId,
          id,
          host.hostname.isEmpty() ? QStringLiteral("Сеть") : host.hostname,
          nullIfEmpty(host.ip),
          nullIfEmpty(host.mac),
          QStringLiteral("Обнаружено сканером сети") });
    dbu::syncEquipmentIpAddress(id);

    DatabaseManager::instance().logAction(
        QStringLiteral("create"), QStringLiteral("equipment"), id,
        QStringLiteral("Сетевое сканирование: %1 (%2)")
            .arg(host.ip, host.typeName.isEmpty() ? QStringLiteral("тип не определён")
                                                   : host.typeName));
    return true;
}

QString NetworkScanDialog::typeIdForHost(const NetworkScanner::Host &host) const
{
    const QString preferred = host.typeName.trimmed();
    if (!preferred.isEmpty()) {
        const QVariant id = dbu::scalar(
            QStringLiteral("SELECT id FROM equipment_types WHERE name = ? COLLATE NOCASE"),
            { preferred });
        if (id.isValid())
            return id.toString();
    }

    QString category = host.type.trimmed();
    if (category.isEmpty())
        category = QStringLiteral("other");
    QVariant id = dbu::scalar(
        QStringLiteral("SELECT id FROM equipment_types WHERE category = ? "
                       "ORDER BY CASE WHEN id LIKE '00000000-%' THEN 0 ELSE 1 END, "
                       "         CASE WHEN name = 'Прочее оборудование' THEN 1 ELSE 0 END, "
                       "         name "
                       "LIMIT 1"),
        { category });
    if (id.isValid())
        return id.toString();

    id = dbu::scalar(QStringLiteral(
        "SELECT id FROM equipment_types WHERE name = 'Прочее оборудование' LIMIT 1"));
    if (id.isValid())
        return id.toString();

    id = dbu::scalar(QStringLiteral("SELECT id FROM equipment_types LIMIT 1"));
    return id.isValid() ? id.toString() : QString();
}

QString NetworkScanDialog::manufacturerIdFor(const QString &name) const
{
    const QString n = name.trimmed();
    if (n.isEmpty() || n.compare(QStringLiteral("Не указан"), Qt::CaseInsensitive) == 0)
        return QString();

    const QVariant existing = dbu::scalar(
        QStringLiteral("SELECT id FROM manufacturers WHERE name = ? COLLATE NOCASE"),
        { n });
    if (existing.isValid())
        return existing.toString();

    const QString id = dbu::uuid();
    if (!dbu::execute(QStringLiteral("INSERT INTO manufacturers(id, name) VALUES(?, ?)"),
                      { id, n }))
        return QString();

    DatabaseManager::instance().logAction(
        QStringLiteral("create"), QStringLiteral("manufacturer"), id,
        QStringLiteral("Автопополнение из сканера сети: %1").arg(n));
    return id;
}

bool NetworkScanDialog::isRowChecked(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return false;
    const QTableWidgetItem *item = m_table->item(row, ColSelect);
    return item && (item->flags() & Qt::ItemIsUserCheckable)
        && item->checkState() == Qt::Checked;
}

void NetworkScanDialog::setRowChecked(int row, bool checked)
{
    if (row < 0 || row >= m_rows.size())
        return;
    QTableWidgetItem *item = m_table->item(row, ColSelect);
    if (!item || !(item->flags() & Qt::ItemIsUserCheckable))
        return;
    item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
}

int NetworkScanDialog::checkedNewCount() const
{
    int count = 0;
    for (int row = 0; row < m_rows.size(); ++row) {
        const RowInfo &info = m_rows[row];
        if (info.status == QStringLiteral("Новое") && !info.added && !info.ignored
            && isRowChecked(row))
            ++count;
    }
    return count;
}

void NetworkScanDialog::setScanning(bool scanning)
{
    m_scanning = scanning;
    m_startEdit->setEnabled(!scanning);
    m_endEdit->setEnabled(!scanning);
    m_communityEdit->setEnabled(!scanning);
    m_timeoutSpin->setEnabled(!scanning);
    m_serviceCheck->setEnabled(!scanning);
    m_snmpCheck->setEnabled(!scanning);
    updateButtons();
}
