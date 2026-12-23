#include "containereditordialog.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "csv_exporter.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include "database/dbquery.h"

namespace {

struct ContainerFormData {
    QString name;
    QString type;
    QString locationId;
    QString parentContainerId;
    QString model;
    QString manufacturerId;
    QString serialNumber;
    QString inventoryNumber;
    int height = 0;
    int width = 0;
    int depth = 0;
    int maxWeight = 0;
    QString description;
};

QString containerTypeDisplay(const QString &type)
{
    if (type == QLatin1String("server_rack")) return QStringLiteral("Серверная стойка");
    if (type == QLatin1String("cabinet"))     return QStringLiteral("Шкаф");
    if (type == QLatin1String("ups"))         return QStringLiteral("ИБП");
    if (type == QLatin1String("patch_panel")) return QStringLiteral("Патч-панель");
    if (type == QLatin1String("case"))        return QStringLiteral("Корпус");
    return type;
}

/** Высота контейнера/стойки в U: значения > 100 трактуем как мм
 *  (1U = 44,45 мм), 0 - не задана. */
int containerHeightU(int storedHeight)
{
    if (storedHeight > 100)
        return qBound(1, qRound(static_cast<double>(storedHeight) / 44.45), 999);
    return qBound(0, storedHeight, 999);
}

QString containerTypeIcon(const QString &type)
{
    if (type == QLatin1String("server_rack")) return QStringLiteral("🗄️");
    if (type == QLatin1String("cabinet"))     return QStringLiteral("🗃️");
    if (type == QLatin1String("ups"))         return QStringLiteral("🔋");
    if (type == QLatin1String("patch_panel")) return QStringLiteral("🔌");
    if (type == QLatin1String("case"))        return QStringLiteral("📦");
    return QStringLiteral("📦");
}

/** Построить плоский список локаций в иерархическом порядке DFS:
 *  здание -> отдел/этаж -> кабинет (этап 16 - как в
 *  mainwindow: рекурсивный CTE, порядок по path, эмодзи типов). */
QVector<QPair<QString, QString>> buildLocationOptions()
{
    QVector<QPair<QString, QString>> result;
    DbQuery query = dbu::select(QStringLiteral(
        "WITH RECURSIVE lx(id, name, type, lvl, path) AS ("
        "  SELECT id, name, type, 0, name FROM locations "
        "   WHERE parent_id IS NULL "
        "  UNION ALL "
        "  SELECT l.id, l.name, l.type, lx.lvl + 1, lx.path || '/' || l.name "
        "  FROM locations l JOIN lx ON l.parent_id = lx.id) "
        "SELECT id, name, type, lvl FROM lx ORDER BY path"));
    while (query.next()) {
        const QString id = query.value(0).toString();
        const QString name = query.value(1).toString();
        const QString type = query.value(2).toString();
        const int lvl = query.value(3).toInt();
        QString emoji;
        if (type == QLatin1String("territory"))
            emoji = QStringLiteral("🌍");
        else if (type == QLatin1String("building"))
            emoji = QStringLiteral("🏢");
        else if (type == QLatin1String("department"))
            emoji = QStringLiteral("🏬");
        else if (type == QLatin1String("warehouse"))
            emoji = QStringLiteral("🏭");
        else if (type == QLatin1String("floor"))
            emoji = QStringLiteral("🏛️");
        else
            emoji = QStringLiteral("🚪"); // room / прочее
        result.append({ id,
                        QString(2 * lvl, QLatin1Char(' ')) + emoji
                            + QLatin1Char(' ') + name });
    }

    // Осиротевшие записи (битый parent_id) - в конец, чтобы не терялись.
    DbQuery orphans = dbu::select(QStringLiteral(
        "SELECT id, name FROM locations l "
        "WHERE parent_id IS NOT NULL "
        "  AND NOT EXISTS (SELECT 1 FROM locations p WHERE p.id = l.parent_id)"));
    while (orphans.next())
        result.append({ orphans.value(0).toString(), orphans.value(1).toString() });
    return result;
}

QVector<QPair<QString, QString>> containerTypeOptions()
{
    return {
        {QStringLiteral("server_rack"), containerTypeDisplay(QStringLiteral("server_rack"))},
        {QStringLiteral("cabinet"),     containerTypeDisplay(QStringLiteral("cabinet"))},
        {QStringLiteral("ups"),         containerTypeDisplay(QStringLiteral("ups"))},
        {QStringLiteral("patch_panel"), containerTypeDisplay(QStringLiteral("patch_panel"))},
        {QStringLiteral("case"),        containerTypeDisplay(QStringLiteral("case"))}
    };
}

/**
 * Диалог создания/редактирования одного контейнера.
 * @return true, если пользователь подтвердил корректно заполненные данные.
 */
bool runContainerForm(QWidget *parent, ContainerFormData &data,
                      const QString &excludeId, const QString &title)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.resize(520, 620);

