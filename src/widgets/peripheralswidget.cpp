// Этап 4: вкладка Периферия карточки техники.
//  - Вкладки комплектующих (ComponentTableWidget) - как раньше;
//  - Отделить периферию (Re_PRN): строки виджет-таблиц становятся
//    записями-детьми с привязкой PCL (PeripheryOps::split);
//  - Объединить периферию (under_prn): дети возвращаются в родителя
//    (PeripheryOps::merge);
//  - список подключённых устройств (parent_equipment_id) с командами
//    Открыть/Отвязать/Списать.

#include "peripheralswidget.h"
#include "componenttablewidget.h"

#include "modules/periphery/peripheryops.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHash>
#include <QLabel>
#include <QMessageBox>
#include <QCheckBox>
#include <QObject>
#include <QPushButton>
#include <QSqlQuery>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

// ---------------------------------------------------------------------
// Диалог выбора типов для Отделить периферию (spec §23: ini-ключ
// RAZDEL: 0=всё, 1=мониторы, 2=принтеры, 3=ИБП, 4=клавиатура+мышь…).
// ---------------------------------------------------------------------
struct SplitOption {
    const char *title;
    QStringList types;   // component_type (equipment_components)
};

const QVector<SplitOption> kSplitOptions = {
    { "🖥️ Монитор",            { "monitor" } },
    { "🖨️ Принтер",            { "printer" } },
    { "📷 Сканер",             { "scanner" } },
    { "🔋 ИБП",                { "ups" } },
    { "⌨️ Клавиатура и мышь",  { "keyboard", "mouse" } },
    { "📦 Прочее",             { "other" } },
};

/** Диалог: чекбоксы типов + количество найденных строк. Пустой список -
 *  отмена. */
QStringList chooseSplitTypes(QWidget *parent, const QString &equipmentId)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Отделение периферии"));
    dialog.resize(420, 260);

    auto *layout = new QVBoxLayout(&dialog);

    auto *hint = new QLabel(QStringLiteral(
        "Выбранные комплектующие отделяются в отдельные записи\n"
        "с привязкой к текущему ПК. Отменить нельзя без отката -\n"
        "операция выполняется в транзакции."), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    QVector<QCheckBox *> boxes;
    for (const SplitOption &option : kSplitOptions) {
        // Количество строк выбранного типа у родителя.
        int total = 0;
        for (const QString &type : option.types) {
            const QVariant n = dbu::scalar(
                "SELECT COUNT(*) FROM equipment_components "
                "WHERE equipment_id = ? AND component_type = ?",
                { equipmentId, type });
            total += n.toInt();
        }

        auto *box = new QCheckBox(QString::fromUtf8(option.title), &dialog);
        if (total > 0) {
            box->setText(QStringLiteral("%1 - найдено: %2")
                             .arg(QString::fromUtf8(option.title))
                             .arg(total));
        } else {
            box->setText(QStringLiteral("%1 - нет данных")
                             .arg(QString::fromUtf8(option.title)));
            box->setEnabled(false);
        }
        layout->addWidget(box);
        boxes.append(box);
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("✂️ Отделить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    layout->addWidget(buttons);

    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted)
        return QStringList();

    QStringList result;
    for (int i = 0; i < boxes.size() && i < kSplitOptions.size(); ++i) {
        if (boxes.at(i)->isChecked() && boxes.at(i)->isEnabled())
            result << kSplitOptions.at(i).types;
    }
    return result;
}

/** Заголовок labela таблицы детей. */
void updateDevicesTitle(QLabel *title, const QString &equipmentId, int count)
{
    if (!title)
        return;
    if (equipmentId.isEmpty())
        title->setText(QStringLiteral("📌 Подключённые устройства"));
    else
        title->setText(QStringLiteral("📌 Подключённые устройства (%1)").arg(count));
}

} // namespace

// ---------------------------------------------------------------------
// Конструктор
// ---------------------------------------------------------------------
PeripheralsWidget::PeripheralsWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateContextLabel();
}

void PeripheralsWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(this);
    QFont contextFont = m_contextLabel->font();
    contextFont.setBold(true);
    m_contextLabel->setFont(contextFont);
    layout->addWidget(m_contextLabel);

    // --- Операции Re_PRN / under_prn (этап 4) --------------------------
    auto *actionsRow = new QHBoxLayout;
    m_btnSplit = new QPushButton(QStringLiteral("✂️ Отделить периферию…"), this);
    m_btnSplit->setToolTip(QStringLiteral(
        "Комплектующие (мониторы, принтеры, ИБП, клавиатуры…) отделяются\n"
        "в отдельные записи с привязкой к этому ПК."));
    m_btnMerge = new QPushButton(QStringLiteral("🧲 Объединить периферию"), this);
    m_btnMerge->setToolTip(QStringLiteral(
        "Подключённые устройства возвращаются в поля/комплектующие этого\n"
        "ПК (ремонты и заметки перепривязываются)."));
    actionsRow->addWidget(m_btnSplit);
    actionsRow->addWidget(m_btnMerge);
    actionsRow->addStretch();
    layout->addLayout(actionsRow);

    connect(m_btnSplit, &QPushButton::clicked, this, &PeripheralsWidget::splitPeriphery);
    connect(m_btnMerge, &QPushButton::clicked, this, &PeripheralsWidget::mergePeriphery);

    // --- Подключённые устройства (дети по parent_equipment_id) --------
    auto *devicesGroup = new QWidget(this);
    auto *devicesLayout = new QVBoxLayout(devicesGroup);
    devicesLayout->setContentsMargins(0, 4, 0, 4);

    m_devicesTitle = new QLabel(devicesGroup);
    QFont deviceFont = m_devicesTitle->font();
    deviceFont.setBold(true);
    m_devicesTitle->setFont(deviceFont);
    devicesLayout->addWidget(m_devicesTitle);

    m_devicesTable = new QTableWidget(devicesGroup);
    m_devicesTable->setColumnCount(5);
    m_devicesTable->setHorizontalHeaderLabels({
        QStringLiteral("Тип"), QStringLiteral("Имя"),
        QStringLiteral("Модель"), QStringLiteral("Серийный №"),
        QStringLiteral("Инв. №")});
    m_devicesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_devicesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_devicesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_devicesTable->setAlternatingRowColors(true);
    m_devicesTable->verticalHeader()->setVisible(false);
    m_devicesTable->horizontalHeader()->setStretchLastSection(true);
    devicesLayout->addWidget(m_devicesTable, 1);

    auto *deviceButtons = new QHBoxLayout;
    m_btnOpen   = new QPushButton(QStringLiteral("📂 Открыть"), devicesGroup);
    m_btnOpen->setToolTip(QStringLiteral("Открыть карточку устройства"));
    m_btnDetach = new QPushButton(QStringLiteral("⏏ Отвязать"), devicesGroup);
    m_btnDetach->setToolTip(QStringLiteral(
        "Снять привязку к ПК: UPDATE equipment SET parent_equipment_id = NULL"));
    m_btnDelete = new QPushButton(QStringLiteral("🗑 Списать"), devicesGroup);
    m_btnDelete->setToolTip(QStringLiteral(
        "Пометить устройство как списанное (как <b>➖ Удалить</b> в меню дерева)"));
    deviceButtons->addWidget(m_btnOpen);
    deviceButtons->addWidget(m_btnDetach);
    deviceButtons->addWidget(m_btnDelete);
    deviceButtons->addStretch();
    devicesLayout->addLayout(deviceButtons);
    layout->addWidget(devicesGroup, 1);

    connect(m_btnOpen, &QPushButton::clicked, this, &PeripheralsWidget::openChild);
    connect(m_btnDetach, &QPushButton::clicked, this, &PeripheralsWidget::detachChild);
    connect(m_btnDelete, &QPushButton::clicked, this, &PeripheralsWidget::deleteChild);
    connect(m_devicesTable, &QTableWidget::itemSelectionChanged,
            this, &PeripheralsWidget::updateActionButtons);
    connect(m_devicesTable, &QTableWidget::cellDoubleClicked,
            this, [this](int, int) { openChild(); });

    // --- Вкладки комплектующих (не дублируем: этапы 1–3б) -------------
    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs, 2);

    const struct {
        const char *code;
        const char *title;
    } tabDefinitions[] = {
        { "monitor", "Мониторы" },
        { "keyboard", "Клавиатуры" },
        { "mouse", "Мыши" },
        { "printer", "Принтеры" },
        { "scanner", "Сканеры" },
        { "ups", "ИБП" },
        { "other", "Прочее" }
    };

    for (const auto &definition : tabDefinitions) {
        const QString title = QString::fromUtf8(definition.title);
        auto *table = new ComponentTableWidget(QStringList{ QString::fromUtf8(definition.code) },
                                               title, m_tabs);
        m_tabs->addTab(table, title);
        m_tables.append(table);
    }

    updateDevicesTitle(m_devicesTitle, m_equipmentId, 0);
    updateActionButtons();
}

void PeripheralsWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    for (ComponentTableWidget *table : m_tables)
        table->setEquipmentId(id);
    updateContextLabel();
}

void PeripheralsWidget::updateContextLabel()
{
    if (!m_contextLabel)
        return;

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Периферия: оборудование не выбрано"));
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    const QString equipmentName = name.isValid() ? name.toString()
                                                 : m_equipmentId;
    m_contextLabel->setText(QStringLiteral("Периферия: %1").arg(equipmentName));
}

