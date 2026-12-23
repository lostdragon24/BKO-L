#include "upsmonitorwidget.h"

#include "database/db_utils.h"

#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include <QtConcurrent>
#include "database/dbquery.h"

namespace {

const QColor kOkColor(QStringLiteral("#1b7f3a"));
const QColor kWarnColor(QStringLiteral("#b36b00"));
const QColor kBadColor(QStringLiteral("#b00020"));
const QColor kMutedColor(QStringLiteral("#777777"));

QString volts(double value)
{
    return value < 0.0
        ? QString()
        : QStringLiteral("%1 В").arg(QString::number(value, 'f', 1));
}

QString hertz(double value)
{
    return value < 0.0
        ? QString()
        : QStringLiteral("%1 Гц").arg(QString::number(value, 'f', 1));
}

QString minutes(int value)
{
    return value < 0
        ? QString()
        : QStringLiteral("%1 мин").arg(value);
}

} // namespace

UpsMonitorWidget::UpsMonitorWidget(QWidget *parent)
    : QGroupBox(QStringLiteral("🔋 Состояние ИБП (SNMP)      "), parent)
{
    setObjectName(QStringLiteral("upsMonitorGroup"));

    auto *layout = new QVBoxLayout(this);

    auto *header = new QHBoxLayout;
    m_info = new QLabel(this);
    m_info->setObjectName(QStringLiteral("upsMonitorInfo"));
    m_info->setWordWrap(true);
    m_info->setStyleSheet(QStringLiteral("color: #555;"));
    m_pollButton = new QPushButton(QStringLiteral("🔄 Опросить SNMP"), this);
    m_pollButton->setObjectName(QStringLiteral("upsPollButton"));
    m_pollButton->setToolTip(QStringLiteral(
        "Запросить заряд батареи, питание, напряжение и нагрузку по UPS MIB"));
    header->addWidget(m_info, 1);
    header->addWidget(m_pollButton);
    layout->addLayout(header);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("upsMetricsTable"));
    m_table->setColumnCount(2);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Параметр"), QStringLiteral("Значение")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    m_table->setMinimumHeight(150);
    m_table->setMaximumHeight(250);
    layout->addWidget(m_table);

    m_watcher = new QFutureWatcher<UpsSnapshot>(this);
    connect(m_watcher, &QFutureWatcher<UpsSnapshot>::finished,
            this, &UpsMonitorWidget::onPolled);
    connect(m_pollButton, &QPushButton::clicked,
            this, &UpsMonitorWidget::poll);

    setPollingUi(false);
}

void UpsMonitorWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
}

bool UpsMonitorWidget::readConfig(QStringList *ips, QString *community,
                                  bool *enabled) const
{
    if (ips)
        ips->clear();
    if (community)
        community->clear();
    if (enabled)
        *enabled = false;
    if (m_equipmentId.isEmpty())
        return false;

    DbQuery q = dbu::select(QStringLiteral(
        "SELECT COALESCE(snmp_community, ''), COALESCE(snmp_enabled, 0) "
        "FROM equipment WHERE id = ?"), { m_equipmentId });
    if (!q.next())
        return false;

    if (ips)
        *ips = dbu::equipmentSnmpIps(m_equipmentId);
    if (community)
        *community = q.value(0).toString().trimmed();
    if (enabled)
        *enabled = q.value(1).toInt() != 0;
    return true;
}

