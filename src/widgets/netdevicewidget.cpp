// Этап 3б: вкладка Состав ТС для сетевого оборудования (NET).
// Аналог sSTAB4 legacy-карточки (spec frmComputers §10, LOADnet).
// Таблицы: equipment (read-only подсказка ИМЯ/IP/MAC + snmp_*), network_ports
// (порты, legacy net_port), cable_journal (линии СКС, legacy TBL_NET_MAG:
// commutator_equipment_id/commutator_id - как коммутатор, equipment_id -
// сторона СВТ). Карта портов - бывший мёртвый код modules/network/PortMapDialog.

#include "netdevicewidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include "modules/equipmentops/dictmodels.h"
#include "modules/network/CableEditDialog.h"
#include "modules/network/NetworkJournalDialog.h"
#include "modules/network/PortMapDialog.h"

#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QShowEvent>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include <QtConcurrent>
#include "database/dbquery.h"

namespace {

/** Порт может быть числом (1) или обозначением интерфейса (Gi1/0/1). */
bool isValidPortName(const QString &value)
{
    if (value.isEmpty() || value.size() > 32)
        return false;
    static const QRegularExpression re(
        QStringLiteral("^[0-9A-Za-zА-Яа-яЁё/_.:\\-]+$"));
    return re.match(value).hasMatch();
}

/**
 * Inline-диалог порта устройства (аналог legacy NET_PORT_ED): номер порта,
 * имя узла, MAC и примечание. Применяется и для добавления (значения пустые),
 * и для правки существующей записи.
 */
class PortDialog : public QDialog
{
public:
    PortDialog(const QString &windowTitle, const QString &port,
               const QString &netName, const QString &mac, const QString &notes,
               QWidget *parent = nullptr)
        : QDialog(parent)
    {
        setWindowTitle(windowTitle);
        setMinimumWidth(380);

        m_port = new QLineEdit(port, this);
        m_port->setPlaceholderText(QStringLiteral("например: 1 или Gi1/0/24"));
        m_netName = new QLineEdit(netName, this);
        m_netName->setPlaceholderText(QStringLiteral("имя узла (net_name)"));
        m_mac = new QLineEdit(mac, this);
        m_mac->setPlaceholderText(QStringLiteral("AA:BB:CC:DD:EE:FF"));
        m_notes = new QLineEdit(notes, this);
        m_notes->setPlaceholderText(QStringLiteral("комментарий"));

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("Порт:"), m_port);
        form->addRow(QStringLiteral("Имя узла:"), m_netName);
        form->addRow(QStringLiteral("MAC:"), m_mac);
        form->addRow(QStringLiteral("Примечание:"), m_notes);

        auto *buttons = new QDialogButtonBox(
            QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(buttons);
    }

    QString portName() const   { return m_port->text().trimmed(); }
    QString nodeTitle() const  { return m_netName->text().trimmed(); }
    QString macAddress() const { return m_mac->text().trimmed(); }
    QString noteText() const   { return m_notes->text().trimmed(); }

private:
    QLineEdit *m_port    = nullptr;
    QLineEdit *m_netName = nullptr;
    QLineEdit *m_mac     = nullptr;
    QLineEdit *m_notes   = nullptr;
};

QString deviceColumnText(const SwitchPortInfo &port)
{
    QString text = port.deviceTitle;
    if (!port.deviceInterface.isEmpty())
        text += QStringLiteral(" (%1)").arg(port.deviceInterface);
    if (port.matchedDeviceCount > 1)
        text += QStringLiteral(" +%1").arg(port.matchedDeviceCount - 1);
    return text;
}

QString portTooltip(const SwitchPortInfo &port)
{
    QStringList lines;
    lines << QStringLiteral("Порт: %1").arg(port.name);
    if (!port.description.isEmpty()
        && port.description.compare(port.name, Qt::CaseInsensitive) != 0)
        lines << QStringLiteral("Описание: %1").arg(port.description);
    lines << QStringLiteral("ifIndex: %1").arg(port.ifIndex);
    if (port.type > 0)
        lines << QStringLiteral("ifType: %1").arg(port.type);
    lines << QStringLiteral("Административно: %1")
                 .arg(SwitchSnmp::adminStatusText(port.adminStatus));
    lines << QStringLiteral("Состояние линии: %1")
                 .arg(SwitchSnmp::operStatusText(port.operStatus));
    if (port.stpState > 0)
        lines << QStringLiteral("STP: %1")
                     .arg(SwitchSnmp::stpStateText(port.stpState));
    if (port.speedMbps > 0)
        lines << QStringLiteral("Скорость: %1 Мбит/с").arg(port.speedMbps);
    if (!port.macs.isEmpty())
        lines << QStringLiteral("MAC на порту: %1")
                     .arg(port.macs.join(QStringLiteral(", ")));
    if (!port.matchedDevices.isEmpty()) {
        lines << QStringLiteral("Найдено в БД: %1")
                     .arg(port.matchedDevices.join(QStringLiteral(", ")));
        if (!port.deviceIp.isEmpty())
            lines << QStringLiteral("IP устройства: %1").arg(port.deviceIp);
    } else if (!port.macs.isEmpty()) {
        lines << QStringLiteral("MAC не найден в сетевых интерфейсах БД");
    }
    return lines.join(QLatin1Char('\n'));
}

void applyPortColors(QTableWidget *table, int row, SwitchPortInfo::State state)
{
    if (!table)
        return;

    QColor background;
    QColor foreground;
    switch (state) {
    case SwitchPortInfo::Up:
        background = QColor(QStringLiteral("#d9f2e3"));
        foreground = QColor(QStringLiteral("#14532d"));
        break;
    case SwitchPortInfo::Down:
        background = QColor(QStringLiteral("#e5e7eb"));
        foreground = QColor(QStringLiteral("#374151"));
        break;
    case SwitchPortInfo::Blocked:
        background = QColor(QStringLiteral("#f3f4f6"));
        foreground = QColor(QStringLiteral("#9ca3af"));
        break;
    default:
        break;
    }

    for (int column = 0; column < table->columnCount(); ++column) {
        QTableWidgetItem *item = table->item(row, column);
        if (!item)
            continue;
        item->setBackground(background.isValid()
                                ? QBrush(background) : QBrush());
        item->setForeground(foreground.isValid()
                                ? QBrush(foreground) : QBrush());
    }
}

} // namespace