void PeripheralsWidget::loadData()
{
    updateContextLabel();
    loadChildrenList();
    for (ComponentTableWidget *table : m_tables)
        table->reload();
}

void PeripheralsWidget::saveData()
{
    for (ComponentTableWidget *table : m_tables)
        table->saveData();
}

// ---------------------------------------------------------------------
// Список подключённых устройств (дети parent_equipment_id = текущего)
// ---------------------------------------------------------------------
void PeripheralsWidget::loadChildrenList()
{
    if (!m_devicesTable)
        return;
    m_devicesTable->setRowCount(0);

    if (!m_equipmentId.isEmpty()) {
        // Тип: имя из канонического справочника equipment_types; если
        // тип_id не задан (старые записи) - человекочитаемое название
        // legacy-тега (KEYB -> Клавиатура), затем категория.
        // Имя (alias -> NET_NAME), модель/серийник/инв.№ записи-ребёнка.
        DbQuery q = dbu::select(
            "SELECT e.id, "
            "  COALESCE(et.name, ''), "
            "  COALESCE(NULLIF(e.legacy_type_tag, ''), COALESCE(e.category, '')), "
            "  COALESCE(NULLIF(e.category, ''), ''), "
            "  COALESCE(NULLIF(e.alias, ''), NULLIF(e.network_name, ''), ''), "
            "  COALESCE(e.model, ''), COALESCE(e.serial_number, ''), "
            "  COALESCE(e.inventory_number, '') "
            "FROM equipment e "
            "LEFT JOIN equipment_types et ON et.id = e.type_id "
            "WHERE e.parent_equipment_id = ? AND "
            "COALESCE(e.is_written_off, 0) = 0 "
            "ORDER BY e.legacy_type_tag, COALESCE(e.alias, e.model) COLLATE NOCASE",
            { m_equipmentId });

        int row = 0;
        while (q.next()) {
            m_devicesTable->insertRow(row);

            // Название типа: справочник -> перевод legacy-тега -> категория.
            QString typeTitle = q.value(1).toString();
            if (typeTitle.isEmpty()) {
                const QString tag = q.value(2).toString();
                typeTitle = PeripheryOps::titleForLegacyTag(tag);
                if (typeTitle.isEmpty())
                    typeTitle = q.value(3).toString();
            }

            const QStringList cells = {
                typeTitle, q.value(4).toString(),
                q.value(5).toString(), q.value(6).toString(),
                q.value(7).toString() };
            for (int col = 0; col < m_devicesTable->columnCount(); ++col) {
                auto *item = new QTableWidgetItem(cells.value(col));
                if (col == 0)
                    item->setData(Qt::UserRole, q.value(0).toString());  // id
                m_devicesTable->setItem(row, col, item);
            }
            ++row;
        }
        m_devicesTable->resizeColumnsToContents();
        for (int col = 0; col < m_devicesTable->columnCount(); ++col) {
            if (m_devicesTable->columnWidth(col) > 220)
                m_devicesTable->setColumnWidth(col, 220);
        }
    }

    updateDevicesTitle(m_devicesTitle, m_equipmentId, m_devicesTable->rowCount());
    updateActionButtons();
}

QString PeripheralsWidget::selectedChildId() const
{
    if (!m_devicesTable)
        return QString();
    const QList<QTableWidgetItem *> items = m_devicesTable->selectedItems();
    if (items.isEmpty())
        return QString();
    const QTableWidgetItem *cell = m_devicesTable->item(items.first()->row(), 0);
    return cell ? cell->data(Qt::UserRole).toString() : QString();
}

void PeripheralsWidget::updateActionButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedChildId().isEmpty();
    const bool hasChildren = childrenCount() > 0;

    if (m_btnSplit)  m_btnSplit->setEnabled(hasEquipment);
    if (m_btnMerge)  m_btnMerge->setEnabled(hasEquipment && hasChildren);
    if (m_btnOpen)   m_btnOpen->setEnabled(hasSelection);
    if (m_btnDetach) m_btnDetach->setEnabled(hasSelection);
    if (m_btnDelete) m_btnDelete->setEnabled(hasSelection);
}

// Количество подключённых устройств в таблице (impl. - заголовок держит
// только forward-declaration QTableWidget).
int PeripheralsWidget::childrenCount() const
{
    return m_devicesTable ? m_devicesTable->rowCount() : 0;
}