    auto *mainLayout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout();

    auto *nameEdit = new QLineEdit(data.name, &dialog);
    auto *typeCombo = new QComboBox(&dialog);
    for (const auto &opt : containerTypeOptions())
        typeCombo->addItem(opt.second, opt.first);
    int typeIndex = typeCombo->findData(data.type);
    typeCombo->setCurrentIndex(typeIndex >= 0 ? typeIndex : 0);

    auto *locationCombo = new QComboBox(&dialog);
    const auto locations = buildLocationOptions();
    for (const auto &opt : locations)
        locationCombo->addItem(opt.second, opt.first);
    int locIndex = locationCombo->findData(data.locationId);
    locationCombo->setCurrentIndex(locIndex >= 0 ? locIndex : 0);

    auto *parentCombo = new QComboBox(&dialog);
    parentCombo->addItem(QStringLiteral("- Нет -"), QString());
    {
        DbQuery containers = dbu::select(
            QStringLiteral("SELECT id, name FROM containers "
                           "WHERE id <> ? ORDER BY name"),
            {excludeId.isEmpty() ? QVariant(QString()) : QVariant(excludeId)});
        while (containers.next())
            parentCombo->addItem(containers.value(1).toString(), containers.value(0));
    }
    int parentIndex = parentCombo->findData(data.parentContainerId);
    parentCombo->setCurrentIndex(parentIndex >= 0 ? parentIndex : 0);

    auto *modelCombo = new QComboBox(&dialog);
    modelCombo->setEditable(true);
    modelCombo->setInsertPolicy(QComboBox::NoInsert);
    modelCombo->addItem(QString(), QString());
    {
        DbQuery models = dbu::select(
            QStringLiteral("SELECT DISTINCT name FROM component_models "
                           "WHERE component_type IN ('network_device','case') "
                           "AND name IS NOT NULL AND name <> '' ORDER BY name"));
        while (models.next())
            modelCombo->addItem(models.value(0).toString(), models.value(0));
    }
    modelCombo->setCurrentText(data.model);

    auto *manufacturerCombo = new QComboBox(&dialog);
    manufacturerCombo->addItem(QStringLiteral("- Не выбран -"), QString());
    {
        DbQuery manufacturers = dbu::select(
            QStringLiteral("SELECT id, name FROM manufacturers ORDER BY name"));
        while (manufacturers.next())
            manufacturerCombo->addItem(manufacturers.value(1).toString(), manufacturers.value(0));
    }
    int manIndex = manufacturerCombo->findData(data.manufacturerId);
    manufacturerCombo->setCurrentIndex(manIndex >= 0 ? manIndex : 0);

    auto *serialEdit = new QLineEdit(data.serialNumber, &dialog);
    auto *inventoryEdit = new QLineEdit(data.inventoryNumber, &dialog);

    auto *heightSpin = new QSpinBox(&dialog);
    auto *widthSpin = new QSpinBox(&dialog);
    auto *depthSpin = new QSpinBox(&dialog);
    // Высота контейнера/стойки хранится в юнитах (U), 0 - не задана
    // (для стойки отображается стандартная 42U). Ширина/глубина - в мм.
    heightSpin->setRange(0, 999);
    heightSpin->setSuffix(QStringLiteral(" U"));
    for (QSpinBox *spin : {widthSpin, depthSpin}) {
        spin->setRange(0, 100000);
        spin->setSuffix(QStringLiteral(" мм"));
    }
    heightSpin->setValue(data.height);
    widthSpin->setValue(data.width);
    depthSpin->setValue(data.depth);

    auto *weightSpin = new QSpinBox(&dialog);
    weightSpin->setRange(0, 1000000);
    weightSpin->setSuffix(QStringLiteral(" кг"));
    weightSpin->setValue(data.maxWeight);

    auto *descriptionEdit = new QPlainTextEdit(data.description, &dialog);
    descriptionEdit->setMinimumHeight(70);

