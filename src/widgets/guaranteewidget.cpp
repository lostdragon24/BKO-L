#include "guaranteewidget.h"
#include "componentguaranteedialog.h"
#include "componenttypes.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

QDate emptyDate() { return QDate(1900, 1, 1); }

QDate dateFromVariant(const QVariant &value)
{
    if (!value.isValid() || value.isNull())
        return emptyDate();
    const QDate date = QDate::fromString(value.toString(), Qt::ISODate);
    return date.isValid() ? date : emptyDate();
}

QString displayDate(const QVariant &value)
{
    const QDate date = dateFromVariant(value);
    return date == emptyDate() ? QString() : date.toString(QStringLiteral("dd.MM.yyyy"));
}

class GuaranteeDialog : public QDialog
{
public:
    GuaranteeDialog(const QString &equipmentId,
                    const QString &guaranteeId = QString(),
                    QWidget *parent = nullptr)
        : QDialog(parent)
        , m_equipmentId(equipmentId)
        , m_id(guaranteeId)
    {
        setupUi();
        loadComponents();
        if (!m_id.isEmpty())
            loadData();
    }

    QString savedId() const { return m_id; }

private:
    void setupUi()
    {
        setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление гарантии")
                                      : QStringLiteral("Редактирование гарантии"));
        resize(500, 380);

        m_component = new QComboBox(this);
        m_component->setMinimumWidth(300);

        m_supplier = new QComboBox(this);
        dbu::fillCombo(m_supplier,
                       "SELECT id, name FROM suppliers ORDER BY name COLLATE NOCASE",
                       {}, QStringLiteral("Не указан"));

        m_start = new QDateEdit(QDate::currentDate(), this);
        m_start->setCalendarPopup(true);
        m_start->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_start->setDate(QDate::currentDate());

        m_end = new QDateEdit(QDate::currentDate().addYears(1), this);
        m_end->setCalendarPopup(true);
        m_end->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_end->setDate(QDate::currentDate().addYears(1));