NetDeviceWidget::NetDeviceWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void NetDeviceWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("🌐 Сетевое оборудование"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);
    layout->addWidget(m_contextLabel);

    // Read-only подсказка идентификации: сетевое имя/IP/MAC редактируются
    // на вкладке Информация, здесь редактирование НЕ дублируем (spec §10).
    m_identityHint = new QLabel(this);
    m_identityHint->setWordWrap(true);
    QFont hintFont = m_identityHint->font();
    hintFont.setPointSize(qMax(8, hintFont.pointSize() - 1));
    m_identityHint->setFont(hintFont);
    m_identityHint->setStyleSheet(QStringLiteral("color: #666;"));
    layout->addWidget(m_identityHint);

    // --- Модель (справочник класса + автодополнение, addEXISTTEH_) ------
    // БКО наполнял sSTAB4 моделью коммутаторов из SPR_DEV_NET/SPR_NET_DEV;
    // у карточки поля Модель не было вовсе (багрепорт №10 п.4).
    auto *modelGroup = new QGroupBox(QStringLiteral("🏷 Модель      "), this);
    auto *modelRow = new QHBoxLayout(modelGroup);
    m_modelCombo = new QComboBox(modelGroup);
    m_modelCombo->setEditable(true);
    m_modelCombo->setInsertPolicy(QComboBox::NoInsert);
    m_modelCombo->setToolTip(QStringLiteral(
        "Список - справочник <b>Сетевые устройства</b> (dev_net: модели\n"
        "коммутаторов, маршрутизаторов и пр.); новую модель можно\n"
        "ввести вручную, она добавится в справочник при сохранении."));
    if (m_modelCombo->completer()) {
        m_modelCombo->completer()->setCompletionMode(QCompleter::PopupCompletion);
        m_modelCombo->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        m_modelCombo->completer()->setFilterMode(Qt::MatchContains);
    }
    // Модель сохраняется глобальной кнопкой тулбара Сохранить
    // (saveEquipmentData) - отдельной кнопки рядом с полем нет.
    modelRow->addWidget(m_modelCombo, 1);
    layout->addWidget(modelGroup);

    // --- Порты устройства (network_ports, legacy net_port) ---------------
    auto *portsGroup = new QGroupBox(QStringLiteral("🔌 Порты устройства      "), this);
    auto *portsLayout = new QVBoxLayout(portsGroup);

    m_portTable = new QTableWidget(portsGroup);
    m_portTable->setObjectName(QStringLiteral("netSnmpPortTable"));
    m_portTable->setColumnCount(5);
    m_portTable->setHorizontalHeaderLabels({
        QStringLiteral("Порт"), QStringLiteral("Устройство"),
        QStringLiteral("MAC"), QStringLiteral("Статус"),
        QStringLiteral("Примечание")});
    m_portTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_portTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_portTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_portTable->setAlternatingRowColors(true);
    m_portTable->verticalHeader()->setVisible(false);
    m_portTable->horizontalHeader()->setStretchLastSection(true);
    m_portTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    portsLayout->addWidget(m_portTable, 1);

    auto *portButtons = new QHBoxLayout;
    m_btnAddPort = new QPushButton(QStringLiteral("➕ Добавить порт"), portsGroup);
    m_btnEditPort = new QPushButton(QStringLiteral("✏️ Изменить"), portsGroup);
    m_btnRemovePort = new QPushButton(QStringLiteral("➖ Удалить"), portsGroup);
    m_btnSnmpPoll = new QPushButton(QStringLiteral("📡 Опрос SNMP"), portsGroup);
    m_btnSnmpPoll->setObjectName(QStringLiteral("netSnmpPollButton"));
    m_btnSnmpPoll->setToolTip(QStringLiteral(
        "Прочитать порты, их состояние и MAC-адреса подключённых "
        "устройств по IF-MIB / BRIDGE-MIB.\n"
        "IP-адреса задаются на вкладке <b>Сеть</b>, community - "
        "в блоке <b>SNMP</b>."));
    portButtons->addWidget(m_btnAddPort);
    portButtons->addWidget(m_btnEditPort);
    portButtons->addWidget(m_btnRemovePort);
    portButtons->addWidget(m_btnSnmpPoll);
    portButtons->addStretch();
    portsLayout->addLayout(portButtons);

    m_snmpPollInfo = new QLabel(portsGroup);
    m_snmpPollInfo->setObjectName(QStringLiteral("netSnmpPollInfo"));
    m_snmpPollInfo->setWordWrap(true);
    m_snmpPollInfo->setStyleSheet(QStringLiteral("color: #666;"));
    m_snmpPollInfo->setText(QStringLiteral(
        "🟩 включён · ⬜ выключен · ▫️ заблокирован. "
        "Нажмите <b>Опрос SNMP</b>, чтобы заполнить порты по данным устройства."));
    portsLayout->addWidget(m_snmpPollInfo);
    layout->addWidget(portsGroup, 2);

    m_pollWatcher = new QFutureWatcher<SwitchPollResult>(this);
    connect(m_pollWatcher, &QFutureWatcher<SwitchPollResult>::finished,
            this, &NetDeviceWidget::onSnmpPolled);

    connect(m_btnAddPort, &QPushButton::clicked, this, &NetDeviceWidget::addPort);
    connect(m_btnEditPort, &QPushButton::clicked, this, &NetDeviceWidget::editPort);
    connect(m_btnRemovePort, &QPushButton::clicked, this, &NetDeviceWidget::removePort);
    connect(m_btnSnmpPoll, &QPushButton::clicked,
            this, &NetDeviceWidget::pollSnmp);
    connect(m_portTable, &QTableWidget::doubleClicked, this, &NetDeviceWidget::editPort);
    connect(m_portTable, &QTableWidget::itemSelectionChanged,
            this, &NetDeviceWidget::updateButtons);

    // --- Линии кабельного журнала (cable_journal, legacy TBL_NET_MAG) ----
    auto *linesGroup = new QGroupBox(QStringLiteral("🧵 Линии кабельного журнала      "), this);
    auto *linesLayout = new QVBoxLayout(linesGroup);

    m_lineTable = new QTableWidget(linesGroup);
    m_lineTable->setColumnCount(9);
    m_lineTable->setHorizontalHeaderLabels({
        QStringLiteral("Линия"), QStringLiteral("Кабель"), QStringLiteral("Длина, м"),
        QStringLiteral("СВТ"), QStringLiteral("Порт СВТ"),
        QStringLiteral("Коммутатор"), QStringLiteral("Порт комм."),
        QStringLiteral("Участие"), QStringLiteral("Активна")});
    m_lineTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_lineTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_lineTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_lineTable->setAlternatingRowColors(true);
    m_lineTable->verticalHeader()->setVisible(false);
    m_lineTable->horizontalHeader()->setStretchLastSection(true);
    m_lineTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    linesLayout->addWidget(m_lineTable, 1);

    m_journalHint = new QLabel(linesGroup);
    m_journalHint->setObjectName(QStringLiteral("netJournalHint"));
    m_journalHint->setWordWrap(true);
    m_journalHint->setVisible(false);
    linesLayout->addWidget(m_journalHint);

    auto *lineButtons = new QHBoxLayout;
    m_btnJournal = new QPushButton(QStringLiteral("🗂 Открыть журнал"), linesGroup);
    m_btnJournal->setToolTip(QStringLiteral(
        "Кабельный журнал (СКС) - как в меню <b>Сеть</b>; требуется право network"));
    m_btnPortMap = new QPushButton(QStringLiteral("🗺 Карта портов"), linesGroup);
    m_btnPortMap->setToolTip(QStringLiteral(
        "Карта портов коммутатора: линии журнала по портам"));
    m_btnSaveJournal = new QPushButton(
        QStringLiteral("💾 В кабельный журнал"), linesGroup);
    m_btnSaveJournal->setObjectName(QStringLiteral("netSaveJournalButton"));
    m_btnSaveJournal->setToolTip(QStringLiteral(
        "Создать линии кабельного журнала по включённым портам\n"
        "последнего SNMP-опроса. Выключенные и заблокированные порты\n"
        "не сохраняются; уже существующие линии не дублируются."));
    m_btnSaveJournal->setVisible(false);
    lineButtons->addWidget(m_btnJournal);
    lineButtons->addWidget(m_btnPortMap);
    lineButtons->addWidget(m_btnSaveJournal);
    lineButtons->addStretch();
    linesLayout->addLayout(lineButtons);
    layout->addWidget(linesGroup, 3);

    connect(m_btnJournal, &QPushButton::clicked, this, &NetDeviceWidget::openCableJournal);
    connect(m_btnPortMap, &QPushButton::clicked, this, &NetDeviceWidget::openPortMap);
    connect(m_btnSaveJournal, &QPushButton::clicked,
            this, &NetDeviceWidget::saveJournalLines);
    connect(m_lineTable, &QTableWidget::cellDoubleClicked,
            this, &NetDeviceWidget::editCableLine);

    // --- SNMP (legacy chkSNMP/txtSNMP) -----------------------------------
    // Карточка НЕ редактирует snmp_* на вкладке Информация, поэтому блок
    // живёт здесь (spec §9: UPDATE kompy SET SNMP_COMMUNITY/SNMP).
    // IP-адреса берутся из network_interfaces (вкладка Сеть); отдельной
    // кнопки сохранения нет - сохраняет глобальная кнопка тулбара.
    auto *snmpGroup = new QGroupBox(QStringLiteral("📡 SNMP      "), this);
    auto *snmpLayout = new QVBoxLayout(snmpGroup);
    auto *snmpRow = new QHBoxLayout;
    m_snmpEnabled = new QCheckBox(QStringLiteral("Опрос включён"), snmpGroup);
    m_snmpEnabled->setObjectName(QStringLiteral("netSnmpEnabled"));
    m_snmpEnabled->setToolTip(QStringLiteral("equipment.snmp_enabled (legacy SNMP)"));
    m_snmpCommunity = new QLineEdit(snmpGroup);
    m_snmpCommunity->setObjectName(QStringLiteral("netSnmpCommunity"));
    m_snmpCommunity->setPlaceholderText(QStringLiteral("community (public)"));
    snmpRow->addWidget(m_snmpEnabled);
    snmpRow->addWidget(m_snmpCommunity, 1);
    snmpLayout->addLayout(snmpRow);

    auto *snmpHint = new QLabel(QStringLiteral(
        "IP-адреса - на вкладке <b>Сеть</b> (можно несколько VLAN); "
        "настройки сохраняет глобальная кнопка <b>💾 Сохранить</b>."),
        snmpGroup);
    QFont snmpHintFont = snmpHint->font();
    snmpHintFont.setPointSize(qMax(8, snmpHintFont.pointSize() - 1));
    snmpHint->setFont(snmpHintFont);
    snmpHint->setStyleSheet(QStringLiteral("color: #666;"));
    snmpHint->setWordWrap(true);
    snmpLayout->addWidget(snmpHint);
    layout->addWidget(snmpGroup);

    layout->addStretch();
}