void UpsMonitorWidget::loadData(bool allowAutoPoll)
{
    if (m_polling && m_pollEquipmentId == m_equipmentId)
        return;

    if (m_equipmentId.isEmpty()) {
        m_table->setRowCount(0);
        m_info->setStyleSheet(QStringLiteral("color: #555;"));
        m_info->setText(QStringLiteral("Оборудование не выбрано."));
        setPollingUi(false);
        return;
    }

    UpsTelemetryState state;
    const UpsSnapshot snapshot = UpsTelemetryStore::load(m_equipmentId, &state);
    populateTable(snapshot);

    QStringList ips;
    QString community;
    bool enabled = false;
    readConfig(&ips, &community, &enabled);

    QStringList parts;
    QString identity;
    if (!snapshot.manufacturer.trimmed().isEmpty())
        identity = snapshot.manufacturer.trimmed();
    if (!snapshot.model.trimmed().isEmpty()) {
        if (!identity.isEmpty())
            identity += QLatin1Char(' ');
        identity += snapshot.model.trimmed();
    }
    if (identity.isEmpty() && !snapshot.name.trimmed().isEmpty())
        identity = snapshot.name.trimmed();
    if (snapshot.ok && !identity.isEmpty())
        parts << identity;

    const QDateTime last = QDateTime::fromString(state.lastPoll, Qt::ISODate);
    if (last.isValid()) {
        parts << QStringLiteral("Последний опрос: %1")
                     .arg(last.toString(QStringLiteral("dd.MM.yyyy HH:mm")));
    } else {
        parts << QStringLiteral("SNMP-опрос ещё не выполнялся.");
    }

    if (!state.lastError.trimmed().isEmpty())
        parts << QStringLiteral("Ошибка: %1").arg(state.lastError.trimmed());
    else if (snapshot.ok && m_table->rowCount() == 0)
        parts << QStringLiteral("Устройство не вернуло показаний.");

    m_info->setStyleSheet(state.lastError.trimmed().isEmpty()
        ? QStringLiteral("color: #555;")
        : QStringLiteral("color: #b00020;"));
    m_info->setText(parts.join(QStringLiteral(" · ")));

    m_pollButton->setEnabled(!ips.isEmpty() && !m_polling);
    m_pollButton->setToolTip(ips.isEmpty()
        ? QStringLiteral("Сначала добавьте сетевой интерфейс "
                         "на вкладке Сеть.")
        : QStringLiteral("Запросить показания ИБП по SNMP (%1 адрес(а))")
              .arg(ips.size()));

    if (!allowAutoPoll || m_polling || ips.isEmpty() || !enabled)
        return;

    // Не опрашиваем ИБП при каждом открытии карточки: кэш 5 минут.
    if (!last.isValid()
        || last.secsTo(QDateTime::currentDateTime()) >= 300)
        startPoll(ips, community);
}

