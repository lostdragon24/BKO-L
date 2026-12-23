#include "locationeditor.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "csv_exporter.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QSqlQuery>
#include <QStandardItem>
#include <QTreeView>
#include <QVBoxLayout>

#include <functional>
#include "database/dbquery.h"

namespace {

const char *kFireClasses[] = {
    "Не задан", "Категория А", "Категория Б",
    "Категория В", "Категория Г", "Категория Д"
};

} // namespace

LocationEditor::LocationEditor(QWidget *parent)
    : QDialog(parent)
    , m_treeModel(new QStandardItemModel(this))
{
    setWindowTitle(QStringLiteral("Редактор структуры (локации)"));
    resize(940, 620);

    buildUi();
    loadResponsiblePersons();
    loadLocations();

    clearForm();
}

LocationEditor::~LocationEditor() = default;

// ---------------------------------------------------------------------------
// Построение интерфейса
// ---------------------------------------------------------------------------
void LocationEditor::buildUi()
{
    auto *mainLayout = new QVBoxLayout(this);
    auto *splitter = new QSplitter(Qt::Horizontal, this);

    // --- Левая часть: дерево ---
    auto *left = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);

    leftLayout->addWidget(new QLabel(QStringLiteral("🏢 Структура"), left));

    m_tree = new QTreeView(left);
    m_tree->setModel(m_treeModel);
    m_tree->setHeaderHidden(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    leftLayout->addWidget(m_tree, 1);

    m_showArchivedCheck = new QCheckBox(QStringLiteral("Показывать архивные"), left);
    leftLayout->addWidget(m_showArchivedCheck);

    m_countsLabel = new QLabel(left);
    m_countsLabel->setWordWrap(true);
    leftLayout->addWidget(m_countsLabel);

    // Тулбар
    auto *toolBar = new QHBoxLayout();
    auto *addButton = new QPushButton(QStringLiteral("➕ Добавить"), left);
    auto *addMenu = new QMenu(addButton);
    addMenu->addAction(QStringLiteral("🌍 Территория"), this, &LocationEditor::onAddTerritory);
    addMenu->addAction(QStringLiteral("🏢 Здание"), this, &LocationEditor::onAddBuilding);
    addMenu->addAction(QStringLiteral("🪜 Этаж"), this, &LocationEditor::onAddFloor);
    addMenu->addAction(QStringLiteral("🚪 Кабинет"), this, &LocationEditor::onAddRoom);
    addMenu->addAction(QStringLiteral("👥 Отдел"), this, &LocationEditor::onAddDepartment);
    addMenu->addAction(QStringLiteral("📦 Склад"), this, &LocationEditor::onAddWarehouse);
    addButton->setMenu(addMenu);
    toolBar->addWidget(addButton);

    m_editButton = new QPushButton(QStringLiteral("✏ Изменить"), left);
    m_deleteButton = new QPushButton(QStringLiteral("➖ Удалить"), left);
    m_archiveButton = new QPushButton(QStringLiteral("🗄 Архивировать"), left);
    m_moveButton = new QPushButton(QStringLiteral("↔ Переместить"), left);
    auto *refreshButton = new QPushButton(QStringLiteral("🔄 Обновить"), left);
    auto *exportButton = new QPushButton(QStringLiteral("⬇ CSV"), left);
    toolBar->addWidget(m_editButton);
    toolBar->addWidget(m_deleteButton);
    toolBar->addWidget(m_archiveButton);
    toolBar->addWidget(m_moveButton);
    toolBar->addWidget(refreshButton);
    toolBar->addWidget(exportButton);
    leftLayout->addLayout(toolBar);

    // --- Правая часть: форма ---
    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);

    rightLayout->addWidget(new QLabel(QStringLiteral("📋 Свойства"), right));

    auto *propsGroup = new QGroupBox(QStringLiteral("Параметры"), right);
    auto *form = new QFormLayout(propsGroup);

    m_nameEdit = new QLineEdit(propsGroup);
    m_typeLabel = new QLabel(QStringLiteral("-"), propsGroup);
    m_parentCombo = new QComboBox(propsGroup);
    m_addressEdit = new QLineEdit(propsGroup);
    m_phoneEdit = new QLineEdit(propsGroup);
    m_responsibleCombo = new QComboBox(propsGroup);
    m_inventoryEdit = new QLineEdit(propsGroup);
    m_codeEdit = new QLineEdit(propsGroup);
    m_emailEdit = new QLineEdit(propsGroup);
    m_fireClassCombo = new QComboBox(propsGroup);
    for (const char *cls : kFireClasses)
        m_fireClassCombo->addItem(QString::fromUtf8(cls));
    m_sortOrderSpin = new QSpinBox(propsGroup);
    m_sortOrderSpin->setRange(0, 999999);

    form->addRow(QStringLiteral("Наименование:"), m_nameEdit);
    form->addRow(QStringLiteral("Тип:"), m_typeLabel);
    form->addRow(QStringLiteral("Родитель:"), m_parentCombo);
    form->addRow(QStringLiteral("Адрес:"), m_addressEdit);
    form->addRow(QStringLiteral("Телефон:"), m_phoneEdit);
    form->addRow(QStringLiteral("Ответственный:"), m_responsibleCombo);
    form->addRow(QStringLiteral("Инв. номер:"), m_inventoryEdit);
    form->addRow(QStringLiteral("Код:"), m_codeEdit);
    form->addRow(QStringLiteral("E-mail:"), m_emailEdit);
    form->addRow(QStringLiteral("Класс пожаропасности:"), m_fireClassCombo);
    form->addRow(QStringLiteral("Порядок:"), m_sortOrderSpin);

    rightLayout->addWidget(propsGroup);

    auto *systemsGroup = new QGroupBox(QStringLiteral("Инженерные системы"), right);
    auto *systemsLayout = new QFormLayout(systemsGroup);
    m_fireSuppressionCheck = new QCheckBox(QStringLiteral("Пожаротушение"), systemsGroup);
    m_ventilationCheck = new QCheckBox(QStringLiteral("Вентиляция"), systemsGroup);
    m_airConditioningCheck = new QCheckBox(QStringLiteral("Кондиционирование"), systemsGroup);
    m_powerProtectionCheck = new QCheckBox(QStringLiteral("Гарантированное питание"), systemsGroup);
    systemsLayout->addRow(m_fireSuppressionCheck);
    systemsLayout->addRow(m_ventilationCheck);
    systemsLayout->addRow(m_airConditioningCheck);
    systemsLayout->addRow(m_powerProtectionCheck);
    rightLayout->addWidget(systemsGroup);

    auto *notesGroup = new QGroupBox(QStringLiteral("Примечания"), right);
    auto *notesLayout = new QVBoxLayout(notesGroup);
    m_notesEdit = new QPlainTextEdit(notesGroup);
    m_notesEdit->setMinimumHeight(60);
    notesLayout->addWidget(m_notesEdit);
    rightLayout->addWidget(notesGroup, 1);

    auto *buttons = new QHBoxLayout();
    m_saveButton = new QPushButton(QStringLiteral("💾 Сохранить"), right);
    auto *closeButton = new QPushButton(QStringLiteral("🚪 Закрыть"), right);
    buttons->addStretch();
    buttons->addWidget(m_saveButton);
    buttons->addWidget(closeButton);
    rightLayout->addLayout(buttons);

    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    mainLayout->addWidget(splitter);

    // --- Сигналы ---
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex &current, const QModelIndex &previous) {
                onTreeSelectionChanged(current, previous);
            });

    connect(m_editButton, &QPushButton::clicked, this, [this]() {
        if (m_currentId.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Изменение"),
                                     QStringLiteral("Выберите объект в дереве."));
            return;
        }
        m_nameEdit->setFocus();
        m_nameEdit->selectAll();
    });
    connect(m_deleteButton, &QPushButton::clicked, this, &LocationEditor::onDelete);
    connect(m_archiveButton, &QPushButton::clicked, this, &LocationEditor::onArchiveToggle);
    connect(m_moveButton, &QPushButton::clicked, this, &LocationEditor::onMove);
    connect(refreshButton, &QPushButton::clicked, this, &LocationEditor::onRefresh);
    connect(exportButton, &QPushButton::clicked, this, &LocationEditor::onExportCsv);
    connect(m_saveButton, &QPushButton::clicked, this, &LocationEditor::onSave);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_showArchivedCheck, &QCheckBox::toggled,
            this, &LocationEditor::onShowArchivedChanged);
}