void NetDeviceWidget::setEquipmentId(const QString &id)
{
    if (id != m_equipmentId) {
        m_switchPoll = SwitchPollResult();
        m_switchPollEquipmentId.clear();
        clearJournalOffer();
    }
    m_equipmentId = id;
}

void NetDeviceWidget::loadData()
{
    loadDeviceInfo();
    loadPorts();
    loadCableLines();

    // SNMP-флаг + community: то же equipment-поле, что у всего оборудования.
    if (m_equipmentId.isEmpty()) {
        m_snmpEnabled->setChecked(false);
        m_snmpCommunity->clear();
        m_snmpEnabled->setEnabled(false);
        m_snmpCommunity->setEnabled(false);
        setPollInfo(QStringLiteral("Оборудование не выбрано."));
    } else {
        DbQuery q = dbu::select(
            "SELECT COALESCE(snmp_enabled, 0), "
            "       COALESCE(snmp_community, '') "
            "FROM equipment WHERE id = ?", {m_equipmentId});
        if (q.next()) {
            m_snmpEnabled->setChecked(q.value(0).toInt() != 0);
            m_snmpCommunity->setText(q.value(1).toString());
        }
        m_snmpEnabled->setEnabled(true);
        m_snmpCommunity->setEnabled(true);

        if (m_switchPollEquipmentId != m_equipmentId) {
            const QStringList ips = dbu::equipmentSnmpIps(m_equipmentId);
            if (ips.isEmpty()) {
                setPollInfo(QStringLiteral(
                    "IP-адрес не задан. Добавьте сетевой интерфейс "
                    "на вкладке <b>Сеть</b>."), true);
            } else {
                QString hint = QStringLiteral(
                    "🟩 включён · ⬜ выключен · ▫️ заблокирован. "
                    "Нажмите <b>Опрос SNMP</b>, чтобы заполнить порты "
                    "по данным устройства.");
                if (ips.size() > 1)
                    hint += QStringLiteral(" Адресов для опроса: %1.")
                                .arg(ips.size());
                setPollInfo(hint);
            }
        }
    }

    updateButtons();

    // После возврата на карточку предложение сохранить линии остаётся
    // актуальным; если опроса ещё не было - скрываем его.
    if (!m_equipmentId.isEmpty() && m_switchPoll.ok
        && m_switchPollEquipmentId == m_equipmentId) {
        if (m_journalPlanEquipmentId != m_equipmentId)
            rebuildJournalOffer();
    } else {
        clearJournalOffer();
    }
}