    form->addRow(QStringLiteral("Название:"), nameEdit);
    form->addRow(QStringLiteral("Тип:"), typeCombo);
    form->addRow(QStringLiteral("Локация:"), locationCombo);
    form->addRow(QStringLiteral("Родительский контейнер:"), parentCombo);
    form->addRow(QStringLiteral("Модель:"), modelCombo);
    form->addRow(QStringLiteral("Производитель:"), manufacturerCombo);
    form->addRow(QStringLiteral("Серийный №:"), serialEdit);
    form->addRow(QStringLiteral("Инв. №:"), inventoryEdit);
    form->addRow(QStringLiteral("Высота (U):"), heightSpin);
    form->addRow(QStringLiteral("Ширина:"), widthSpin);
    form->addRow(QStringLiteral("Глубина:"), depthSpin);
    form->addRow(QStringLiteral("Макс. вес:"), weightSpin);
    form->addRow(QStringLiteral("Описание:"), descriptionEdit);
    mainLayout->addLayout(form);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    box->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    box->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    mainLayout->addWidget(box);

    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, [&]() {
        if (nameEdit->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("Проверка"),
                                 QStringLiteral("Название обязательно для заполнения."));
            nameEdit->setFocus();
            return;
        }
        if (locationCombo->currentData().toString().isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("Проверка"),
                                 QStringLiteral("Необходимо выбрать локацию."));
            return;
        }
        if (parentCombo->currentData().toString() == excludeId && !excludeId.isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("Проверка"),
                                 QStringLiteral("Контейнер не может быть родителем сам себе."));
            return;
        }
        dialog.accept();
    });

    if (dialog.exec() != QDialog::Accepted)
        return false;

    data.name = nameEdit->text().trimmed();
    data.type = typeCombo->currentData().toString();
    data.locationId = locationCombo->currentData().toString();
    data.parentContainerId = parentCombo->currentData().toString();
    data.model = modelCombo->currentText().trimmed();
    data.manufacturerId = manufacturerCombo->currentData().toString();
    data.serialNumber = serialEdit->text().trimmed();
    data.inventoryNumber = inventoryEdit->text().trimmed();
    data.height = heightSpin->value();
    data.width = widthSpin->value();
    data.depth = depthSpin->value();
    data.maxWeight = weightSpin->value();
    data.description = descriptionEdit->toPlainText();
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
ContainerEditorDialog::ContainerEditorDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Редактор контейнеров"));
    resize(940, 600);

    buildUi();
    loadLocations();
    refreshTable();
}

ContainerEditorDialog::~ContainerEditorDialog() = default;

// ---------------------------------------------------------------------------
void ContainerEditorDialog::buildUi()
{
    auto *mainLayout = new QVBoxLayout(this);

    auto *filterLayout = new QHBoxLayout();
    filterLayout->addWidget(new QLabel(QStringLiteral("Локация:"), this));
    m_locationFilter = new QComboBox(this);
    filterLayout->addWidget(m_locationFilter, 2);

    filterLayout->addWidget(new QLabel(QStringLiteral("Поиск:"), this));
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("название, модель, серийный/инв. номер"));
    m_searchEdit->setClearButtonEnabled(true);
    filterLayout->addWidget(m_searchEdit, 3);
    mainLayout->addLayout(filterLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Название"), QStringLiteral("Тип"),
                                        QStringLiteral("Локация"), QStringLiteral("Родитель"),
                                        QStringLiteral("Модель"), QStringLiteral("Серийный №"),
                                        QStringLiteral("Инв. №"), QStringLiteral("Высота (U)")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(7, QHeaderView::ResizeToContents);
    mainLayout->addWidget(m_table, 1);

    m_infoLabel = new QLabel(this);
    mainLayout->addWidget(m_infoLabel);

    auto *buttonLayout = new QHBoxLayout();
    auto *addButton = new QPushButton(QStringLiteral("➕ Добавить"), this);
    m_editButton = new QPushButton(QStringLiteral("✏ Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("➖ Удалить"), this);
    auto *refreshButton = new QPushButton(QStringLiteral("🔄 Обновить"), this);
    auto *exportButton = new QPushButton(QStringLiteral("⬇ CSV"), this);
    auto *closeButton = new QPushButton(QStringLiteral("🚪 Закрыть"), this);
    buttonLayout->addWidget(addButton);
    buttonLayout->addWidget(m_editButton);
    buttonLayout->addWidget(m_deleteButton);
    buttonLayout->addWidget(refreshButton);
    buttonLayout->addWidget(exportButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(closeButton);
    mainLayout->addLayout(buttonLayout);

    connect(addButton, &QPushButton::clicked, this, &ContainerEditorDialog::onAdd);
    connect(m_editButton, &QPushButton::clicked, this, &ContainerEditorDialog::onEdit);
    connect(m_deleteButton, &QPushButton::clicked, this, &ContainerEditorDialog::onDelete);
    connect(refreshButton, &QPushButton::clicked, this, &ContainerEditorDialog::onRefresh);
    connect(exportButton, &QPushButton::clicked, this, &ContainerEditorDialog::onExportCsv);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_locationFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ContainerEditorDialog::onFilterChanged);
    connect(m_searchEdit, &QLineEdit::textChanged,
            this, &ContainerEditorDialog::onFilterChanged);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) { onEdit(); });
    connect(m_table, &QTableWidget::currentCellChanged,
            this, &ContainerEditorDialog::onCurrentCellChanged);
}