// ---------------------------------------------------------------------
//  Отделить периферию
// ---------------------------------------------------------------------
void PeripheralsWidget::splitPeriphery()
{
    if (m_equipmentId.isEmpty())
        return;
    // Разделение создаёт записи -> требуется право equipment_add.
    if (!hasPermission(QStringLiteral("equipment_add")))
        return;

    const QStringList types = chooseSplitTypes(this, m_equipmentId);
    if (types.isEmpty())
        return;

    int total = 0;
    for (const QString &type : types) {
        total += dbu::scalar(
            "SELECT COUNT(*) FROM equipment_components "
            "WHERE equipment_id = ? AND component_type = ?",
            { m_equipmentId, type }).toInt();
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Отделение периферии"),
        QStringLiteral("Будет создано записей: %1.\n"
                       "Отделить выбранные комплектующие в отдельные записи\n"
                       "с привязкой к этому ПК (PCL)?").arg(total),
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const PeripheryOps::SplitResult result =
        PeripheryOps::split(m_equipmentId, types, this);

    if (!result.ok) {
        dbu::showError(this, QStringLiteral("Не удалось отделить периферию:\n%1")
                             .arg(result.errors.join(QLatin1Char('\n'))));
        loadData();
        return;
    }

    QMessageBox::information(this, QStringLiteral("Отделение периферии"),
                             result.report());
    loadData();                 // компоненты родителя + список детей
    emit structureChanged();    // PCL-иерархия изменилась -> дерево перечитать
}

// ---------------------------------------------------------------------
// Объединить периферию
// ---------------------------------------------------------------------
void PeripheralsWidget::mergePeriphery()
{
    if (m_equipmentId.isEmpty())
        return;
    // Объединение удаляет записи-дети -> требуется equipment_delete.
    if (!hasPermission(QStringLiteral("equipment_delete")))
        return;

    const int count = childrenCount();
    if (count == 0) {
        QMessageBox::information(this, QStringLiteral("Объединение периферии"),
                                 QStringLiteral("Подключённой периферии нет."));
        return;
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Объединение периферии"),
        QStringLiteral("Будет обработано устройств: %1.\n"
                       "Вернуть подключённую периферию в комплектующие этого ПК?\n\n"
                       "Ремонты и заметки устройств перепривязываются на ПК,\n"
                       "записи устройств удаляются.").arg(count),
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const PeripheryOps::MergeResult result = PeripheryOps::merge(m_equipmentId, this);

    if (!result.ok) {
        dbu::showError(this, QStringLiteral("Не удалось объединить периферию:\n%1")
                             .arg(result.errors.join(QLatin1Char('\n'))));
        loadData();
        return;
    }

    QMessageBox::information(this, QStringLiteral("Объединение периферии"),
                             result.report());
    loadData();
    emit structureChanged();
}

// ---------------------------------------------------------------------
// по выбранному устройству-ребёнку
// ---------------------------------------------------------------------
void PeripheralsWidget::openChild()
{
    const QString childId = selectedChildId();
    if (!childId.isEmpty())
        emit requestOpenEquipment(childId);
}

void PeripheralsWidget::detachChild()
{
    const QString childId = selectedChildId();
    if (childId.isEmpty())
        return;
    if (!hasPermission(QStringLiteral("equipment_edit")))
        return;

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Отвязка устройства"),
        QStringLiteral("Отвязать устройство от этого ПК?\n"
                       "Запись сохранится, привязка будет снята."),
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute(
            "UPDATE equipment SET parent_equipment_id = NULL, "
            "updated_at = CURRENT_TIMESTAMP WHERE id = ?", { childId })) {
        dbu::showError(this, QStringLiteral("Не удалось отвязать устройство."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("edit"), QStringLiteral("equipment"), childId,
        QStringLiteral("Отвязано от ПК с вкладки <b>Периферия</b>"));

    loadData();
    emit structureChanged();
}

void PeripheralsWidget::deleteChild()
{
    const QString childId = selectedChildId();
    if (childId.isEmpty())
        return;
    if (!hasPermission(QStringLiteral("equipment_delete")))
        return;

    // Проектная семантика удаления - пометка списания (спека §24,
    // кнопка Удалить дерева: UPDATE equipment SET is_written_off = 1).
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Списание"),
        QStringLiteral("Пометить устройство как списанное?\n"
                       "Оно будет отображаться зачёркнутым в списке."),
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute(
            "UPDATE equipment SET is_written_off = 1, "
            "updated_at = CURRENT_TIMESTAMP WHERE id = ?", { childId })) {
        dbu::showError(this, QStringLiteral("Не удалось пометить устройство."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("edit"), QStringLiteral("equipment"), childId,
        QStringLiteral("Списано (вкладка <b>Периферия</b>)"));

    loadData();
    emit structureChanged();
}

// ---------------------------------------------------------------------
// Права доступа (проверка как в MainWindow::requirePermission)
// ---------------------------------------------------------------------
bool PeripheralsWidget::hasPermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 key, QStringLiteral("Отказано в доступе: %1 (PeripheralsWidget)").arg(key));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                         QStringLiteral(
                             "Недостаточно прав для выполнения этого действия.\n\n"
                             "Обратитесь к администратору."));
    return false;
}