void NetDeviceWidget::loadDeviceInfo()
{
    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("🌐 Сетевое оборудование"));
        m_identityHint->setText(QStringLiteral("Оборудование не выбрано."));
        m_typeName.clear();
        m_modelDictTypes.clear();
        if (m_modelCombo) {
            m_modelCombo->clear();
            m_modelCombo->setEditText(QString());
        }
        return;
    }

    DbQuery q = dbu::select(
        "SELECT COALESCE(e.model, ''), COALESCE(e.inventory_number, ''), "
        "COALESCE(e.network_name, ''), COALESCE(e.mac_address, ''), "
        "COALESCE(et.name, '') "
        "FROM equipment e "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE e.id = ?", {m_equipmentId});

    QString model, inventory, networkName, mac, typeName;
    if (q.next()) {
        model        = q.value(0).toString();
        inventory    = q.value(1).toString();
        networkName  = q.value(2).toString();
        mac          = q.value(3).toString();
        typeName     = q.value(4).toString();
    }

    // Источник моделей - справочник Сетевые устройства (dev_net -
    // модели коммутаторов/маршрутизаторов/точек доступа); адаптеры
    // (net) - это карты для ПК, а net_dev - типы, не модели.
    m_typeName = typeName;
    m_modelDictTypes = QStringList{QStringLiteral("dev_net")};
    if (m_modelCombo) {
        m_modelCombo->setUpdatesEnabled(false);
        m_modelCombo->clear();
        m_modelCombo->addItems(dictmodels::listModels(m_modelDictTypes));
        if (m_modelCombo->completer())
            m_modelCombo->completer()->setModel(m_modelCombo->model());
        m_modelCombo->setEditText(model);
        m_modelCombo->setUpdatesEnabled(true);
    }

    // Заголовок в стиле PrinterWidget: модель/инв. номер.
    QString label = QStringLiteral("🌐 Сетевое оборудование");
    if (!model.isEmpty())
        label += QStringLiteral(": %1").arg(model);
    if (!inventory.isEmpty())
        label += QStringLiteral(" - инв. № %1").arg(inventory);
    m_contextLabel->setText(label);

    // Мелкая подсказка: текущие значения сетевой идентификации.
    // IP - все адреса вкладки Сеть (у коммутатора их может быть
    // несколько, по VLAN).
    const QStringList ips = dbu::equipmentSnmpIps(m_equipmentId);
    m_identityHint->setText(QStringLiteral(
        "Сетевое имя: %1 · IP: %2 · MAC: %3  (редактирование - на вкладках <b>Информация и Сеть</b>)")
        .arg(networkName.isEmpty() ? QStringLiteral("-") : networkName,
             ips.isEmpty() ? QStringLiteral("-")
                           : ips.join(QStringLiteral(", ")),
             mac.isEmpty() ? QStringLiteral("-") : mac));
}

void NetDeviceWidget::loadPorts()
{
    m_portTable->setRowCount(0);

    if (m_equipmentId.isEmpty())
        return;

    // network_ports: port / net_name / mac / notes (UNIQUE equipment_id+port).
    DbQuery q = dbu::select(
        "SELECT id, port, net_name, mac, notes FROM network_ports "
        "WHERE equipment_id = ? ORDER BY port COLLATE NOCASE", {m_equipmentId});
    QHash<QString, int> byPort;   // порт -> строка таблицы
    while (q.next()) {
        const int row = m_portTable->rowCount();
        m_portTable->insertRow(row);

        auto *portItem = new QTableWidgetItem(q.value(1).toString());
        portItem->setData(Qt::UserRole, q.value(0).toString()); // id записи
        m_portTable->setItem(row, 0, portItem);
        m_portTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_portTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_portTable->setItem(row, 3, new QTableWidgetItem(QString()));
        m_portTable->setItem(row, 4, new QTableWidgetItem(q.value(4).toString()));
        byPort.insert(q.value(1).toString().trimmed(), row);
    }

    // Этап 21 (доработка): корреляция с кабельным журналом - подключения
    // устройства из журнала попадают в список портов:
    //   • устройство - коммутатор: порт = commutator_port,
    //     узел = СВТ (что подключено);
    //   • устройство - СВТ: порт = port, узел = коммутатор (куда воткнут).
    // Порты, уже заведённые в network_ports, дополняются описанием линии
    // в примечании; отсутствующие - добавляются курсивом (информация
    // журнала, id нет - правка порта на них не действует).
    const QString peerExpr =
        QStringLiteral("COALESCE(NULLIF(TRIM(%1.alias), ''), "
        "NULLIF(%1.network_name, ''), NULLIF(TRIM(COALESCE(%1.inventory_number, '') "
        "|| ' ' || COALESCE(%1.model, '')), ''))");
    DbQuery jq = dbu::select(QStringLiteral(
        "SELECT CASE WHEN COALESCE(c.commutator_equipment_id, '') = ? "
        "          OR COALESCE(c.commutator_id, '') = ? "
        "       THEN c.commutator_port ELSE c.port END AS port_name, "
        "       CASE WHEN COALESCE(c.commutator_equipment_id, '') = ? "
        "          OR COALESCE(c.commutator_id, '') = ? "
        "       THEN %2 ELSE %3 END AS peer, "
        "       c.line_id, c.cable_type, c.cable_length "
        "FROM cable_journal c "
        "LEFT JOIN equipment es ON es.id = c.equipment_id "
        // Коммутатор может быть записан в любое из двух полей (диалог -
        // commutator_id, импортёр - commutator_equipment_id).
        "LEFT JOIN equipment ec ON ec.id = COALESCE(NULLIF(c.commutator_equipment_id, ''), "
        "NULLIF(c.commutator_id, '')) "
        "WHERE c.equipment_id = ? "
        "   OR COALESCE(c.commutator_equipment_id, '') = ? "
        "   OR COALESCE(c.commutator_id, '') = ? "
        "ORDER BY c.line_id COLLATE NOCASE")
        .arg(peerExpr.arg(QStringLiteral("es")),
             QLatin1String("COALESCE(") + peerExpr.arg(QStringLiteral("ec"))
             + QLatin1String(", NULLIF(c.commutator_id, ''))")),
        QVariantList{m_equipmentId, m_equipmentId, m_equipmentId, m_equipmentId,
                     m_equipmentId, m_equipmentId, m_equipmentId});
    while (jq.next()) {
        const QString port = jq.value(0).toString().trimmed();
        if (port.isEmpty())
            continue;
        const QString peer     = jq.value(1).toString().trimmed();
        const QString lineId   = jq.value(2).toString().trimmed();
        const QString cable    = jq.value(3).toString().trimmed();
        const int length       = jq.value(4).toInt();
        QString desc = QStringLiteral("📞 журнал: линия %1").arg(lineId);
        if (!cable.isEmpty())
            desc += QStringLiteral(", %1").arg(cable);
        if (length > 0)
            desc += QStringLiteral(", %1 м").arg(length);

        const auto it = byPort.constFind(port);
        if (it != byPort.constEnd()) {
            // Порт уже заведён - дополнить примечание описанием линии.
            auto *notesItem = m_portTable->item(it.value(), 4);
            const QString old = notesItem ? notesItem->text() : QString();
            if (!old.contains(desc)) {
                auto *ni = new QTableWidgetItem(
                    old.isEmpty() ? desc : old + QStringLiteral("; ") + desc);
                ni->setData(Qt::UserRole, m_portTable->item(it.value(), 0)
                                              ->data(Qt::UserRole));
                m_portTable->setItem(it.value(), 4, ni);
            }
            continue;
        }
        // Порта нет в справочнике - строка из журнала (курсив).
        const int row = m_portTable->rowCount();
        m_portTable->insertRow(row);
        auto *portItem = new QTableWidgetItem(port);
        portItem->setData(Qt::UserRole, QString());  // id нет - это из журнала
        QFont italic = portItem->font();
        italic.setItalic(true);
        portItem->setFont(italic);
        m_portTable->setItem(row, 0, portItem);
        auto *peerItem = new QTableWidgetItem(peer);
        peerItem->setFont(italic);
        m_portTable->setItem(row, 1, peerItem);
        m_portTable->setItem(row, 2, new QTableWidgetItem(QString()));
        m_portTable->setItem(row, 3, new QTableWidgetItem(QString()));
        auto *notesItem = new QTableWidgetItem(desc);
        notesItem->setFont(italic);
        notesItem->setToolTip(
            QStringLiteral("Подключение из кабельного журнала - порта нет "
                           "в справочнике портов этого устройства"));
        m_portTable->setItem(row, 4, notesItem);
        byPort.insert(port, row);
    }

    applySnmpPorts();
    m_portTable->resizeColumnsToContents();
}