void ContainerEditorDialog::loadLocations()
{
    m_locations.clear();
    DbQuery query = dbu::select(
        QStringLiteral("SELECT id, name, parent_id, type FROM locations"));
    while (query.next()) {
        LocInfo info;
        info.name = query.value(1).toString();
        info.parentId = query.value(2).toString();
        info.type = query.value(3).toString();
        m_locations.insert(query.value(0).toString(), info);
    }

    m_locationFilter->blockSignals(true);
    const QString previous = m_locationFilter->currentData().toString();
    m_locationFilter->clear();
    m_locationFilter->addItem(QStringLiteral("Все локации"), QString());
    for (const auto &opt : buildLocationOptions())
        m_locationFilter->addItem(opt.second, opt.first);
    const int index = m_locationFilter->findData(previous);
    m_locationFilter->setCurrentIndex(index >= 0 ? index : 0);
    m_locationFilter->blockSignals(false);
}

QString ContainerEditorDialog::locationPath(const QString &id) const
{
    QStringList parts;
    QString current = id;
    int guard = 0;
    while (!current.isEmpty() && m_locations.contains(current) && guard++ < m_locations.size() + 1) {
        const LocInfo info = m_locations.value(current);
        parts.prepend(info.name);
        current = info.parentId;
    }
    return parts.join(QStringLiteral(" / "));
}

QString ContainerEditorDialog::locationDisplayName(const QString &id) const
{
    if (id.isEmpty())
        return QStringLiteral("-");
    const QString path = locationPath(id);
    return path.isEmpty() ? id : path;
}

QSet<QString> ContainerEditorDialog::locationSubtree(const QString &id) const
{
    QSet<QString> result;
    if (id.isEmpty())
        return result;
    result.insert(id);
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto it = m_locations.constBegin(); it != m_locations.constEnd(); ++it) {
            if (result.contains(it.value().parentId) && !result.contains(it.key())) {
                result.insert(it.key());
                changed = true;
            }
        }
    }
    return result;
}

QString ContainerEditorDialog::containerTypeDisplay(const QString &type)
{
    return ::containerTypeDisplay(type);
}

QString ContainerEditorDialog::containerTypeIcon(const QString &type)
{
    return ::containerTypeIcon(type);
}