// ---------------------------------------------------------------------------
// Данные
// ---------------------------------------------------------------------------
void LocationEditor::loadResponsiblePersons()
{
    dbu::fillCombo(m_responsibleCombo,
                   QStringLiteral("SELECT id, name FROM responsible_persons ORDER BY name"),
                   {}, QStringLiteral("Не выбран"));
}

int LocationEditor::rowIndex(const QString &id) const
{
    return m_rowIndex.value(id, -1);
}

void LocationEditor::loadLocations(const QString &selectId)
{
    m_loading = true;

    // Счётчики техники и контейнеров по локациям.
    QHash<QString, int> eqCount;
    QHash<QString, int> contCount;
    DbQuery eqQuery = dbu::select(
        QStringLiteral("SELECT location_id, COUNT(*) FROM equipment "
                       "WHERE location_id IS NOT NULL GROUP BY location_id"));
    while (eqQuery.next())
        eqCount.insert(eqQuery.value(0).toString(), eqQuery.value(1).toInt());
    DbQuery contQuery = dbu::select(
        QStringLiteral("SELECT location_id, COUNT(*) FROM containers "
                       "WHERE location_id IS NOT NULL GROUP BY location_id"));
    while (contQuery.next())
        contCount.insert(contQuery.value(0).toString(), contQuery.value(1).toInt());

    m_rows.clear();
    m_rowIndex.clear();

    DbQuery query = dbu::select(
        QStringLiteral("SELECT id, parent_id, name, type, is_archived "
                       "FROM locations ORDER BY sort_order, name"));
    while (query.next()) {
        LocRow row;
        row.id = query.value(0).toString();
        row.parentId = query.value(1).toString();
        row.name = query.value(2).toString();
        row.type = query.value(3).toString();
        row.archived = query.value(4).toBool();
        row.ownEquipment = eqCount.value(row.id, 0);
        row.ownContainers = contCount.value(row.id, 0);
        m_rowIndex.insert(row.id, m_rows.size());
        m_rows.append(row);
    }

    // Пересчёт суммарного числа техники по поддереву.
    for (int i = 0; i < m_rows.size(); ++i)
        m_rows[i].subtreeEquipment = m_rows[i].ownEquipment;
    for (int i = 0; i < m_rows.size(); ++i) {
        QString parent = m_rows[i].parentId;
        int guard = 0;
        while (!parent.isEmpty() && m_rowIndex.contains(parent) && guard++ < m_rows.size()) {
            m_rows[m_rowIndex[parent]].subtreeEquipment += m_rows[i].ownEquipment;
            parent = m_rows[m_rowIndex[parent]].parentId;
        }
    }

    // Построение модели.
    m_treeModel->clear();
    m_treeModel->setHorizontalHeaderLabels(
        {QStringLiteral("Объект"), QStringLiteral("Техника")});

    // Архивные узлы скрываются целиком (вместе с потомками).
    const bool showArchived = m_showArchivedCheck->isChecked();
    QSet<QString> hidden;
    if (!showArchived) {
        for (const LocRow &row : m_rows) {
            bool isHidden = row.archived;
            QString parent = row.parentId;
            int guard = 0;
            while (!parent.isEmpty() && m_rowIndex.contains(parent) && guard++ < m_rows.size()) {
                if (m_rows[m_rowIndex[parent]].archived) {
                    isHidden = true;
                    break;
                }
                parent = m_rows[m_rowIndex[parent]].parentId;
            }
            if (isHidden)
                hidden.insert(row.id);
        }
    }

    QHash<QString, QStandardItem *> items;
    for (const LocRow &row : m_rows) {
        if (hidden.contains(row.id))
            continue;
        QStandardItem *item = new QStandardItem(
            QStringLiteral("%1 %2").arg(typeIcon(row.type), row.name));
        item->setEditable(false);
        item->setData(row.id, Qt::UserRole);
        item->setData(row.type, Qt::UserRole + 1);
        item->setData(row.archived, Qt::UserRole + 2);
        item->setData(row.ownContainers, Qt::UserRole + 3);
        item->setData(row.subtreeEquipment, Qt::UserRole + 4);
        items.insert(row.id, item);

        QStandardItem *countItem = new QStandardItem(QString::number(row.subtreeEquipment));
        if (row.ownContainers > 0)
            countItem->setToolTip(QStringLiteral("Контейнеров: %1").arg(row.ownContainers));
        items.insert(row.id + "/count", countItem);
    }

    for (const LocRow &row : m_rows) {
        QStandardItem *item = items.value(row.id);
        if (!item)
            continue;
        QStandardItem *countItem = items.value(row.id + "/count");
        QList<QStandardItem *> cells;
        cells << item;
        if (countItem)
            cells << countItem;

        if (!row.parentId.isEmpty() && items.contains(row.parentId)) {
            items.value(row.parentId)->appendRow(cells);
        } else {
            m_treeModel->appendRow(cells);
        }
    }

    m_tree->expandAll();
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

    m_loading = false;

    QString target = selectId.isEmpty() ? m_currentId : selectId;
    if (!target.isEmpty()) {
        QModelIndex index = findItem(target);
        if (index.isValid())
            m_tree->setCurrentIndex(index);
    }
}