void NetDeviceWidget::applySnmpPorts()
{
    if (m_switchPollEquipmentId != m_equipmentId || !m_switchPoll.ok)
        return;

    QHash<QString, int> rowByPort;
    for (int row = 0; row < m_portTable->rowCount(); ++row) {
        const QTableWidgetItem *item = m_portTable->item(row, 0);
        if (item)
            rowByPort.insert(item->text().trimmed(), row);
    }

    const auto setCell = [this](int row, int column, const QString &text) {
        QTableWidgetItem *item = m_portTable->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            m_portTable->setItem(row, column, item);
        }
        item->setText(text);
    };

    for (const SwitchPortInfo &port : m_switchPoll.ports) {
        const QString key = port.name.trimmed();
        if (key.isEmpty())
            continue;

        int row = rowByPort.value(key, -1);
        if (row < 0) {
            row = m_portTable->rowCount();
            m_portTable->insertRow(row);
            auto *portItem = new QTableWidgetItem(key);
            portItem->setData(Qt::UserRole, QString());
            portItem->setToolTip(QStringLiteral(
                "Порт получен по SNMP; записи в справочнике портов нет."));
            m_portTable->setItem(row, 0, portItem);
            rowByPort.insert(key, row);
        }

        QString device = deviceColumnText(port);
        if (device.isEmpty()) {
            const QTableWidgetItem *existing = m_portTable->item(row, 1);
            if (existing)
                device = existing->text().trimmed();
        }
        setCell(row, 1, device.isEmpty() ? QStringLiteral("-") : device);

        QString mac = port.displayMac;
        if (mac.isEmpty() && !port.macs.isEmpty())
            mac = port.macs.first();
        if (mac.isEmpty()) {
            const QTableWidgetItem *existing = m_portTable->item(row, 2);
            if (existing)
                mac = existing->text().trimmed();
        }
        setCell(row, 2, mac);

        setCell(row, 3, port.stateText);
        if (QTableWidgetItem *status = m_portTable->item(row, 3))
            status->setTextAlignment(Qt::AlignCenter);

        const QString tooltip = portTooltip(port);
        for (int column = 0; column < m_portTable->columnCount(); ++column) {
            if (QTableWidgetItem *item = m_portTable->item(row, column))
                item->setToolTip(tooltip);
        }
        applyPortColors(m_portTable, row, port.state);
    }
}

void NetDeviceWidget::loadCableLines()
{
    m_lineTable->setRowCount(0);

    if (m_equipmentId.isEmpty())
        return;

    // Линии, где устройство участвует:
    //  - commutator_equipment_id / commutator_id - как коммутатор;
    //  - equipment_id - как СВТ (кабель идёт к этой технике).
    // ВАЖНО: шесть одинаковых позиционных заполнителей ? (SQLite считает
    // повторное имя :eq одним параметром, поэтому именованные не годятся).
    DbQuery q = dbu::select(
        "SELECT c.id, c.line_id, c.cable_type, c.cable_length, "
        // Этап 21 (доработка): СВТ/коммутатор - сетевое имя/псевдоним
        // (модель неинформативна; инв.№+модель - последний фолбэк).
        "COALESCE(NULLIF(TRIM(es.alias), ''), NULLIF(es.network_name, ''), "
        "NULLIF(TRIM(COALESCE(es.inventory_number, '') || ' ' "
        "|| COALESCE(es.model, '')), '')) AS svt_title, "
        "c.port, "
        // Коммутатор: имя устройства, а если в ec ничего не попало -
        // текстовое значение commutator_id (legacy-строка).
        "COALESCE(NULLIF(TRIM(ec.alias), ''), NULLIF(ec.network_name, ''), "
        "NULLIF(TRIM(COALESCE(ec.inventory_number, '') || ' ' "
        "|| COALESCE(ec.model, '')), ''), NULLIF(c.commutator_id, '')) AS com_title, "
        "c.commutator_port, "
        "CASE WHEN COALESCE(c.commutator_equipment_id, '') = ? "
        "      OR COALESCE(c.commutator_id, '') = ? THEN 'коммутатор' "
        "     WHEN COALESCE(c.equipment_id, '') = ? THEN 'СВТ' ELSE '' END, "
        "COALESCE(c.is_active, 1) "
        "FROM cable_journal c "
        "LEFT JOIN equipment es ON es.id = c.equipment_id "
        // Коммутатор может быть записан в любое из двух полей (диалог -
        // commutator_id, импортёр - commutator_equipment_id).
        "LEFT JOIN equipment ec ON ec.id = COALESCE(NULLIF(c.commutator_equipment_id, ''), "
        "NULLIF(c.commutator_id, '')) "
        "WHERE c.equipment_id = ? OR c.commutator_equipment_id = ? "
        "   OR c.commutator_id = ? "
        "ORDER BY c.line_id COLLATE NOCASE, c.id",
        QVariantList{m_equipmentId, m_equipmentId, m_equipmentId, m_equipmentId,
                     m_equipmentId, m_equipmentId});

    while (q.next()) {
        const int row = m_lineTable->rowCount();
        m_lineTable->insertRow(row);

        auto *lineItem = new QTableWidgetItem(q.value(1).toString());
        lineItem->setData(Qt::UserRole, q.value(0).toString()); // id записи
        m_lineTable->setItem(row, 0, lineItem);
        m_lineTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));

        const int length = q.value(3).toInt();
        m_lineTable->setItem(row, 2, new QTableWidgetItem(
            length > 0 ? QString::number(length) : QString()));

        m_lineTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_lineTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_lineTable->setItem(row, 5, new QTableWidgetItem(q.value(6).toString()));
        m_lineTable->setItem(row, 6, new QTableWidgetItem(q.value(7).toString()));
        m_lineTable->setItem(row, 7, new QTableWidgetItem(q.value(8).toString()));

        auto *activeItem = new QTableWidgetItem(
            q.value(9).toInt() != 0 ? QStringLiteral("да") : QStringLiteral("нет"));
        activeItem->setTextAlignment(Qt::AlignCenter);
        m_lineTable->setItem(row, 8, activeItem);
    }

    m_lineTable->resizeColumnsToContents();
}