// ---------------------------------------------------------------------------
void ContainerEditorDialog::refreshTable()
{
    const QString locationId = m_locationFilter->currentData().toString();
    const QString search = m_searchEdit->text().trimmed();

    QString sql = QStringLiteral(
        "SELECT c.id, c.name, c.type, c.location_id, c.parent_container_id, "
        "c.model, c.serial_number, c.inventory_number, c.height, "
        "l.name, pc.name "
        "FROM containers c "
        "LEFT JOIN locations l ON l.id = c.location_id "
        "LEFT JOIN containers pc ON pc.id = c.parent_container_id "
        "WHERE 1 = 1");
    QVariantList bindings;

    if (!locationId.isEmpty()) {
        const QSet<QString> subtree = locationSubtree(locationId);
        QStringList placeholders;
        for (const QString &id : subtree) {
            placeholders << QStringLiteral("?");
            bindings << id;
        }
        sql += QStringLiteral(" AND c.location_id IN (%1)").arg(placeholders.join(QStringLiteral(", ")));
    }
    if (!search.isEmpty()) {
        sql += QStringLiteral(" AND (c.name LIKE ? OR c.model LIKE ? "
                              "OR c.serial_number LIKE ? OR c.inventory_number LIKE ?)");
        const QString like = QStringLiteral("%") + search + QStringLiteral("%");
        bindings << like << like << like << like;
    }
    sql += QStringLiteral(" ORDER BY l.name, c.name");

    DbQuery query = dbu::select(sql, bindings);

    m_table->setRowCount(0);
    m_rowIds.clear();
    while (query.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        const QString id = query.value(0).toString();
        m_rowIds.append(id);

        const QString type = query.value(2).toString();
        const int height = containerHeightU(query.value(8).toInt());

        auto makeItem = [](const QString &text) {
            auto *item = new QTableWidgetItem(text);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            return item;
        };

        m_table->setItem(row, 0, makeItem(query.value(1).toString()));
        m_table->setItem(row, 1, makeItem(
            QStringLiteral("%1 %2").arg(containerTypeIcon(type), containerTypeDisplay(type))));
        m_table->setItem(row, 2, makeItem(locationDisplayName(query.value(3).toString())));
        m_table->setItem(row, 3, makeItem(query.value(10).toString().isEmpty()
                                              ? QStringLiteral("-")
                                              : query.value(10).toString()));
        m_table->setItem(row, 4, makeItem(query.value(5).toString()));
        m_table->setItem(row, 5, makeItem(query.value(6).toString()));
        m_table->setItem(row, 6, makeItem(query.value(7).toString()));
        m_table->setItem(row, 7, makeItem(height > 0 ? QString::number(height) : QStringLiteral("-")));
    }

    updateInfoLabel();
}

QString ContainerEditorDialog::currentContainerId() const
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_rowIds.size())
        return QString();
    return m_rowIds.at(row);
}

int ContainerEditorDialog::equipmentCount(const QString &containerId) const
{
    if (containerId.isEmpty())
        return 0;
    return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM equipment WHERE container_id = ?"),
                       {containerId}).toInt();
}

int ContainerEditorDialog::childContainerCount(const QString &containerId) const
{
    if (containerId.isEmpty())
        return 0;
    return dbu::scalar(
        QStringLiteral("SELECT COUNT(*) FROM containers WHERE parent_container_id = ?"),
        {containerId}).toInt();
}

void ContainerEditorDialog::updateInfoLabel()
{
    const QString id = currentContainerId();
    if (id.isEmpty()) {
        m_infoLabel->setText(QStringLiteral("Выберите контейнер для просмотра информации."));
        m_editButton->setEnabled(false);
        m_deleteButton->setEnabled(false);
        return;
    }
    m_editButton->setEnabled(true);
    m_deleteButton->setEnabled(true);
    m_infoLabel->setText(
        QStringLiteral("Техника в контейнере: %1  |  дочерних контейнеров: %2")
            .arg(equipmentCount(id))
            .arg(childContainerCount(id)));
}

void ContainerEditorDialog::onCurrentCellChanged(int, int, int, int)
{
    updateInfoLabel();
}

void ContainerEditorDialog::onFilterChanged()
{
    refreshTable();
}

void ContainerEditorDialog::onRefresh()
{
    loadLocations();
    refreshTable();
}

// ---------------------------------------------------------------------------
void ContainerEditorDialog::onAdd()
{
    ContainerFormData data;
    const QString locationId = m_locationFilter->currentData().toString();
    if (!locationId.isEmpty())
        data.locationId = locationId;
    data.type = QStringLiteral("server_rack");

    if (!runContainerForm(this, data, QString(), QStringLiteral("Новый контейнер")))
        return;

    const QString id = dbu::uuid();
    const bool ok = dbu::execute(
        QStringLiteral("INSERT INTO containers (id, name, type, location_id, "
                       "parent_container_id, model, manufacturer_id, serial_number, "
                       "inventory_number, height, width, depth, max_weight, description) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {id, data.name, data.type, data.locationId,
         data.parentContainerId.isEmpty() ? QVariant() : data.parentContainerId,
         data.model.isEmpty() ? QVariant() : data.model,
         data.manufacturerId.isEmpty() ? QVariant() : data.manufacturerId,
         data.serialNumber.isEmpty() ? QVariant() : data.serialNumber,
         data.inventoryNumber.isEmpty() ? QVariant() : data.inventoryNumber,
         data.height, data.width, data.depth, data.maxWeight,
         data.description.isEmpty() ? QVariant() : data.description});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось создать контейнер."));
        return;
    }
    logAction(QStringLiteral("create"), id,
              QStringLiteral("Создан контейнер <b>%1</b>").arg(data.name));
    m_createdId = id;
    refreshTable();

    // Выделяем созданную строку.
    const int row = m_rowIds.indexOf(id);
    if (row >= 0)
        m_table->selectRow(row);
    updateInfoLabel();
}