QModelIndex LocationEditor::findItem(const QString &id) const
{
    if (id.isEmpty())
        return QModelIndex();
    const QModelIndexList matches = m_treeModel->match(
        m_treeModel->index(0, 0), Qt::UserRole, id, 1,
        Qt::MatchExactly | Qt::MatchRecursive);
    if (!matches.isEmpty())
        return matches.first();
    return QModelIndex();
}

QString LocationEditor::pathLabel(const QString &id) const
{
    QStringList parts;
    QString current = id;
    int guard = 0;
    while (!current.isEmpty() && m_rowIndex.contains(current) && guard++ < m_rows.size()) {
        const LocRow &row = m_rows[m_rowIndex[current]];
        parts.prepend(row.name);
        current = row.parentId;
        if (!m_rowIndex.contains(current))
            break;
    }
    return parts.join(QStringLiteral(" / "));
}

QSet<QString> LocationEditor::descendantsOf(const QString &id) const
{
    QSet<QString> result;
    bool changed = true;
    result.insert(id);
    while (changed) {
        changed = false;
        for (const LocRow &row : m_rows) {
            if (result.contains(row.parentId) && !result.contains(row.id)) {
                result.insert(row.id);
                changed = true;
            }
        }
    }
    result.remove(id);
    return result;
}