QString NetDeviceWidget::selectedPortId() const
{
    const QList<QTableWidgetItem *> items = m_portTable->selectedItems();
    if (items.isEmpty())
        return QString();
    return m_portTable->item(items.first()->row(), 0)
             ->data(Qt::UserRole).toString();
}

QString NetDeviceWidget::selectedLineId() const
{
    const QList<QTableWidgetItem *> items = m_lineTable->selectedItems();
    if (items.isEmpty())
        return QString();
    return m_lineTable->item(items.first()->row(), 0)
             ->data(Qt::UserRole).toString();
}

void NetDeviceWidget::updateButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasPort = hasEquipment && !selectedPortId().isEmpty();

    m_btnAddPort->setEnabled(hasEquipment);
    m_btnEditPort->setEnabled(hasPort);
    m_btnRemovePort->setEnabled(hasPort);

    const QStringList ips = hasEquipment
        ? dbu::equipmentSnmpIps(m_equipmentId) : QStringList();
    const bool canPoll = hasEquipment && !ips.isEmpty() && !m_polling;
    m_btnSnmpPoll->setEnabled(canPoll);
    if (m_polling)
        m_btnSnmpPoll->setToolTip(QStringLiteral("Идёт опрос SNMP…"));
    else if (ips.isEmpty())
        m_btnSnmpPoll->setToolTip(QStringLiteral(
            "Сначала добавьте сетевой интерфейс на вкладке Сеть."));
    else
        m_btnSnmpPoll->setToolTip(QStringLiteral(
            "Прочитать порты, их состояние и MAC-адреса подключённых "
            "устройств по IF-MIB / BRIDGE-MIB.\n"
            "Используется community из блока SNMP.\n"
            "Адресов для опроса: %1 (перебираются до первого ответа).")
            .arg(ips.size()));

    m_btnJournal->setEnabled(hasEquipment);
    m_btnPortMap->setEnabled(hasEquipment && m_lineTable->rowCount() > 0);
    if (m_btnSaveJournal)
        m_btnSaveJournal->setEnabled(
            hasEquipment && !m_journalPlan.entries.isEmpty()
            && m_journalPlanEquipmentId == m_equipmentId);

    if (m_modelCombo)
        m_modelCombo->setEnabled(hasEquipment);
}

// ---------------------------------------------------------------------
// Порты устройства (сеть правится только с правом equipment_edit)
// ---------------------------------------------------------------------
void NetDeviceWidget::addPort()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!hasEditPermission())
        return;

    PortDialog dlg(QStringLiteral("Добавление порта"), QString(), QString(),
                   QString(), QString(), this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString port = dlg.portName();
    if (!isValidPortName(port)) {
        dbu::showError(this, QStringLiteral(
            "Укажите корректный номер/обозначение порта (до 32 символов: цифры, "
            "латиница, <b>/</b> и <b>.</b>), например 1 или Gi1/0/24."));
        return;
    }

    // UNIQUE (equipment_id, port) - дружелюбная проверка раньше БД.
    const QVariant dup = dbu::scalar(
        "SELECT COUNT(*) FROM network_ports WHERE equipment_id = ? AND port = ?",
        {m_equipmentId, port});
    if (dup.toInt() > 0) {
        dbu::showError(this, QStringLiteral(
            "Порт <b>%1</b> уже есть у этого устройства.").arg(port));
        return;
    }

    const QString id = dbu::uuid();
    const bool ok = dbu::execute(
        "INSERT INTO network_ports (id, equipment_id, port, net_name, mac, notes) "
        "VALUES (?, ?, ?, ?, ?, ?)",
        {id, m_equipmentId, port, dlg.nodeTitle(), dlg.macAddress(), dlg.noteText()});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось добавить порт."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("create"), QStringLiteral("network_port"), id,
        QStringLiteral("Порт %1").arg(port));
    loadPorts();
}

void NetDeviceWidget::editPort()
{
    const QString id = selectedPortId();
    if (id.isEmpty())
        return;
    if (!hasEditPermission())
        return;

    DbQuery q = dbu::select(
        "SELECT COALESCE(port, ''), COALESCE(net_name, ''), COALESCE(mac, ''), "
        "COALESCE(notes, '') FROM network_ports WHERE id = ?", {id});
    if (!q.next())
        return;

    PortDialog dlg(QStringLiteral("Редактирование порта"),
                   q.value(0).toString(), q.value(1).toString(),
                   q.value(2).toString(), q.value(3).toString(), this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString port = dlg.portName();
    if (!isValidPortName(port)) {
        dbu::showError(this, QStringLiteral(
            "Укажите корректный номер/обозначение порта (до 32 символов: цифры, "
            "латиница, <b>/</b> и <b>.</b>), например 1 или Gi1/0/24."));
        return;
    }

    const QVariant dup = dbu::scalar(
        "SELECT COUNT(*) FROM network_ports WHERE equipment_id = ? AND port = ? "
        "AND id <> ?", {m_equipmentId, port, id});
    if (dup.toInt() > 0) {
        dbu::showError(this, QStringLiteral(
            "Порт <b>%1</b> уже есть у этого устройства.").arg(port));
        return;
    }

    const bool ok = dbu::execute(
        "UPDATE network_ports SET port = ?, net_name = ?, mac = ?, notes = ? "
        "WHERE id = ?",
        {port, dlg.nodeTitle(), dlg.macAddress(), dlg.noteText(), id});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить порт."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("edit"), QStringLiteral("network_port"), id,
        QStringLiteral("Порт %1").arg(port));
    loadPorts();
}

void NetDeviceWidget::removePort()
{
    const QString id = selectedPortId();
    if (id.isEmpty())
        return;
    if (!hasEditPermission())
        return;

    const QString port =
        m_portTable->item(m_portTable->currentRow(), 0)
            ? m_portTable->item(m_portTable->currentRow(), 0)->text()
            : QString();

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Удаление порта"),
        QStringLiteral("Удалить порт <b>%1</b>?").arg(port.isEmpty() ? id : port));
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM network_ports WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить порт."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("network_port"), id,
        QStringLiteral("Порт %1").arg(port));
    loadPorts();
}