        m_notes = new QPlainTextEdit(this);
        m_notes->setFixedHeight(80);

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("Комплектующее:"), m_component);
        form->addRow(QStringLiteral("Поставщик:"), m_supplier);
        form->addRow(QStringLiteral("Начало:"), m_start);
        form->addRow(QStringLiteral("Окончание:"), m_end);
        form->addRow(QStringLiteral("Примечания:"), m_notes);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel,
                                             this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &GuaranteeDialog::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(buttons);
    }

    void loadComponents()
    {
        m_component->clear();
        m_component->addItem(QStringLiteral("Всё оборудование"), QString());
        DbQuery q = dbu::select(
            "SELECT id, component_type, model, serial_number FROM equipment_components "
            "WHERE equipment_id = ? ORDER BY component_type, model COLLATE NOCASE",
            {m_equipmentId});
        while (q.next()) {
            QString label = QStringLiteral("%1 - %2")
                                .arg(componenttypes::title(q.value(1).toString()),
                                     q.value(2).toString());
            if (!q.value(3).toString().isEmpty())
                label += QStringLiteral(" [%1]").arg(q.value(3).toString());
            m_component->addItem(label, q.value(0));
        }
    }

    void loadData()
    {
        DbQuery q = dbu::select(
            "SELECT component_id, supplier_id, start_date, end_date, notes "
            "FROM guarantees WHERE id = ?", {m_id});
        if (!q.next())
            return;

        const int componentIndex = m_component->findData(q.value(0).toString());
        m_component->setCurrentIndex(componentIndex >= 0 ? componentIndex : 0);
        const int supplierIndex = m_supplier->findData(q.value(1).toString());
        m_supplier->setCurrentIndex(supplierIndex >= 0 ? supplierIndex : 0);

        const QDate start = dateFromVariant(q.value(2));
        if (start != emptyDate())
            m_start->setDate(start);
        const QDate end = dateFromVariant(q.value(3));
        if (end != emptyDate())
            m_end->setDate(end);
        m_notes->setPlainText(q.value(4).toString());
    }

    void save()
    {
        if (m_equipmentId.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Не выбрано оборудование."));
            return;
        }
        if (m_end->date() < m_start->date()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Дата окончания гарантии не может быть "
                                                "раньше даты начала."));
            m_end->setFocus();
            return;
        }

        const QString componentId = m_component->currentData().toString();
        const QString supplierId = m_supplier->currentData().toString();
        const QVariant componentVar = componentId.isEmpty() ? QVariant()
                                                            : QVariant(componentId);
        const QVariant supplierVar = supplierId.isEmpty() ? QVariant() : QVariant(supplierId);
        const QVariantList values = {
            m_equipmentId, componentVar, supplierVar,
            m_start->date().toString(Qt::ISODate),
            m_end->date().toString(Qt::ISODate),
            m_notes->toPlainText().trimmed()
        };

        bool ok = false;
        if (m_id.isEmpty()) {
            m_id = dbu::uuid();
            ok = dbu::execute(
                "INSERT INTO guarantees (id, equipment_id, component_id, supplier_id, "
                "start_date, end_date, notes, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
                QVariantList{ m_id } + values);
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("guarantee"), m_id,
                    QStringLiteral("Добавлена гарантия"));
            }
        } else {
            ok = dbu::execute(
                "UPDATE guarantees SET equipment_id = ?, component_id = ?, supplier_id = ?, "
                "start_date = ?, end_date = ?, notes = ? WHERE id = ?",
                values + QVariantList{ m_id });
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("update"), QStringLiteral("guarantee"), m_id,
                    QStringLiteral("Изменена гарантия"));
            }
        }

        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить гарантию."));
            return;
        }
        accept();
    }

    QString m_equipmentId;
    QString m_id;

    QComboBox      *m_component = nullptr;
    QComboBox      *m_supplier = nullptr;
    QDateEdit      *m_start = nullptr;
    QDateEdit      *m_end = nullptr;
    QPlainTextEdit *m_notes = nullptr;
};

} // namespace

GuaranteeWidget::GuaranteeWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void GuaranteeWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("Гарантии"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    m_addButton = new QPushButton(QStringLiteral("Добавить"), this);
    m_editButton = new QPushButton(QStringLiteral("Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("Удалить"), this);
    // Специфика §26: гарантии по отдельным комплектующим (frmGarCPL).
    m_componentsButton = new QPushButton(
        QStringLiteral("\U0001F6E1 Гарантия по компонентам..."), this);
    m_componentsButton->setToolTip(
        QStringLiteral("Даты и поставщик по каждому комплектующему"));

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_contextLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_componentsButton);
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_editButton);
    headerLayout->addWidget(m_deleteButton);
    layout->addLayout(headerLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Комплектующее"), QStringLiteral("Поставщик"),
        QStringLiteral("Начало"), QStringLiteral("Окончание"),
        QStringLiteral("Осталось дней"), QStringLiteral("Примечания")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 8px;"));
    layout->addWidget(m_emptyLabel);

    connect(m_addButton, &QPushButton::clicked, this, &GuaranteeWidget::addGuarantee);
    connect(m_editButton, &QPushButton::clicked, this, &GuaranteeWidget::editGuarantee);
    connect(m_deleteButton, &QPushButton::clicked, this, &GuaranteeWidget::removeGuarantee);
    connect(m_componentsButton, &QPushButton::clicked,
            this, &GuaranteeWidget::openComponentGuarantees);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &GuaranteeWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editGuarantee(); });
}

void GuaranteeWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString GuaranteeWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void GuaranteeWidget::updateButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedId().isEmpty();
    m_addButton->setEnabled(hasEquipment);
    m_editButton->setEnabled(hasEquipment && hasSelection);
    m_deleteButton->setEnabled(hasEquipment && hasSelection);
    // Кнопка ребенок-диалога: доступна, только если выбрана техника;
    // право equipment_edit проверяется при открытии.
    m_componentsButton->setEnabled(hasEquipment);
}