void ContainerEditorDialog::onEdit()
{
    const QString id = currentContainerId();
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Изменение"),
                                 QStringLiteral("Выберите контейнер."));
        return;
    }

    ContainerFormData data;
    DbQuery query = dbu::select(
        QStringLiteral("SELECT name, type, location_id, parent_container_id, model, "
                       "manufacturer_id, serial_number, inventory_number, height, width, "
                       "depth, max_weight, description FROM containers WHERE id = ?"),
        {id});
    if (!query.next()) {
        dbu::showError(this, QStringLiteral("Контейнер не найден."));
        return;
    }
    data.name = query.value(0).toString();
    data.type = query.value(1).toString();
    data.locationId = query.value(2).toString();
    data.parentContainerId = query.value(3).toString();
    data.model = query.value(4).toString();
    data.manufacturerId = query.value(5).toString();
    data.serialNumber = query.value(6).toString();
    data.inventoryNumber = query.value(7).toString();
    data.height = containerHeightU(query.value(8).toInt());
    data.width = query.value(9).toInt();
    data.depth = query.value(10).toInt();
    data.maxWeight = query.value(11).toInt();
    data.description = query.value(12).toString();

    if (!runContainerForm(this, data, id, QStringLiteral("Редактирование контейнера")))
        return;

    const bool ok = dbu::execute(
        QStringLiteral("UPDATE containers SET name = ?, type = ?, location_id = ?, "
                       "parent_container_id = ?, model = ?, manufacturer_id = ?, "
                       "serial_number = ?, inventory_number = ?, height = ?, width = ?, "
                       "depth = ?, max_weight = ?, description = ?, "
                       "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
        {data.name, data.type, data.locationId,
         data.parentContainerId.isEmpty() ? QVariant() : data.parentContainerId,
         data.model.isEmpty() ? QVariant() : data.model,
         data.manufacturerId.isEmpty() ? QVariant() : data.manufacturerId,
         data.serialNumber.isEmpty() ? QVariant() : data.serialNumber,
         data.inventoryNumber.isEmpty() ? QVariant() : data.inventoryNumber,
         data.height, data.width, data.depth, data.maxWeight,
         data.description.isEmpty() ? QVariant() : data.description,
         id});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить контейнер."));
        return;
    }
    logAction(QStringLiteral("update"), id,
              QStringLiteral("Изменён контейнер <b>%1</b>").arg(data.name));
    refreshTable();
    const int row = m_rowIds.indexOf(id);
    if (row >= 0)
        m_table->selectRow(row);
    updateInfoLabel();
}

void ContainerEditorDialog::onDelete()
{
    const QString id = currentContainerId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
                             QStringLiteral("Выберите контейнер."));
        return;
    }

    const int children = childContainerCount(id);
    const int equipment = equipmentCount(id);
    if (children > 0 || equipment > 0) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
            QStringLiteral("Нельзя удалить контейнер.\n"
                           "Дочерних контейнеров: %1, техники внутри: %2.\n"
                           "Сначала переместите или удалите их.")
                .arg(children).arg(equipment));
        return;
    }

    const QString name = dbu::scalar(QStringLiteral("SELECT name FROM containers WHERE id = ?"),
                                     {id}).toString();
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить контейнер <b>%1</b>?").arg(name),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    if (!dbu::execute(QStringLiteral("DELETE FROM containers WHERE id = ?"), {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить контейнер."));
        return;
    }
    logAction(QStringLiteral("delete"), id,
              QStringLiteral("Удалён контейнер <b>%1</b>").arg(name));
    refreshTable();
    updateInfoLabel();
}

// ---------------------------------------------------------------------------
void ContainerEditorDialog::onExportCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("containers"));
    if (path.isEmpty())
        return;
    if (exportTableWidgetToCsv(m_table, path)) {
        QMessageBox::information(this, QStringLiteral("Экспорт"),
                                 QStringLiteral("Список контейнеров экспортирован в:\n%1").arg(path));
    } else {
        dbu::showError(this, QStringLiteral("Не удалось записать файл CSV."));
    }
}

void ContainerEditorDialog::logAction(const QString &action, const QString &id,
                                      const QString &details)
{
    DatabaseManager::instance().logAction(action, QStringLiteral("container"), id, details);
}