// ---------------------------------------------------------------------
// Кабельный журнал (право network - как в меню Сеть)
// ---------------------------------------------------------------------
void NetDeviceWidget::openCableJournal()
{
    if (!openJournalAllowed())
        return;

    NetworkJournalDialog dlg(this);
    dlg.exec();

    // Записи могли измениться в модуле - перечитываем линии.
    loadCableLines();
}

void NetDeviceWidget::openPortMap()
{
    if (!openJournalAllowed())
        return;

    // Переиспользование бывшего мёртвого кода: карта портов коммутатора
    // по cable_journal.commutator_port.
    PortMapDialog dlg(this, m_equipmentId, equipmentName());
    dlg.exec();
}

void NetDeviceWidget::editCableLine(int row, int column)
{
    Q_UNUSED(column);

    if (!openJournalAllowed())
        return;

    const QTableWidgetItem *item = m_lineTable->item(row, 0);
    if (!item)
        return;
    const QString recordId = item->data(Qt::UserRole).toString();
    if (recordId.isEmpty())
        return;

    CableEditDialog dlg(this, recordId); // правка существующей записи
    dlg.exec();

    loadCableLines();
}

// ---------------------------------------------------------------------
// SNMP: поля сохраняются глобальной кнопкой тулбара.
// ---------------------------------------------------------------------
bool NetDeviceWidget::snmpEnabled() const
{
    return m_snmpEnabled && m_snmpEnabled->isChecked();
}

QString NetDeviceWidget::snmpCommunity() const
{
    return m_snmpCommunity ? m_snmpCommunity->text().trimmed() : QString();
}

void NetDeviceWidget::refreshAfterSave()
{
    if (m_equipmentId.isEmpty())
        return;
    loadData();
}

void NetDeviceWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // Вкладка Сеть могла изменить набор адресов, пока карточка была
    // скрыта: обновляем доступность опроса и подсказку.
    updateButtons();
}

// ---------------------------------------------------------------------
// 📡 Опрос портов коммутатора/маршрутизатора по IF-MIB / BRIDGE-MIB
// ---------------------------------------------------------------------
void NetDeviceWidget::pollSnmp()
{
    if (m_equipmentId.isEmpty()) {
        setPollInfo(QStringLiteral("Сначала выберите оборудование."), true);
        return;
    }
    if (m_polling)
        return;

    // Адреса читаем непосредственно перед опросом: на вкладке Сеть
    // их могли изменить/добавить после открытия карточки. У устройства
    // может быть несколько VLAN-адресов - перебираем до первого ответа.
    const QStringList ips = dbu::equipmentSnmpIps(m_equipmentId);
    if (ips.isEmpty()) {
        setPollInfo(QStringLiteral(
            "IP-адрес не задан. Добавьте сетевой интерфейс "
            "на вкладке <b>Сеть</b>."), true);
        updateButtons();
        return;
    }

    // Текущее значение поля важнее БД: пользователь мог изменить
    // community и ещё не нажать глобальную кнопку Сохранить.
    QString community = snmpCommunity();
    if (community.isEmpty()) {
        community = dbu::scalar(
            QStringLiteral("SELECT COALESCE(snmp_community, '') "
                           "FROM equipment WHERE id = ?"),
            {m_equipmentId}).toString().trimmed();
    }

    startSnmpPoll(ips, community);
}

void NetDeviceWidget::startSnmpPoll(const QStringList &ips,
                                    const QString &community)
{
    if (m_polling || m_equipmentId.isEmpty() || ips.isEmpty())
        return;

    m_pollEquipmentId = m_equipmentId;
    m_polling = true;
    m_btnSnmpPoll->setText(QStringLiteral("⏳ Опрос…"));
    setPollInfo(ips.size() > 1
        ? QStringLiteral("Опрос SNMP (%1 адреса)…").arg(ips.size())
        : QStringLiteral("Опрос SNMP…"));
    updateButtons();

    const QStringList targets = ips;
    const QString targetCommunity = community.trimmed();
    const quint16 targetPort = m_snmpPort;
    m_pollWatcher->setFuture(QtConcurrent::run(
        [targets, targetCommunity, targetPort]() {
            return SwitchSnmp::poll(targets, targetCommunity, 900, targetPort,
                                    nullptr);
        }));
}

void NetDeviceWidget::onSnmpPolled()
{
    if (!m_pollWatcher)
        return;

    SwitchPollResult result = m_pollWatcher->result();
    const QString equipmentId = m_pollEquipmentId;
    m_pollEquipmentId.clear();
    m_polling = false;
    m_btnSnmpPoll->setText(QStringLiteral("📡 Опрос SNMP"));

    if (equipmentId != m_equipmentId) {
        // Пока шёл опрос, открыли другую карточку - результат не применяем.
        updateButtons();
        return;
    }

    if (!result.ok) {
        m_switchPoll = SwitchPollResult();
        m_switchPollEquipmentId.clear();
        clearJournalOffer();
        loadPorts();
        setPollInfo(result.error.isEmpty()
                        ? QStringLiteral("SNMP-опрос завершился ошибкой.")
                        : result.error,
                    true);
        m_snmpPollInfo->setToolTip(result.error);
        updateButtons();
        return;
    }

    SwitchSnmp::matchDevices(&result.ports);
    m_switchPoll = result;
    m_switchPollEquipmentId = equipmentId;
    loadPorts();
    rebuildJournalOffer();

    int matchedPorts = 0;
    for (const SwitchPortInfo &port : result.ports) {
        if (port.matchedDeviceCount > 0)
            ++matchedPorts;
    }

    QStringList parts;
    if (!result.target.isEmpty())
        parts << QStringLiteral("адрес: %1").arg(result.target);
    if (!result.sysName.isEmpty())
        parts << QStringLiteral("Коммутатор: %1").arg(result.sysName);
    parts << QStringLiteral("портов: %1").arg(result.ports.size());
    if (result.portsWithMac > 0)
        parts << QStringLiteral("с MAC: %1").arg(result.portsWithMac);
    if (result.fdbEntries > 0)
        parts << QStringLiteral("записей MAC: %1").arg(result.fdbEntries);
    if (matchedPorts > 0)
        parts << QStringLiteral("найдено в БД: %1").arg(matchedPorts);
    else if (result.fdbEntries > 0)
        parts << QStringLiteral("совпадений с БД нет");
    if (result.fdbEntries == 0)
        parts << QStringLiteral("MAC-записей нет");
    if (result.fdbTruncated)
        parts << QStringLiteral("таблица MAC обрезана");

    setPollInfo(QStringLiteral("✅ %1")
                    .arg(parts.join(QStringLiteral(" · "))));
    m_snmpPollInfo->setToolTip(result.sysDescr);
    updateButtons();
}

