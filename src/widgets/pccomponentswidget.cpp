#include "pccomponentswidget.h"
#include "componenttablewidget.h"

#include "database/db_utils.h"
#include "database/dbquery.h"

#include <QFont>
#include <QHash>
#include <QLabel>
#include <QToolBox>
#include <QVBoxLayout>
#include <QVariant>

PCComponentsWidget::PCComponentsWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(this);
    QFont contextFont = m_contextLabel->font();
    contextFont.setBold(true);
    m_contextLabel->setFont(contextFont);
    layout->addWidget(m_contextLabel);

    // QToolBox вместо QTabWidget: секции компонентов раскрываются
    // вертикально, не нужно листать горизонтальный ряд вкладок.
    m_toolBox = new QToolBox(this);
    layout->addWidget(m_toolBox, 1);

    const struct {
        const char *code;
        const char *title;
    } tabDefinitions[] = {
        { "cpu", "Процессор" },
        { "ram", "Память" },
        { "storage", "Накопители" },
        { "gpu", "Видеокарты" },
        { "motherboard", "Материнская плата" },
        { "psu", "Блок питания" },
        { "case", "Корпус" },
        { "optical", "Оптические приводы" },
        { "sound", "Звук" },
        { "network", "Сеть" },
        // Этап 8 (спецификация §7.2): группы gbCreader/gbModem/gbUSB/gbPCI.
        // Дисковод FDD удалён как устаревшая сущность; cardreader/modem
        // импортируются из CREADER_*/MODEM_*, USB/PCI - из USB_*/PCI_*.
        { "cardreader", "Картридеры" },
        { "modem", "Модемы" },
        { "usb", "USB-устройства" },
        { "pci", "PCI-устройства" }
    };

    for (const auto &definition : tabDefinitions) {
        const QString title = QString::fromUtf8(definition.title);
        auto *table = new ComponentTableWidget({ QString::fromUtf8(definition.code) },
                                               title, m_toolBox);
        m_toolBox->addItem(table, title);
        m_tables.append(table);
    }

    updateContextLabel();
}

void PCComponentsWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    for (ComponentTableWidget *table : m_tables)
        table->setEquipmentId(id);
    updateContextLabel();
}

void PCComponentsWidget::updateContextLabel()
{
    if (!m_contextLabel)
        return;

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Комплектующие: оборудование не выбрано"));
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    const QString equipmentName = name.isValid() ? name.toString()
                                                 : m_equipmentId;
    m_contextLabel->setText(QStringLiteral("Комплектующие: %1").arg(equipmentName));
}

void PCComponentsWidget::loadData()
{
    updateContextLabel();

    QStringList types;
    for (ComponentTableWidget *table : m_tables)
        types += table->componentTypes();

    if (m_equipmentId.isEmpty() || types.isEmpty()) {
        for (ComponentTableWidget *table : m_tables)
            table->setRows({});
        return;
    }

    // Одна выборка на все секции вместо отдельного SELECT на каждую:
    // при удалённой БД каждый запрос - это полный network round-trip.
    QStringList marks;
    marks.reserve(types.size());
    for (int i = 0; i < types.size(); ++i)
        marks << QStringLiteral("?");

    QVariantList bindings;
    bindings << m_equipmentId;
    for (const QString &type : types)
        bindings << type;

    const QString sql =
        QStringLiteral(
            "SELECT c.id, c.component_type, c.model, COALESCE(m.name, ''), "
            "c.serial_number, c.inventory_number, c.position, c.spec1, c.spec2, "
            "c.num1, c.status "
            "FROM equipment_components c "
            "LEFT JOIN manufacturers m ON m.id = c.manufacturer_id "
            "WHERE c.equipment_id = ? AND c.component_type IN (%1) "
            "ORDER BY c.position, c.component_type, c.model COLLATE NOCASE")
            .arg(marks.join(QStringLiteral(", ")));

    QHash<QString, QVector<ComponentTableRow>> rowsByType;
    DbQuery q = dbu::select(sql, bindings);
    while (q.next()) {
        ComponentTableRow row;
        row.id              = q.value(0).toString();
        row.type            = q.value(1).toString();
        row.model           = q.value(2).toString();
        row.manufacturer    = q.value(3).toString();
        row.serialNumber    = q.value(4).toString();
        row.inventoryNumber = q.value(5).toString();
        row.position        = q.value(6).toInt();
        row.spec1           = q.value(7).toString();
        row.spec2           = q.value(8).toString();
        row.num1            = q.value(9);
        row.status          = q.value(10).toString();
        rowsByType[row.type].append(row);
    }

    for (ComponentTableWidget *table : m_tables) {
        QVector<ComponentTableRow> rows;
        for (const QString &type : table->componentTypes())
            rows += rowsByType.value(type);
        table->setRows(rows);
    }
}

void PCComponentsWidget::saveData()
{
    for (ComponentTableWidget *table : m_tables)
        table->saveData();
}