// ---------------------------------------------------------------------------
// Правила иерархии
// ---------------------------------------------------------------------------
QStringList LocationEditor::allowedParentTypes(const QString &type)
{
    if (type == QLatin1String("building"))
        return {QStringLiteral("territory")};
    if (type == QLatin1String("floor"))
        return {QStringLiteral("building")};
    if (type == QLatin1String("room"))
        return {QStringLiteral("floor"), QStringLiteral("building")};
    if (type == QLatin1String("department"))
        return {QStringLiteral("building")};
    if (type == QLatin1String("warehouse"))
        return {QStringLiteral("building"), QStringLiteral("territory")};
    return {};
}

bool LocationEditor::canBeRoot(const QString &type)
{
    return type == QLatin1String("territory")
        || type == QLatin1String("building")
        || type == QLatin1String("warehouse");
}

QString LocationEditor::typeDisplay(const QString &type)
{
    if (type == QLatin1String("territory"))  return QStringLiteral("Территория");
    if (type == QLatin1String("building"))   return QStringLiteral("Здание");
    if (type == QLatin1String("floor"))      return QStringLiteral("Этаж");
    if (type == QLatin1String("room"))       return QStringLiteral("Кабинет");
    if (type == QLatin1String("department")) return QStringLiteral("Отдел");
    if (type == QLatin1String("warehouse"))  return QStringLiteral("Склад");
    return type;
}

QString LocationEditor::typeIcon(const QString &type)
{
    if (type == QLatin1String("territory"))  return QStringLiteral("🌍");
    if (type == QLatin1String("building"))   return QStringLiteral("🏢");
    if (type == QLatin1String("floor"))      return QStringLiteral("🪜");
    if (type == QLatin1String("room"))       return QStringLiteral("🚪");
    if (type == QLatin1String("department")) return QStringLiteral("👥");
    if (type == QLatin1String("warehouse"))  return QStringLiteral("📦");
    return QStringLiteral("📍");
}