void UpsMonitorWidget::populateTable(const UpsSnapshot &snapshot)
{
    m_table->setRowCount(0);
    int visibleRows = 0;

    const auto addRow = [this, &visibleRows](
                            const QString &label, const QString &value,
                            bool available, const QColor &color = QColor()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, 0, new QTableWidgetItem(label));
        auto *valueItem = new QTableWidgetItem(
            value.isEmpty() ? QStringLiteral("-") : value);
        if (color.isValid())
            valueItem->setForeground(color);
        m_table->setItem(row, 1, valueItem);
        m_table->setRowHidden(row, !available);
        if (available)
            ++visibleRows;
    };

    QStringList sourceParts;
    bool sourceAvailable = false;
    QColor sourceColor = kMutedColor;
    if (snapshot.outputSource > 0) {
        sourceParts << UpsSnmp::sourceText(snapshot.outputSource);
        sourceAvailable = true;
        if (snapshot.outputSource == 2 || snapshot.outputSource == 5)
            sourceColor = kBadColor;
        else if (snapshot.outputSource == 4)
            sourceColor = kWarnColor;
        else
            sourceColor = kOkColor;
    }
    if (snapshot.inputPresent >= 0) {
        sourceParts << QStringLiteral("сеть: %1")
                           .arg(UpsSnmp::presenceText(snapshot.inputPresent));
        sourceAvailable = true;
        if (snapshot.inputPresent == 0)
            sourceColor = kBadColor;
    }
    addRow(QStringLiteral("Питание"),
           sourceParts.join(QStringLiteral(" · ")),
           sourceAvailable, sourceColor);

    bool batteryStatusAvailable = snapshot.batteryStatus > 0;
    QColor batteryStatusColor = kMutedColor;
    if (snapshot.batteryStatus == 3)
        batteryStatusColor = kWarnColor;
    else if (snapshot.batteryStatus == 4)
        batteryStatusColor = kBadColor;
    else if (snapshot.batteryStatus == 2)
        batteryStatusColor = kOkColor;
    addRow(QStringLiteral("Состояние АКБ"),
           batteryStatusAvailable
               ? UpsSnmp::batteryStatusText(snapshot.batteryStatus)
               : QString(),
           batteryStatusAvailable, batteryStatusColor);

    const bool chargeAvailable = snapshot.chargePercent >= 0;
    QColor chargeColor = kMutedColor;
    if (snapshot.chargePercent >= 0 && snapshot.chargePercent < 20)
        chargeColor = kBadColor;
    else if (snapshot.chargePercent >= 0 && snapshot.chargePercent < 50)
        chargeColor = kWarnColor;
    else if (snapshot.chargePercent >= 0)
        chargeColor = kOkColor;
    addRow(QStringLiteral("Заряд АКБ"),
           chargeAvailable
               ? QStringLiteral("%1 %").arg(snapshot.chargePercent)
               : QString(),
           chargeAvailable, chargeColor);

    addRow(QStringLiteral("Автономия"),
           minutes(snapshot.runtimeMinutes),
           snapshot.runtimeMinutes >= 0);

    QStringList inputParts;
    if (!volts(snapshot.inputVoltage).isEmpty())
        inputParts << volts(snapshot.inputVoltage);
    if (!hertz(snapshot.inputFrequency).isEmpty())
        inputParts << hertz(snapshot.inputFrequency);
    const bool inputAvailable = !inputParts.isEmpty()
                                || snapshot.inputPresent >= 0;
    addRow(QStringLiteral("Вход"),
           inputParts.join(QStringLiteral(" · ")),
           inputAvailable,
           snapshot.inputPresent == 0 ? kBadColor : QColor());

    QStringList outputParts;
    if (!volts(snapshot.outputVoltage).isEmpty())
        outputParts << volts(snapshot.outputVoltage);
    if (!hertz(snapshot.outputFrequency).isEmpty())
        outputParts << hertz(snapshot.outputFrequency);
    addRow(QStringLiteral("Выход"),
           outputParts.join(QStringLiteral(" · ")),
           !outputParts.isEmpty());

    const bool loadAvailable = snapshot.outputLoadPercent >= 0;
    QColor loadColor = kMutedColor;
    if (snapshot.outputLoadPercent >= 95)
        loadColor = kBadColor;
    else if (snapshot.outputLoadPercent >= 80)
        loadColor = kWarnColor;
    else if (snapshot.outputLoadPercent >= 0)
        loadColor = kOkColor;
    addRow(QStringLiteral("Нагрузка"),
           loadAvailable
               ? QStringLiteral("%1 %").arg(snapshot.outputLoadPercent)
               : QString(),
           loadAvailable, loadColor);

    QStringList batteryParts;
    if (!volts(snapshot.batteryVoltage).isEmpty())
        batteryParts << volts(snapshot.batteryVoltage);
    if (snapshot.batteryTemperature >= 0.0) {
        batteryParts << QStringLiteral("%1 °C")
                            .arg(QString::number(snapshot.batteryTemperature,
                                                 'f', 1));
    }
    const bool batteryDetailsAvailable = !batteryParts.isEmpty();
    addRow(QStringLiteral("АКБ: напряжение, t°"),
           batteryParts.join(QStringLiteral(" · ")),
           batteryDetailsAvailable,
           snapshot.batteryTemperature >= 40.0 ? kWarnColor : QColor());

    const bool alarmsAvailable = snapshot.alarms >= 0;
    addRow(QStringLiteral("Тревоги"),
           alarmsAvailable
               ? (snapshot.alarms == 0
                      ? QStringLiteral("нет")
                      : QString::number(snapshot.alarms))
               : QString(),
           alarmsAvailable,
           snapshot.alarms > 0 ? kBadColor
                               : (snapshot.alarms == 0 ? kOkColor : kMutedColor));

    const bool onBatteryAvailable = snapshot.secondsOnBattery > 0;
    addRow(QStringLiteral("От батареи"),
           onBatteryAvailable
               ? QStringLiteral("%1 мин")
                     .arg(qMax(1, snapshot.secondsOnBattery / 60))
               : QString(),
           onBatteryAvailable,
           kBadColor);

    if (visibleRows == 0) {
        addRow(QStringLiteral("Данные"),
               QStringLiteral("Устройство не вернуло показаний."),
               true, kMutedColor);
    }
}

