#include "networkinterfaceswidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

bool isValidIpv4(const QString &value)
{
    static const QRegularExpression re(
        QStringLiteral("^((25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\.){3}"
                       "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)$"));
    return re.match(value).hasMatch();
}

bool isValidMac(const QString &value)
{
    static const QRegularExpression re(
        QStringLiteral("^([0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}$"));
    return re.match(value).hasMatch();
}

class NetworkInterfaceDialog : public QDialog
{
public:
    NetworkInterfaceDialog(const QString &equipmentId,
                           const QString &interfaceId = QString(),
                           QWidget *parent = nullptr)
        : QDialog(parent)
        , m_equipmentId(equipmentId)
        , m_id(interfaceId)
    {
        setupUi();
        if (!m_id.isEmpty())
            loadData();
    }

    QString savedId() const { return m_id; }

private:
    void setupUi()
    {
        setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление сетевого интерфейса")
                                      : QStringLiteral("Редактирование сетевого интерфейса"));
        resize(500, 430);

        m_name = new QLineEdit(this);
        m_name->setPlaceholderText(QStringLiteral("например, eth0"));
        m_ip = new QLineEdit(this);
        m_mac = new QLineEdit(this);
        m_mac->setPlaceholderText(QStringLiteral("AA:BB:CC:DD:EE:FF"));
        m_mask = new QLineEdit(this);
        m_gateway = new QLineEdit(this);
        m_vlan = new QLineEdit(this);

        m_speed = new QSpinBox(this);
        m_speed->setRange(0, 1000000);
        m_speed->setSuffix(QStringLiteral(" Мбит/с"));
        m_speed->setSpecialValueText(QStringLiteral("не указана"));

        m_dhcp = new QCheckBox(QStringLiteral("Получать адрес автоматически (DHCP)"), this);
        m_notes = new QPlainTextEdit(this);
        m_notes->setFixedHeight(80);

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("Имя:"), m_name);
        form->addRow(QStringLiteral("IP-адрес:"), m_ip);
        form->addRow(QStringLiteral("MAC-адрес:"), m_mac);
        form->addRow(QStringLiteral("Маска подсети:"), m_mask);
        form->addRow(QStringLiteral("Шлюз:"), m_gateway);
        form->addRow(QStringLiteral("Скорость:"), m_speed);
        form->addRow(QStringLiteral("VLAN:"), m_vlan);
        form->addRow(QString(), m_dhcp);
        form->addRow(QStringLiteral("Примечание:"), m_notes);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel,
                                             this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &NetworkInterfaceDialog::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(buttons);
    }

    void loadData()
    {
        DbQuery q = dbu::select(
            "SELECT name, ip_address, mac_address, subnet_mask, gateway, speed, vlan, "
            "is_dhcp, notes FROM network_interfaces WHERE id = ?", {m_id});
        if (!q.next())
            return;

        m_name->setText(q.value(0).toString());
        m_ip->setText(q.value(1).toString());
        m_mac->setText(q.value(2).toString());
        m_mask->setText(q.value(3).toString());
        m_gateway->setText(q.value(4).toString());
        m_speed->setValue(q.value(5).toInt());
        m_vlan->setText(q.value(6).toString());
        m_dhcp->setChecked(q.value(7).toBool());
        m_notes->setPlainText(q.value(8).toString());
    }

    void save()
    {
        if (m_equipmentId.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Не выбрано оборудование."));
            return;
        }

        const QString name = m_name->text().trimmed();
        const QString ip = m_ip->text().trimmed();
        const QString mac = m_mac->text().trimmed();

        if (name.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Укажите имя интерфейса."));
            m_name->setFocus();
            return;
        }

        if (!ip.isEmpty() && !isValidIpv4(ip)) {
            const auto answer = QMessageBox::question(
                this, QStringLiteral("Проверка IP-адреса"),
                QStringLiteral("Значение <b>%1</b> не похоже на IPv4-адрес.\n"
                               "Всё равно сохранить?").arg(ip),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes)
                return;
        }

        if (!mac.isEmpty() && !isValidMac(mac)) {
            const auto answer = QMessageBox::question(
                this, QStringLiteral("Проверка MAC-адреса"),
                QStringLiteral("Значение <b>%1</b> не похоже на MAC-адрес.\n"
                               "Всё равно сохранить?").arg(mac),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes)
                return;
        }

        const QVariantList values = {
            name, ip, mac, m_mask->text().trimmed(), m_gateway->text().trimmed(),
            m_speed->value(), m_vlan->text().trimmed(), m_dhcp->isChecked() ? 1 : 0,
            m_notes->toPlainText().trimmed()
        };

        bool ok = false;
        if (m_id.isEmpty()) {
            m_id = dbu::uuid();
            ok = dbu::execute(
                "INSERT INTO network_interfaces "
                "(id, equipment_id, name, ip_address, mac_address, subnet_mask, gateway, "
                "speed, vlan, is_dhcp, notes, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
                QVariantList{ m_id, m_equipmentId } + values);
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("network_interface"), m_id,
                    QStringLiteral("Добавлен сетевой интерфейс: %1").arg(name));
            }
        } else {
            ok = dbu::execute(
                "UPDATE network_interfaces SET name = ?, ip_address = ?, mac_address = ?, "
                "subnet_mask = ?, gateway = ?, speed = ?, vlan = ?, is_dhcp = ?, notes = ? "
                "WHERE id = ?",
                values + QVariantList{ m_id });
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("update"), QStringLiteral("network_interface"), m_id,
                    QStringLiteral("Изменён сетевой интерфейс: %1").arg(name));
            }
        }

        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить сетевой интерфейс."));
            return;
        }
        // Единый стандарт IP: карточка получает адрес первого
        // введённого интерфейса (см. dbu::syncEquipmentIpAddress).
        dbu::syncEquipmentIpAddress(m_equipmentId);
        accept();
    }

    QString m_equipmentId;
    QString m_id;

    QLineEdit      *m_name = nullptr;
    QLineEdit      *m_ip = nullptr;
    QLineEdit      *m_mac = nullptr;
    QLineEdit      *m_mask = nullptr;
    QLineEdit      *m_gateway = nullptr;
    QSpinBox       *m_speed = nullptr;
    QLineEdit      *m_vlan = nullptr;
    QCheckBox      *m_dhcp = nullptr;
    QPlainTextEdit *m_notes = nullptr;
};

} // namespace