bool LocationEditor::validateParent(const QString &type, const QString &parentId,
                                    const QString &selfId, QString *errorOut) const
{
    if (parentId.isEmpty()) {
        if (!canBeRoot(type)) {
            if (errorOut)
                *errorOut = QStringLiteral("Для типа <b>%1</b> необходимо выбрать родителя.")
                                .arg(typeDisplay(type));
            return false;
        }
        return true;
    }

    if (parentId == selfId) {
        if (errorOut)
            *errorOut = QStringLiteral("Объект не может быть родителем сам себе.");
        return false;
    }

    if (!selfId.isEmpty() && descendantsOf(selfId).contains(parentId)) {
        if (errorOut)
            *errorOut = QStringLiteral("Нельзя переместить объект внутрь своего потомка.");
        return false;
    }

    const int idx = rowIndex(parentId);
    if (idx < 0) {
        if (errorOut)
            *errorOut = QStringLiteral("Родительский объект не найден.");
        return false;
    }

    const QString parentType = m_rows[idx].type;
    if (!allowedParentTypes(type).contains(parentType)) {
        if (errorOut)
            *errorOut = QStringLiteral("Недопустимый родитель: <b>%1</b> нельзя вложить в <b>%2</b>.")
                            .arg(typeDisplay(type), typeDisplay(parentType));
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Форма
// ---------------------------------------------------------------------------
void LocationEditor::clearForm()
{
    m_currentId.clear();
    m_loading = true;

    m_nameEdit->clear();
    m_typeLabel->setText(QStringLiteral("-"));
    m_parentCombo->clear();
    m_addressEdit->clear();
    m_phoneEdit->clear();
    m_responsibleCombo->setCurrentIndex(0);
    m_inventoryEdit->clear();
    m_codeEdit->clear();
    m_emailEdit->clear();
    m_fireClassCombo->setCurrentIndex(0);
    m_fireSuppressionCheck->setChecked(false);
    m_ventilationCheck->setChecked(false);
    m_airConditioningCheck->setChecked(false);
    m_powerProtectionCheck->setChecked(false);
    m_notesEdit->clear();
    m_sortOrderSpin->setValue(0);

    for (QWidget *w : {static_cast<QWidget *>(m_nameEdit),
                       static_cast<QWidget *>(m_parentCombo),
                       static_cast<QWidget *>(m_addressEdit),
                       static_cast<QWidget *>(m_phoneEdit),
                       static_cast<QWidget *>(m_responsibleCombo),
                       static_cast<QWidget *>(m_inventoryEdit),
                       static_cast<QWidget *>(m_codeEdit),
                       static_cast<QWidget *>(m_emailEdit),
                       static_cast<QWidget *>(m_fireClassCombo),
                       static_cast<QWidget *>(m_fireSuppressionCheck),
                       static_cast<QWidget *>(m_ventilationCheck),
                       static_cast<QWidget *>(m_airConditioningCheck),
                       static_cast<QWidget *>(m_powerProtectionCheck),
                       static_cast<QWidget *>(m_notesEdit),
                       static_cast<QWidget *>(m_sortOrderSpin)}) {
        w->setEnabled(false);
    }
    m_saveButton->setEnabled(false);
    m_archiveButton->setEnabled(false);
    m_moveButton->setEnabled(false);
    m_deleteButton->setEnabled(false);
    m_countsLabel->clear();

    m_loading = false;
}

void LocationEditor::updateForm(const QString &id)
{
    const int idx = rowIndex(id);
    if (idx < 0) {
        clearForm();
        return;
    }

    m_loading = true;
    m_currentId = id;
    const LocRow &row = m_rows[idx];

    DbQuery query = dbu::select(
        QStringLiteral("SELECT name, address, phone, responsible_id, inventory_number, "
                       "code, email, fire_hazard_class, has_fire_suppression, "
                       "has_ventilation, has_air_conditioning, has_power_protection, "
                       "notes, sort_order FROM locations WHERE id = ?"),
        {id});
    if (query.next()) {
        m_nameEdit->setText(query.value(0).toString());
        m_addressEdit->setText(query.value(1).toString());
        m_phoneEdit->setText(query.value(2).toString());

        const QString responsibleId = query.value(3).toString();
        const int respIndex = m_responsibleCombo->findData(responsibleId);
        m_responsibleCombo->setCurrentIndex(respIndex >= 0 ? respIndex : 0);

        m_inventoryEdit->setText(query.value(4).toString());
        m_codeEdit->setText(query.value(5).toString());
        m_emailEdit->setText(query.value(6).toString());

        const QString fireClass = query.value(7).toString();
        const int fireIndex = m_fireClassCombo->findText(fireClass);
        m_fireClassCombo->setCurrentIndex(fireIndex >= 0 ? fireIndex : 0);

        m_fireSuppressionCheck->setChecked(query.value(8).toBool());
        m_ventilationCheck->setChecked(query.value(9).toBool());
        m_airConditioningCheck->setChecked(query.value(10).toBool());
        m_powerProtectionCheck->setChecked(query.value(11).toBool());
        m_notesEdit->setPlainText(query.value(12).toString());
        m_sortOrderSpin->setValue(query.value(13).toInt());
    }

    m_typeLabel->setText(typeDisplay(row.type));

    // Заполняем список допустимых родителей.
    m_parentCombo->clear();
    m_parentCombo->addItem(QStringLiteral("- Нет (верхний уровень) -"), QString());
    const QSet<QString> excluded = descendantsOf(id);
    for (const LocRow &candidate : m_rows) {
        if (candidate.id == id || excluded.contains(candidate.id))
            continue;
        if (!allowedParentTypes(row.type).contains(candidate.type))
            continue;
        m_parentCombo->addItem(
            QStringLiteral("%1 %2").arg(typeIcon(candidate.type), pathLabel(candidate.id)),
            candidate.id);
    }
    const int parentIndex = m_parentCombo->findData(row.parentId);
    m_parentCombo->setCurrentIndex(parentIndex >= 0 ? parentIndex : 0);

    for (QWidget *w : {static_cast<QWidget *>(m_nameEdit),
                       static_cast<QWidget *>(m_parentCombo),
                       static_cast<QWidget *>(m_addressEdit),
                       static_cast<QWidget *>(m_phoneEdit),
                       static_cast<QWidget *>(m_responsibleCombo),
                       static_cast<QWidget *>(m_inventoryEdit),
                       static_cast<QWidget *>(m_codeEdit),
                       static_cast<QWidget *>(m_emailEdit),
                       static_cast<QWidget *>(m_fireClassCombo),
                       static_cast<QWidget *>(m_fireSuppressionCheck),
                       static_cast<QWidget *>(m_ventilationCheck),
                       static_cast<QWidget *>(m_airConditioningCheck),
                       static_cast<QWidget *>(m_powerProtectionCheck),
                       static_cast<QWidget *>(m_notesEdit),
                       static_cast<QWidget *>(m_sortOrderSpin)}) {
        w->setEnabled(true);
    }
    m_saveButton->setEnabled(true);
    m_archiveButton->setEnabled(true);
    m_moveButton->setEnabled(true);
    m_deleteButton->setEnabled(true);
    m_archiveButton->setText(row.archived ? QStringLiteral("♻ Восстановить")
                                          : QStringLiteral("🗄 Архивировать"));

    updateCountsLabel(id);

    m_loading = false;
}

void LocationEditor::updateCountsLabel(const QString &id)
{
    const int idx = rowIndex(id);
    if (idx < 0) {
        m_countsLabel->clear();
        return;
    }
    const LocRow &row = m_rows[idx];
    DbQuery eq = dbu::select(
        QStringLiteral("SELECT COUNT(*) FROM equipment WHERE location_id = ?"), {id});
    const int ownEq = eq.next() ? eq.value(0).toInt() : 0;
    DbQuery cont = dbu::select(
        QStringLiteral("SELECT COUNT(*) FROM containers WHERE location_id = ?"), {id});
    const int ownCont = cont.next() ? cont.value(0).toInt() : 0;

    m_countsLabel->setText(
        QStringLiteral("Техника здесь: %1  |  с учётом вложенных: %2\n"
                       "Контейнеры здесь: %3")
            .arg(ownEq)
            .arg(row.subtreeEquipment)
            .arg(ownCont));
}

// ---------------------------------------------------------------------------
// Слоты
// ---------------------------------------------------------------------------
void LocationEditor::onTreeSelectionChanged(const QModelIndex &current,
                                            const QModelIndex &previous)
{
    Q_UNUSED(previous);
    if (m_loading || !current.isValid())
        return;
    const QString id = current.data(Qt::UserRole).toString();
    if (!id.isEmpty())
        updateForm(id);
}

void LocationEditor::onAddTerritory()  { addLocation(QStringLiteral("territory")); }
void LocationEditor::onAddBuilding()   { addLocation(QStringLiteral("building")); }
void LocationEditor::onAddFloor()      { addLocation(QStringLiteral("floor")); }
void LocationEditor::onAddRoom()       { addLocation(QStringLiteral("room")); }
void LocationEditor::onAddDepartment() { addLocation(QStringLiteral("department")); }
void LocationEditor::onAddWarehouse()  { addLocation(QStringLiteral("warehouse")); }

void LocationEditor::addLocation(const QString &type)
{
    QString parentId;
    const QModelIndex current = m_tree->currentIndex();
    if (current.isValid()) {
        const QString candidate = current.data(Qt::UserRole).toString();
        const int idx = rowIndex(candidate);
        if (idx >= 0 && allowedParentTypes(type).contains(m_rows[idx].type))
            parentId = candidate;
    }

    QString error;
    if (!validateParent(type, parentId, QString(), &error)) {
        QMessageBox::warning(this, QStringLiteral("Добавление"), error);
        return;
    }

    const QString id = dbu::uuid();
    const QString name = QStringLiteral("Новый объект (%1)").arg(typeDisplay(type));
    if (!dbu::execute(QStringLiteral("INSERT INTO locations (id, parent_id, name, type) "
                                     "VALUES (?, ?, ?, ?)"),
                      {id, parentId.isEmpty() ? QVariant() : parentId, name, type})) {
        dbu::showError(this, QStringLiteral("Не удалось создать объект."));
        return;
    }
    logAction(QStringLiteral("create"), id,
              QStringLiteral("Создан объект <b>%1</b> (%2)").arg(name, typeDisplay(type)));

    loadLocations(id);
    m_nameEdit->setFocus();
    m_nameEdit->selectAll();
}

void LocationEditor::onSave()
{
    saveCurrent();
}

void LocationEditor::saveCurrent()
{
    if (m_currentId.isEmpty())
        return;

    const int idx = rowIndex(m_currentId);
    if (idx < 0)
        return;

    const QString name = m_nameEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Сохранение"),
                             QStringLiteral("Наименование обязательно для заполнения."));
        m_nameEdit->setFocus();
        return;
    }

    const QString type = m_rows[idx].type;
    const QString parentId = m_parentCombo->currentData().toString();
    QString error;
    if (!validateParent(type, parentId, m_currentId, &error)) {
        QMessageBox::warning(this, QStringLiteral("Сохранение"), error);
        return;
    }

    const QString responsibleId = m_responsibleCombo->currentData().toString();
    QString fireClass = m_fireClassCombo->currentText();
    if (fireClass == QStringLiteral("Не задан"))
        fireClass.clear();

    const bool ok = dbu::execute(
        QStringLiteral("UPDATE locations SET name = ?, parent_id = ?, address = ?, "
                       "phone = ?, responsible_id = ?, inventory_number = ?, code = ?, "
                       "email = ?, fire_hazard_class = ?, has_fire_suppression = ?, "
                       "has_ventilation = ?, has_air_conditioning = ?, "
                       "has_power_protection = ?, notes = ?, sort_order = ?, "
                       "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
        {name,
         parentId.isEmpty() ? QVariant() : parentId,
         m_addressEdit->text(),
         m_phoneEdit->text(),
         responsibleId.isEmpty() ? QVariant() : responsibleId,
         m_inventoryEdit->text(),
         m_codeEdit->text(),
         m_emailEdit->text(),
         fireClass.isEmpty() ? QVariant() : fireClass,
         m_fireSuppressionCheck->isChecked(),
         m_ventilationCheck->isChecked(),
         m_airConditioningCheck->isChecked(),
         m_powerProtectionCheck->isChecked(),
         m_notesEdit->toPlainText(),
         m_sortOrderSpin->value(),
         m_currentId});

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить изменения."));
        return;
    }

    logAction(QStringLiteral("update"), m_currentId,
              QStringLiteral("Изменён объект <b>%1</b>").arg(name));
    loadLocations(m_currentId);
    QMessageBox::information(this, QStringLiteral("Сохранение"),
                             QStringLiteral("Изменения сохранены."));
}

