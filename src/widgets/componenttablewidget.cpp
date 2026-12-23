#include "componenttablewidget.h"
#include "componenteditordialog.h"
#include "componenttypes.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "modules/zipstore/zipstore.h"        // этап 20В: defaults
#include "modules/zipstore/dispatchdialog.h"  // этап 20В: диалог отправки
#include "modules/zipstore/issuefromstoredialog.h" // выдача со склада

#include <QColor>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

ComponentTableWidget::ComponentTableWidget(const QStringList &componentTypes,
                                           const QString &title,
                                           QWidget *parent)
    : QWidget(parent)
    , m_types(componentTypes)
{
    setupUi(title);
    updateButtons();
}

void ComponentTableWidget::setupUi(const QString &title)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_titleLabel = new QLabel(title, this);
    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);

    // Выдача готовой позиции со склада в текущую карточку. Показываются
    // только доступные позиции подходящего складского типа.
    m_fromStoreButton = new QPushButton(QStringLiteral("Со склада…"), this);
    m_fromStoreButton->setObjectName(QStringLiteral("addFromStoreButton"));
    m_fromStoreButton->setToolTip(QStringLiteral(
        "Выдать в карточку комплектующее со склада ЗИП: выбор только "
        "позиций в наличии, с датой выдачи и историей склада"));
    m_addButton = new QPushButton(QStringLiteral("Добавить"), this);
    m_addButton->setObjectName(QStringLiteral("componentAddButton"));
    m_editButton = new QPushButton(QStringLiteral("Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("Удалить"), this);
    // Этап 20В: отправка выбранного комплектующего на склад ЗИП.
    m_storeButton = new QPushButton(QStringLiteral("На склад…"), this);
    m_storeButton->setToolTip(QStringLiteral(
        "Отправить комплектующее на склад ЗИП (создаст позицию склада, "
        "строке будет присвоен статус <b>На складе</b>)"));

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_titleLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_fromStoreButton);
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_editButton);
    headerLayout->addWidget(m_deleteButton);
    headerLayout->addWidget(m_storeButton);
    layout->addLayout(headerLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(10);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->setWordWrap(false);

    QString spec1 = QStringLiteral("Характеристика 1");
    QString spec2 = QStringLiteral("Характеристика 2");
    QString num1 = QStringLiteral("Число");
    if (m_types.size() == 1) {
        for (const ComponentTypeInfo &info : componenttypes::all()) {
            if (info.code == m_types.first()) {
                spec1 = info.spec1Label;
                spec2 = info.spec2Label;
                num1 = info.num1Label;
                break;
            }
        }
    }

    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Тип"), QStringLiteral("Модель"), QStringLiteral("Производитель"),
        QStringLiteral("Серийный №"), QStringLiteral("Инв. №"), QStringLiteral("Позиция"),
        spec1, spec2, num1, QStringLiteral("Статус")
    });
    layout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 8px;"));
    layout->addWidget(m_emptyLabel);

    connect(m_fromStoreButton, &QPushButton::clicked,
            this, &ComponentTableWidget::addFromStoreItem);
    connect(m_addButton, &QPushButton::clicked, this, &ComponentTableWidget::addItem);
    connect(m_editButton, &QPushButton::clicked, this, &ComponentTableWidget::editItem);
    connect(m_deleteButton, &QPushButton::clicked, this, &ComponentTableWidget::removeItem);
    connect(m_storeButton, &QPushButton::clicked, this, &ComponentTableWidget::sendToStoreItem);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &ComponentTableWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editItem(); });
}

void ComponentTableWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString ComponentTableWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

QStringList ComponentTableWidget::placeholders() const
{
    QStringList result;
    result.reserve(m_types.size());
    for (int i = 0; i < m_types.size(); ++i)
        result.append(QStringLiteral("?"));
    return result;
}

void ComponentTableWidget::reload()
{
    if (m_equipmentId.isEmpty() || m_types.isEmpty()) {
        setRows({});
        return;
    }

    QVariantList bindings;
    bindings << m_equipmentId;
    for (const QString &type : m_types)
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
            .arg(placeholders().join(QStringLiteral(", ")));

    QVector<ComponentTableRow> rows;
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
        rows.append(row);
    }
    setRows(rows);
}