// ---------------------------------------------------------------------
// Кабельный журнал: предложение сохранить линии по последнему опросу.
// Выключенные/заблокированные порты не сохраняются, уже заведённые
// порты не дублируются. Сохранение - только по явному нажатию кнопки.
// ---------------------------------------------------------------------
void NetDeviceWidget::rebuildJournalOffer()
{
    m_journalPlan = SwitchJournalPlan();
    m_journalPlanEquipmentId.clear();

    if (!m_btnSaveJournal || !m_journalHint)
        return;

    if (m_equipmentId.isEmpty() || !m_switchPoll.ok
        || m_switchPollEquipmentId != m_equipmentId) {
        m_btnSaveJournal->setVisible(false);
        m_journalHint->clear();
        m_journalHint->setVisible(false);
        return;
    }

    m_journalPlan = SwitchJournal::buildPlan(m_equipmentId,
                                             m_switchPoll.ports);
    m_journalPlanEquipmentId = m_equipmentId;

    if (!m_journalPlan.error.isEmpty()) {
        m_journalHint->setStyleSheet(QStringLiteral("color: #b00020;"));
        m_journalHint->setText(m_journalPlan.error);
        m_journalHint->setVisible(true);
        m_btnSaveJournal->setVisible(false);
        updateButtons();
        return;
    }

    if (!m_journalPlan.entries.isEmpty()) {
        const int newCount = int(m_journalPlan.entries.size());
        QString text = QStringLiteral(
            "💡 По опросу можно добавить в кабельный журнал новых линий: "
            "%1 (с СВТ: %2, без СВТ: %3). "
            "Выключенные и заблокированные порты пропускаются.")
            .arg(newCount)
            .arg(m_journalPlan.matchedEntries)
            .arg(m_journalPlan.emptyEntries);
        if (m_journalPlan.existingPorts > 0)
            text += QStringLiteral(" Уже в журнале: %1.")
                        .arg(m_journalPlan.existingPorts);
        m_journalHint->setStyleSheet(QStringLiteral("color: #14532d;"));
        m_journalHint->setText(text);
        m_journalHint->setVisible(true);
        m_btnSaveJournal->setText(
            QStringLiteral("💾 В кабельный журнал (%1)")
                .arg(newCount));
        m_btnSaveJournal->setVisible(true);
        m_btnSaveJournal->setEnabled(true);
    } else {
        QString text;
        if (m_journalPlan.upPorts == 0) {
            text = QStringLiteral(
                "Включённых портов нет — новые линии не создаются.");
        } else {
            text = QStringLiteral(
                "Все включённые порты уже есть в кабельном журнале.");
        }
        m_journalHint->setStyleSheet(QStringLiteral("color: #666;"));
        m_journalHint->setText(text);
        m_journalHint->setVisible(true);
        m_btnSaveJournal->setVisible(false);
    }

    updateButtons();
}

void NetDeviceWidget::clearJournalOffer()
{
    m_journalPlan = SwitchJournalPlan();
    m_journalPlanEquipmentId.clear();
    if (m_btnSaveJournal)
        m_btnSaveJournal->setVisible(false);
    if (m_journalHint) {
        m_journalHint->clear();
        m_journalHint->setVisible(false);
    }
}

void NetDeviceWidget::saveJournalLines()
{
    if (m_equipmentId.isEmpty() || m_journalPlan.entries.isEmpty())
        return;
    if (m_journalPlanEquipmentId != m_equipmentId) {
        rebuildJournalOffer();
        return;
    }
    if (!openJournalAllowed())
        return;

    const SwitchJournalSaveResult result =
        SwitchJournal::savePlan(m_equipmentId, m_journalPlan);
    if (!result.ok) {
        dbu::showError(this, result.error.isEmpty()
            ? QStringLiteral("Не удалось сохранить линии кабельного журнала.")
            : result.error);
        return;
    }

    // Перечитываем и линии, и порты: в таблице портов появляются
    // примечания о новых линиях журнала.
    loadCableLines();
    loadPorts();
    rebuildJournalOffer();

    QString text;
    if (result.inserted > 0) {
        text = QStringLiteral("✅ В кабельный журнал добавлено линий: %1.")
                   .arg(result.inserted);
        if (result.skipped > 0)
            text += QStringLiteral(" Пропущено (уже были): %1.")
                        .arg(result.skipped);
    } else {
        text = QStringLiteral(
            "ℹ️ Новых линий нет — все включённые порты уже в журнале.");
    }
    m_journalHint->setStyleSheet(QStringLiteral("color: #14532d;"));
    m_journalHint->setText(text);
    m_journalHint->setVisible(true);
    m_btnSaveJournal->setVisible(false);
    updateButtons();
}

void NetDeviceWidget::setPollInfo(const QString &text, bool error)
{
    if (!m_snmpPollInfo)
        return;
    m_snmpPollInfo->setStyleSheet(error
        ? QStringLiteral("color: #b00020;")
        : QStringLiteral("color: #666;"));
    m_snmpPollInfo->setText(text);
}

// ---------------------------------------------------------------------
// Модель - значение комбо читает глобальное сохранение
// (MainWindow::saveEquipmentData: колонка model + ensureEntry в
// справочник класса). Отдельный UPDATE здесь не нужен.
// ---------------------------------------------------------------------
QString NetDeviceWidget::currentModelText() const
{
    return m_modelCombo ? m_modelCombo->currentText().trimmed() : QString();
}

void NetDeviceWidget::setModelDictTypes(const QStringList &codes)
{
    const QString prev = m_modelCombo ? m_modelCombo->currentText() : QString();
    m_modelDictTypes = codes;
    if (!m_modelCombo)
        return;
    m_modelCombo->clear();
    m_modelCombo->addItems(dictmodels::listModels(m_modelDictTypes));
    if (m_modelCombo->completer())
        m_modelCombo->completer()->setModel(m_modelCombo->model());
    m_modelCombo->setEditText(prev);
}

// ---------------------------------------------------------------------
// Сервисное
// ---------------------------------------------------------------------
QString NetDeviceWidget::equipmentName() const
{
    if (m_equipmentId.isEmpty())
        return QString();

    const QVariant v = dbu::scalar(
        "SELECT COALESCE(NULLIF(TRIM(COALESCE(inventory_number, '') || ' ' || "
        "COALESCE(model, '')), ''), NULLIF(network_name, ''), id) "
        "FROM equipment WHERE id = ?", {m_equipmentId});
    return v.toString();
}

bool NetDeviceWidget::hasEditPermission()
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(QStringLiteral("equipment_edit")))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 QStringLiteral("equipment_edit"),
                 QStringLiteral("Отказано в доступе: equipment_edit"));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для выполнения этого действия.\n\n"
                       "Обратитесь к администратору."));
    return false;
}

bool NetDeviceWidget::openJournalAllowed()
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(QStringLiteral("network")))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 QStringLiteral("network"),
                 QStringLiteral("Отказано в доступе: network"));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для работы с кабельным журналом.\n\n"
                       "Обратитесь к администратору."));
    return false;
}