void LocationEditor::onDelete()
{
    const QModelIndex current = m_tree->currentIndex();
    if (!current.isValid() || m_currentId.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
                             QStringLiteral("Выберите объект для удаления."));
        return;
    }

    const int idx = rowIndex(m_currentId);
    if (idx < 0)
        return;
    const QString name = m_rows[idx].name;

    // Запрещаем удаление, если есть дочерние объекты.
    DbQuery childQuery = dbu::select(
        QStringLiteral("SELECT COUNT(*) FROM locations WHERE parent_id = ?"), {m_currentId});
    const int children = childQuery.next() ? childQuery.value(0).toInt() : 0;
    if (children > 0) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
            QStringLiteral("Нельзя удалить объект <b>%1</b>: у него есть вложенные объекты (%2).\n"
                           "Сначала удалите или переместите их.").arg(name).arg(children));
        return;
    }

    DbQuery eqQuery = dbu::select(
        QStringLiteral("SELECT COUNT(*) FROM equipment WHERE location_id = ?"), {m_currentId});
    const int equipment = eqQuery.next() ? eqQuery.value(0).toInt() : 0;
    DbQuery contQuery = dbu::select(
        QStringLiteral("SELECT COUNT(*) FROM containers WHERE location_id = ?"), {m_currentId});
    const int containers = contQuery.next() ? contQuery.value(0).toInt() : 0;

    if (equipment > 0 || containers > 0) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
            QStringLiteral("Нельзя удалить объект <b>%1</b>.\n"
                           "В нём находится техника: %2, контейнеров: %3.\n"
                           "Сначала переместите или удалите их.")
                .arg(name).arg(equipment).arg(containers));
        return;
    }

    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить объект <b>%1</b>?").arg(name),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    if (!dbu::execute(QStringLiteral("DELETE FROM locations WHERE id = ?"), {m_currentId})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить объект."));
        return;
    }
    logAction(QStringLiteral("delete"), m_currentId,
              QStringLiteral("Удалён объект <b>%1</b>").arg(name));

    clearForm();
    loadLocations();
}