// ---------------------------------------------------------------------
// Права доступа (проверка как в MainWindow::requirePermission)
// ---------------------------------------------------------------------
bool GuaranteeWidget::hasPermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 key, QStringLiteral("Отказано в доступе: %1 (GuaranteeWidget)").arg(key));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                         QStringLiteral(
                             "Недостаточно прав для выполнения этого действия.\n\n"
                             "Обратитесь к администратору."));
    return false;
}

void GuaranteeWidget::openComponentGuarantees()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!hasPermission(QStringLiteral("equipment_edit")))
        return;

    ComponentGuaranteeDialog dialog(m_equipmentId, this);
    dialog.exec();
    // Компонентные гарантии показываются и в основном списке - перечитать.
    loadData();
}

void GuaranteeWidget::loadData()
{
    m_table->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Гарантии: оборудование не выбрано"));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        updateButtons();
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("Гарантии: %1").arg(name.isValid() ? name.toString() : m_equipmentId));

    DbQuery q = dbu::select(
        "SELECT g.id, g.component_id, c.component_type, c.model, COALESCE(s.name, ''), "
        "g.start_date, g.end_date, g.notes "
        "FROM guarantees g "
        "LEFT JOIN equipment_components c ON c.id = g.component_id "
        "LEFT JOIN suppliers s ON s.id = g.supplier_id "
        "WHERE g.equipment_id = ? ORDER BY g.end_date", {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        QString componentLabel;
        if (q.value(1).toString().isEmpty()) {
            componentLabel = QStringLiteral("Всё оборудование");
        } else if (q.value(2).toString().isEmpty()) {
            componentLabel = QStringLiteral("Компонент удалён");
        } else {
            componentLabel = QStringLiteral("%1 - %2")
                                 .arg(componenttypes::title(q.value(2).toString()),
                                      q.value(3).toString());
        }

        auto *componentItem = new QTableWidgetItem(componentLabel);
        componentItem->setData(Qt::UserRole, q.value(0).toString());
        m_table->setItem(row, 0, componentItem);
        m_table->setItem(row, 1, new QTableWidgetItem(q.value(4).toString()));
        m_table->setItem(row, 2, new QTableWidgetItem(displayDate(q.value(5))));
        m_table->setItem(row, 3, new QTableWidgetItem(displayDate(q.value(6))));

        auto *daysItem = new QTableWidgetItem;
        daysItem->setTextAlignment(Qt::AlignCenter);
        const QDate end = dateFromVariant(q.value(6));
        if (end != emptyDate()) {
            const int days = QDate::currentDate().daysTo(end);
            daysItem->setText(QString::number(days));
            if (days < 0) {
                daysItem->setForeground(QColor(QStringLiteral("#c62828")));
                daysItem->setToolTip(QStringLiteral("Гарантия истекла"));
            } else if (days <= 30) {
                daysItem->setForeground(QColor(QStringLiteral("#b35c00")));
                daysItem->setToolTip(QStringLiteral("Гарантия скоро истекает"));
            }
        } else {
            daysItem->setText(QStringLiteral("-"));
        }
        m_table->setItem(row, 4, daysItem);

        m_table->setItem(row, 5, new QTableWidgetItem(q.value(7).toString()));
    }

    m_emptyLabel->setText(QStringLiteral("Гарантии не добавлены."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
}

void GuaranteeWidget::addGuarantee()
{
    if (m_equipmentId.isEmpty())
        return;
    GuaranteeDialog dialog(m_equipmentId, QString(), this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void GuaranteeWidget::editGuarantee()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    GuaranteeDialog dialog(m_equipmentId, id, this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void GuaranteeWidget::removeGuarantee()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление гарантии"),
        QStringLiteral("Удалить выбранную гарантию?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM guarantees WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить гарантию."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("guarantee"), id,
        QStringLiteral("Удалена гарантия"));
    loadData();
}

void GuaranteeWidget::saveData()
{
    // Изменения сохраняются в диалогах.
}