void UpsMonitorWidget::poll()
{
    if (m_equipmentId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("SNMP"),
                                 QStringLiteral("Сначала выберите оборудование."));
        return;
    }

    QStringList ips;
    QString community;
    readConfig(&ips, &community, nullptr);

    if (ips.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("SNMP"),
            QStringLiteral("У устройства не задан IP-адрес. Добавьте "
                           "сетевой интерфейс на вкладке Сеть."));
        return;
    }

    startPoll(ips, community);
}

void UpsMonitorWidget::startPoll(const QStringList &ips,
                                 const QString &community)
{
    if (m_polling || m_equipmentId.isEmpty() || ips.isEmpty())
        return;

    m_pollEquipmentId = m_equipmentId;
    m_polling = true;
    setPollingUi(true);
    m_info->setStyleSheet(QStringLiteral("color: #555;"));
    m_info->setText(ips.size() > 1
        ? QStringLiteral("Опрос SNMP (%1 адреса)…").arg(ips.size())
        : QStringLiteral("Опрос SNMP…"));

    const QStringList targets = ips;
    const QString targetCommunity = community.trimmed();
    m_watcher->setFuture(QtConcurrent::run([targets, targetCommunity]() {
        return UpsSnmp::poll(targets, targetCommunity, 900, 161, nullptr);
    }));
}

void UpsMonitorWidget::onPolled()
{
    if (!m_watcher)
        return;

    const UpsSnapshot result = m_watcher->result();
    const QString equipmentId = m_pollEquipmentId;
    m_pollEquipmentId.clear();
    m_polling = false;

    QString saveError;
    if (result.ok) {
        if (!UpsTelemetryStore::saveSuccess(equipmentId, result, &saveError))
            qWarning() << "UpsMonitorWidget: save telemetry failed:" << saveError;
    } else {
        const QString pollError = result.error.isEmpty()
            ? QStringLiteral("SNMP-опрос завершился ошибкой.")
            : result.error;
        if (!UpsTelemetryStore::saveError(equipmentId, pollError, &saveError))
            qWarning() << "UpsMonitorWidget: save SNMP error failed:" << saveError;
    }

    if (equipmentId == m_equipmentId) {
        loadData(false);
        if (!saveError.isEmpty()) {
            m_info->setStyleSheet(QStringLiteral("color: #b00020;"));
            m_info->setText(QStringLiteral("Ошибка сохранения: %1")
                                .arg(saveError));
        }
    } else {
        // Пока шёл опрос, открыли другую карточку.
        loadData(false);
    }
}

void UpsMonitorWidget::setPollingUi(bool polling)
{
    if (!m_pollButton)
        return;

    m_pollButton->setText(polling
        ? QStringLiteral("⏳ Опрос…")
        : QStringLiteral("🔄 Опросить SNMP"));
    if (polling) {
        m_pollButton->setEnabled(false);
        return;
    }

    QStringList ips;
    readConfig(&ips, nullptr, nullptr);
    m_pollButton->setEnabled(!m_equipmentId.isEmpty() && !ips.isEmpty());
}

void UpsMonitorWidget::refresh()
{
    QStringList ips;
    QString community;
    bool enabled = false;
    readConfig(&ips, &community, &enabled);
    loadData(false);
    // После глобального сохранения опрашиваем только если SNMP включён
    // и на вкладке Сеть есть адрес; иначе просто перечитываем кэш.
    if (enabled && !ips.isEmpty() && !m_polling)
        startPoll(ips, community);
}