void LocationEditor::onArchiveToggle()
{
    const int idx = rowIndex(m_currentId);
    if (idx < 0)
        return;

    const bool newState = !m_rows[idx].archived;
    if (!dbu::execute(
            QStringLiteral("UPDATE locations SET is_archived = ?, "
                           "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
            {newState, m_currentId})) {
        dbu::showError(this, QStringLiteral("Не удалось изменить состояние архива."));
        return;
    }
    logAction(newState ? QStringLiteral("archive") : QStringLiteral("restore"),
              m_currentId,
              QStringLiteral("%1 объект %2")
                  .arg(newState ? QStringLiteral("Архивирован") : QStringLiteral("Восстановлен"),
                       m_rows[idx].name));

    loadLocations(m_currentId);
    if (!m_showArchivedCheck->isChecked() && newState) {
        clearForm();
    }
}

void LocationEditor::onMove()
{
    const int idx = rowIndex(m_currentId);
    if (idx < 0) {
        QMessageBox::warning(this, QStringLiteral("Перемещение"),
                             QStringLiteral("Выберите объект для перемещения."));
        return;
    }
    const QString type = m_rows[idx].type;
    const QSet<QString> excluded = descendantsOf(m_currentId);

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Перемещение объекта"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(
        QStringLiteral("Новый родитель для <b>%1</b>:").arg(m_rows[idx].name), &dialog));
    auto *combo = new QComboBox(&dialog);
    combo->addItem(QStringLiteral("- Нет (верхний уровень) -"), QString());
    for (const LocRow &candidate : m_rows) {
        if (candidate.id == m_currentId || excluded.contains(candidate.id))
            continue;
        if (!allowedParentTypes(type).contains(candidate.type))
            continue;
        combo->addItem(QStringLiteral("%1 %2").arg(typeIcon(candidate.type),
                                                   pathLabel(candidate.id)),
                       candidate.id);
    }
    const int currentParent = combo->findData(m_rows[idx].parentId);
    combo->setCurrentIndex(currentParent >= 0 ? currentParent : 0);
    layout->addWidget(combo);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(box);

    if (dialog.exec() != QDialog::Accepted)
        return;

    moveLocation(m_currentId, combo->currentData().toString());
}