NetworkInterfacesWidget::NetworkInterfacesWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void NetworkInterfacesWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("Сетевые интерфейсы"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    m_addButton = new QPushButton(QStringLiteral("Добавить"), this);
    m_editButton = new QPushButton(QStringLiteral("Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("Удалить"), this);

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_contextLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_editButton);
    headerLayout->addWidget(m_deleteButton);
    layout->addLayout(headerLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(9);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Имя"), QStringLiteral("IP"), QStringLiteral("MAC"),
        QStringLiteral("Маска"), QStringLiteral("Шлюз"), QStringLiteral("Скорость"),
        QStringLiteral("VLAN"), QStringLiteral("DHCP"), QStringLiteral("Примечание")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(8, QHeaderView::Stretch);
    layout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 8px;"));
    layout->addWidget(m_emptyLabel);

    connect(m_addButton, &QPushButton::clicked,
            this, &NetworkInterfacesWidget::addInterface);
    connect(m_editButton, &QPushButton::clicked,
            this, &NetworkInterfacesWidget::editInterface);
    connect(m_deleteButton, &QPushButton::clicked,
            this, &NetworkInterfacesWidget::removeInterface);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &NetworkInterfacesWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editInterface(); });
}

void NetworkInterfacesWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString NetworkInterfacesWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void NetworkInterfacesWidget::updateButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedId().isEmpty();
    m_addButton->setEnabled(hasEquipment);
    m_editButton->setEnabled(hasEquipment && hasSelection);
    m_deleteButton->setEnabled(hasEquipment && hasSelection);
}

void NetworkInterfacesWidget::loadData()
{
    m_table->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Сетевые интерфейсы: оборудование не выбрано"));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        updateButtons();
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(network_name, ''), NULLIF(inventory_number, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("Сетевые интерфейсы: %1")
            .arg(name.isValid() ? name.toString() : m_equipmentId));

    DbQuery q = dbu::select(
        "SELECT id, name, ip_address, mac_address, subnet_mask, gateway, speed, vlan, "
        "is_dhcp, notes FROM network_interfaces WHERE equipment_id = ? ORDER BY name",
        {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *nameItem = new QTableWidgetItem(q.value(1).toString());
        nameItem->setData(Qt::UserRole, q.value(0).toString());
        m_table->setItem(row, 0, nameItem);
        m_table->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_table->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_table->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_table->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));

        const int speed = q.value(6).toInt();
        auto *speedItem = new QTableWidgetItem(
            speed > 0 ? QStringLiteral("%1 Мбит/с").arg(speed) : QString());
        speedItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, 5, speedItem);

        m_table->setItem(row, 6, new QTableWidgetItem(q.value(7).toString()));

        auto *dhcpItem = new QTableWidgetItem(q.value(8).toBool() ? QStringLiteral("Да")
                                                                  : QStringLiteral("Нет"));
        dhcpItem->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, 7, dhcpItem);
        m_table->setItem(row, 8, new QTableWidgetItem(q.value(9).toString()));
    }

    m_emptyLabel->setText(QStringLiteral("Сетевые интерфейсы не добавлены."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
}

void NetworkInterfacesWidget::addInterface()
{
    if (m_equipmentId.isEmpty())
        return;
    NetworkInterfaceDialog dialog(m_equipmentId, QString(), this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void NetworkInterfacesWidget::editInterface()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    NetworkInterfaceDialog dialog(m_equipmentId, id, this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void NetworkInterfacesWidget::removeInterface()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление интерфейса"),
        QStringLiteral("Удалить выбранный сетевой интерфейс?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM network_interfaces WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить сетевой интерфейс."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("network_interface"), id,
        QStringLiteral("Удалён сетевой интерфейс"));
    // Единый стандарт IP: карточка следует за первым оставшимся
    // интерфейсом (удалён последний - колонка очищается).
    dbu::syncEquipmentIpAddress(m_equipmentId);
    loadData();
}

void NetworkInterfacesWidget::saveData()
{
    // Изменения сохраняются в диалогах.
}