void ComponentTableWidget::setRows(const QVector<ComponentTableRow> &rows)
{
    m_table->setRowCount(0);
    for (const ComponentTableRow &row : rows)
        appendRow(row);

    if (m_equipmentId.isEmpty())
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
    else
        m_emptyLabel->setText(QStringLiteral("Нет добавленных комплектующих."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
}

void ComponentTableWidget::appendRow(const ComponentTableRow &data)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    auto *typeItem = new QTableWidgetItem(componenttypes::title(data.type));
    typeItem->setData(Qt::UserRole, data.id);
    m_table->setItem(row, 0, typeItem);
    m_table->setItem(row, 1, new QTableWidgetItem(data.model));
    m_table->setItem(row, 2, new QTableWidgetItem(data.manufacturer));
    m_table->setItem(row, 3, new QTableWidgetItem(data.serialNumber));
    m_table->setItem(row, 4, new QTableWidgetItem(data.inventoryNumber));

    auto *positionItem = new QTableWidgetItem(QString::number(data.position));
    positionItem->setTextAlignment(Qt::AlignCenter);
    m_table->setItem(row, 5, positionItem);

    m_table->setItem(row, 6, new QTableWidgetItem(data.spec1));
    m_table->setItem(row, 7, new QTableWidgetItem(data.spec2));

    const QString numText = data.num1.isNull()
                                ? QString()
                                : QString::number(data.num1.toDouble(), 'g', 10);
    auto *numItem = new QTableWidgetItem(numText);
    numItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_table->setItem(row, 8, numItem);

    auto *statusItem = new QTableWidgetItem(
        ComponentEditorDialog::statusTitle(data.status));
    if (data.status == QLatin1String("written_off"))
        statusItem->setForeground(QColor(QStringLiteral("#999999")));
    else if (data.status == QLatin1String("repair"))
        statusItem->setForeground(QColor(QStringLiteral("#b35c00")));
    else if (data.status == QLatin1String("storage"))
        statusItem->setForeground(QColor(QStringLiteral("#1f6fb2")));
    m_table->setItem(row, 9, statusItem);
}

void ComponentTableWidget::selectRow(const QString &id)
{
    if (id.isEmpty())
        return;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const QTableWidgetItem *item = m_table->item(row, 0);
        if (item && item->data(Qt::UserRole).toString() == id) {
            m_table->selectRow(row);
            return;
        }
    }
}

void ComponentTableWidget::updateButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedId().isEmpty();
    // Этап 20В: право warehouse (складская операция) - без него кнопки
    // склада неактивны всегда.
    const bool canUseStore =
        DatabaseManager::instance().hasPermission("warehouse");
    const bool canStore = hasEquipment && hasSelection && canUseStore;
    m_fromStoreButton->setEnabled(hasEquipment && canUseStore);
    m_addButton->setEnabled(hasEquipment);
    m_editButton->setEnabled(hasEquipment && hasSelection);
    m_deleteButton->setEnabled(hasEquipment && hasSelection);
    m_storeButton->setEnabled(canStore);
}

void ComponentTableWidget::sendToStoreItem()
{
    const QString id = selectedId();
    if (id.isEmpty() || m_equipmentId.isEmpty())
        return;

    // Уже на складе - тихая блокировка (кнопка и так disabled, но
    // страховка от гонки с перегенерацией таблицы).
    const QVariantMap def = zipstore::dispatchDefaultsForComponent(id);
    if (def.isEmpty()) {
        dbu::showError(this, QStringLiteral(
            "Комплектующее не найдено в базе."));
        return;
    }
    if (def.value("on_store", 0).toInt() != 0) {
        QMessageBox::information(this, QStringLiteral("Отправка на склад"),
            QStringLiteral("Комплектующее уже числится на складе ЗИП."));
        return;
    }

    DispatchToStoreDialog dlg(def, this);
    if (dlg.exec() == QDialog::Accepted && dlg.performed())
        reload();
}

void ComponentTableWidget::addFromStoreItem()
{
    if (m_equipmentId.isEmpty()
        || !DatabaseManager::instance().hasPermission("warehouse"))
        return;

    IssueFromStoreDialog dialog(m_types, m_equipmentId, this);
    if (dialog.exec() == QDialog::Accepted) {
        reload();
        selectRow(dialog.createdComponentId());
    }
}

void ComponentTableWidget::addItem()
{
    if (m_equipmentId.isEmpty())
        return;

    // Тип новой записи определяется секцией, из которой нажата кнопка
    // Добавить; диалог получает его и фиксирует поле Тип.
    ComponentEditorDialog dialog(m_equipmentId, QString(), this, m_types.value(0));
    if (dialog.exec() == QDialog::Accepted) {
        const QString id = dialog.savedId();
        reload();
        selectRow(id);
    }
}

void ComponentTableWidget::editItem()
{
    const QString id = selectedId();
    if (id.isEmpty() || m_equipmentId.isEmpty())
        return;

    ComponentEditorDialog dialog(m_equipmentId, id, this);
    if (dialog.exec() == QDialog::Accepted) {
        reload();
        selectRow(id);
    }
}

void ComponentTableWidget::removeItem()
{
    const QString id = selectedId();
    if (id.isEmpty() || m_equipmentId.isEmpty())
        return;

    int row = -1;
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (!selected.isEmpty())
        row = selected.first()->row();

    QString description;
    if (row >= 0) {
        const QTableWidgetItem *typeItem = m_table->item(row, 0);
        const QTableWidgetItem *modelItem = m_table->item(row, 1);
        description = QStringLiteral("%1 %2")
                          .arg(typeItem ? typeItem->text() : QString(),
                               modelItem ? modelItem->text() : QString())
                          .trimmed();
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Удаление комплектующего"),
        QStringLiteral("Удалить запись <b>%1</b>?").arg(description),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM equipment_components WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить комплектующее."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("equipment_component"), id,
        QStringLiteral("Удалено комплектующее: %1").arg(description));

    reload();
}

void ComponentTableWidget::saveData()
{
    // Изменения сохраняются в диалогах; отдельного сохранения таблицы нет.
}