void LocationEditor::moveLocation(const QString &id, const QString &newParentId)
{
    const int idx = rowIndex(id);
    if (idx < 0)
        return;

    QString error;
    if (!validateParent(m_rows[idx].type, newParentId, id, &error)) {
        QMessageBox::warning(this, QStringLiteral("Перемещение"), error);
        return;
    }

    if (!dbu::execute(
            QStringLiteral("UPDATE locations SET parent_id = ?, "
                           "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
            {newParentId.isEmpty() ? QVariant() : newParentId, id})) {
        dbu::showError(this, QStringLiteral("Не удалось переместить объект."));
        return;
    }
    logAction(QStringLiteral("move"), id,
              QStringLiteral("Объект <b>%1</b> перемещён").arg(m_rows[idx].name));
    loadLocations(id);
}

void LocationEditor::onRefresh()
{
    loadLocations(m_currentId);
}

void LocationEditor::onShowArchivedChanged(bool checked)
{
    Q_UNUSED(checked);
    loadLocations(m_currentId);
}

// ---------------------------------------------------------------------------
// Экспорт CSV
// ---------------------------------------------------------------------------
void LocationEditor::onExportCsv()
{
    auto *model = new QStandardItemModel(this);
    model->setHorizontalHeaderLabels({QStringLiteral("Тип"), QStringLiteral("Название"),
                                      QStringLiteral("Родитель"), QStringLiteral("Адрес"),
                                      QStringLiteral("Телефон"), QStringLiteral("Инв. номер"),
                                      QStringLiteral("Код"), QStringLiteral("E-mail"),
                                      QStringLiteral("Техника (всего)"),
                                      QStringLiteral("Контейнеры"),
                                      QStringLiteral("Архив")});

    std::function<void(const QString &, const QString &)> appendRow =
        [&](const QString &id, const QString &parentName) {
            const int idx = rowIndex(id);
            if (idx < 0)
                return;
            const LocRow &row = m_rows[idx];
            DbQuery info = dbu::select(
                QStringLiteral("SELECT address, phone, inventory_number, code, email "
                               "FROM locations WHERE id = ?"), {id});
            QString address, phone, inv, code, email;
            if (info.next()) {
                address = info.value(0).toString();
                phone = info.value(1).toString();
                inv = info.value(2).toString();
                code = info.value(3).toString();
                email = info.value(4).toString();
            }
            QList<QStandardItem *> cells;
            cells << new QStandardItem(typeDisplay(row.type))
                  << new QStandardItem(row.name)
                  << new QStandardItem(parentName)
                  << new QStandardItem(address)
                  << new QStandardItem(phone)
                  << new QStandardItem(inv)
                  << new QStandardItem(code)
                  << new QStandardItem(email)
                  << new QStandardItem(QString::number(row.subtreeEquipment))
                  << new QStandardItem(QString::number(row.ownContainers))
                  << new QStandardItem(row.archived ? QStringLiteral("да") : QStringLiteral("нет"));
            model->appendRow(cells);

            for (const LocRow &child : m_rows) {
                if (child.parentId == id)
                    appendRow(child.id, row.name);
            }
        };

    for (const LocRow &row : m_rows) {
        if (row.parentId.isEmpty() || !m_rowIndex.contains(row.parentId))
            appendRow(row.id, QString());
    }

    const QString path = askCsvPath(this, QStringLiteral("locations"));
    if (path.isEmpty())
        return;

    if (exportModelToCsv(model, path)) {
        QMessageBox::information(this, QStringLiteral("Экспорт"),
                                 QStringLiteral("Структура экспортирована в:\n%1").arg(path));
    } else {
        dbu::showError(this, QStringLiteral("Не удалось записать файл CSV."));
    }
}

void LocationEditor::logAction(const QString &action, const QString &id,
                               const QString &details)
{
    DatabaseManager::instance().logAction(action, QStringLiteral("location"), id, details);
}
