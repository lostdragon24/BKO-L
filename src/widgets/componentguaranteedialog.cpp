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
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

// ---------------------------------------------------------------------
// Редактор гарантии одного комплектующего (даты + поставщик,
// как в frmGarCPL - минимализм согласно спецификации).
// ---------------------------------------------------------------------
class ComponentGuaranteeEditor : public QDialog
{
public:
    // guaranteeId пуст - создание записи для выбранного компонента.
    ComponentGuaranteeEditor(const QString &equipmentId,
                             const QString &componentId,
                             const QString &componentLabel,
                             const QString &guaranteeId,
                             QWidget *parent = nullptr)
        : QDialog(parent)
        , m_equipmentId(equipmentId)
        , m_componentId(componentId)
        , m_id(guaranteeId)
    {
        setWindowTitle(m_id.isEmpty()
                           ? QStringLiteral("Гарантия: %1 (новая запись)")
                                 .arg(componentLabel)
                           : QStringLiteral("Гарантия: %1").arg(componentLabel));
        resize(460, 340);

        m_start = new QDateEdit(QDate::currentDate(), this);
        m_start->setCalendarPopup(true);
        m_start->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_start->setDate(QDate::currentDate());

        m_end = new QDateEdit(QDate::currentDate().addYears(1), this);
        m_end->setCalendarPopup(true);
        m_end->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_end->setDate(QDate::currentDate().addYears(1));

        m_supplier = new QComboBox(this);
        m_supplier->setMinimumWidth(240);
        dbu::fillCombo(m_supplier,
                       "SELECT id, name FROM suppliers ORDER BY name COLLATE NOCASE",
                       {}, QStringLiteral("Не указан"));

        m_notes = new QPlainTextEdit(this);
        m_notes->setFixedHeight(70);

        if (!m_id.isEmpty())
            loadData();

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("Комплектующее:"),
                     new QLabel(m_id.isEmpty()
                                    ? componentLabel + QStringLiteral("  (создаётся запись)")
                                    : componentLabel,
                                this));
        form->addRow(QStringLiteral("Начало гарантии:"), m_start);
        form->addRow(QStringLiteral("Окончание гарантии:"), m_end);
        form->addRow(QStringLiteral("Поставщик:"), m_supplier);
        form->addRow(QStringLiteral("Примечания:"), m_notes);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel,
                                             this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this,
                &ComponentGuaranteeEditor::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(buttons);
    }

    QString savedGuaranteeId() const { return m_id; }

private:
    void loadData()
    {
        DbQuery q = dbu::select(
            "SELECT supplier_id, start_date, end_date, notes FROM guarantees "
            "WHERE id = ?", {m_id});
        if (!q.next())
            return;
        const int idx = m_supplier->findData(q.value(0).toString());
        m_supplier->setCurrentIndex(idx >= 0 ? idx : 0);
        const QDate start = QDate::fromString(q.value(1).toString(), Qt::ISODate);
        if (start.isValid())
            m_start->setDate(start);
        const QDate end = QDate::fromString(q.value(2).toString(), Qt::ISODate);
        if (end.isValid())
            m_end->setDate(end);
        m_notes->setPlainText(q.value(3).toString());
    }

    void save()
    {
        if (m_end->date() < m_start->date()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Дата окончания гарантии не может "
                                                "быть раньше даты начала."));
            m_end->setFocus();
            return;
        }

        const QString supplierId = m_supplier->currentData().toString();
        const QVariant supplierVar = supplierId.isEmpty() ? QVariant()
                                                          : QVariant(supplierId);

        bool ok = false;
        if (m_id.isEmpty()) {
            m_id = dbu::uuid();
            ok = dbu::execute(
                "INSERT INTO guarantees (id, equipment_id, component_id, supplier_id, "
                "start_date, end_date, notes, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
                {m_id, m_equipmentId, m_componentId, supplierVar,
                 m_start->date().toString(Qt::ISODate),
                 m_end->date().toString(Qt::ISODate),
                 m_notes->toPlainText().trimmed()});
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("guarantee"), m_id,
                    QStringLiteral("Добавлена гарантия комплектующего"));
            }
        } else {
            ok = dbu::execute(
                "UPDATE guarantees SET supplier_id = ?, start_date = ?, end_date = ?, "
                "notes = ? WHERE id = ?",
                {supplierVar, m_start->date().toString(Qt::ISODate),
                 m_end->date().toString(Qt::ISODate),
                 m_notes->toPlainText().trimmed(), m_id});
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("update"), QStringLiteral("guarantee"), m_id,
                    QStringLiteral("Изменена гарантия комплектующего"));
            }
        }

        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить гарантию."));
            return;
        }
        accept();
    }

    QString m_equipmentId;
    QString m_componentId;
    QString m_id;

    QDateEdit      *m_start = nullptr;
    QDateEdit      *m_end = nullptr;
    QComboBox      *m_supplier = nullptr;
    QPlainTextEdit *m_notes = nullptr;
};

} // namespace

// =====================================================================

ComponentGuaranteeDialog::ComponentGuaranteeDialog(const QString &equipmentId,
                                                   QWidget *parent)
    : QDialog(parent)
    , m_equipmentId(equipmentId)
{
    setupUi();
    loadData();
}

void ComponentGuaranteeDialog::setupUi()
{
    setWindowTitle(QStringLiteral("\U0001F6E1 Гарантия компонентов"));
    resize(760, 520);

    auto *layout = new QVBoxLayout(this);

    m_contextLabel = new QLabel(this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);
    layout->addWidget(m_contextLabel);

    m_table = new QTableWidget(this);
    // Колонки - даты + поставщик из frmGarCPL + состояние/примечания.
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Комплектующее"), QStringLiteral("Серийный №"),
        QStringLiteral("Начало"), QStringLiteral("Окончание"),
        QStringLiteral("Поставщик"), QStringLiteral("Состояние"),
        QStringLiteral("Примечания")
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

    auto *hint = new QLabel(
        QStringLiteral("Двойной клик по строке - задать или изменить гарантию "
                       "выбранного комплектующего."), this);
    hint->setStyleSheet(QStringLiteral("color: #777;"));
    layout->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Закрыть"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    m_editButton = new QPushButton(QStringLiteral("Задать/Изменить..."), this);
    m_removeButton = new QPushButton(QStringLiteral("Удалить гарантию"), this);
    auto *actionRow = new QHBoxLayout;
    actionRow->addWidget(m_editButton);
    actionRow->addWidget(m_removeButton);
    actionRow->addStretch();
    actionRow->addWidget(buttons);
    layout->addLayout(actionRow);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() {
        const bool hasSelection = !selectedComponentId().isEmpty();
        m_editButton->setEnabled(hasSelection);
        m_removeButton->setEnabled(hasSelection);
    });
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editComponentGuarantee(); });
    connect(m_editButton, &QPushButton::clicked,
            this, &ComponentGuaranteeDialog::editComponentGuarantee);
    connect(m_removeButton, &QPushButton::clicked,
            this, &ComponentGuaranteeDialog::removeComponentGuarantee);
}

void ComponentGuaranteeDialog::loadData()
{
    m_table->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Гарантия компонентов: оборудование не выбрано"));
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("Гарантия компонентов: %1")
            .arg(name.isValid() ? name.toString() : m_equipmentId));

    // Компоненты оборудования + их гарантия (последняя по дате окончания):
    // ключ связи гарантии - guarantees.component_id (см. СХЕМУ).
    DbQuery q = dbu::select(
        "SELECT c.id, c.component_type, c.model, COALESCE(c.serial_number, ''), "
        "       g.id, g.start_date, g.end_date, COALESCE(s.name, ''), g.notes "
        "FROM equipment_components c "
        "LEFT JOIN guarantees g "
        "  ON g.component_id = c.id "
        " AND g.id = (SELECT g2.id FROM guarantees g2 "
        "             WHERE g2.component_id = c.id "
        "             ORDER BY COALESCE(g2.end_date, '') DESC LIMIT 1) "
        "LEFT JOIN suppliers s ON s.id = g.supplier_id "
        "WHERE c.equipment_id = ? "
        "ORDER BY c.component_type, c.model COLLATE NOCASE",
        {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        QString componentLabel =
            QStringLiteral("%1 - %2")
                .arg(componenttypes::title(q.value(1).toString()),
                     q.value(2).toString());

        auto *componentItem = new QTableWidgetItem(componentLabel);
        componentItem->setData(Qt::UserRole, q.value(0).toString());   // id компонента
        // id гарантии компонента (может быть пуст)
        componentItem->setData(Qt::UserRole + 1, q.value(4).toString());
        m_table->setItem(row, 0, componentItem);
        m_table->setItem(row, 1, new QTableWidgetItem(q.value(3).toString()));

        const QString startIso = q.value(5).toString();
        const QString endIso = q.value(6).toString();
        const QDate start = QDate::fromString(startIso, Qt::ISODate);
        const QDate end = QDate::fromString(endIso, Qt::ISODate);
        m_table->setItem(row, 2, new QTableWidgetItem(
                             start.isValid()
                                 ? start.toString(QStringLiteral("dd.MM.yyyy"))
                                 : QString()));
        m_table->setItem(row, 3, new QTableWidgetItem(
                             end.isValid()
                                 ? end.toString(QStringLiteral("dd.MM.yyyy"))
                                 : QString()));
        m_table->setItem(row, 4, new QTableWidgetItem(q.value(7).toString()));

        auto *stateItem = new QTableWidgetItem;
        stateItem->setTextAlignment(Qt::AlignCenter);
        if (end.isValid()) {
            if (end >= QDate::currentDate()) {
                stateItem->setText(QStringLiteral("Действует"));
                stateItem->setForeground(QColor(QStringLiteral("#1b7a1b")));
            } else {
                stateItem->setText(QStringLiteral("Истекла"));
                stateItem->setForeground(QColor(QStringLiteral("#c62828")));
            }
        } else {
            stateItem->setText(QStringLiteral("Не задана"));
        }
        m_table->setItem(row, 5, stateItem);

        m_table->setItem(row, 6, new QTableWidgetItem(q.value(8).toString()));
    }

    m_table->clearSelection();
}

QString ComponentGuaranteeDialog::selectedComponentId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

bool ComponentGuaranteeDialog::requireEditPermission()
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(QStringLiteral("equipment_edit")))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 QStringLiteral("equipment_edit"),
                 QStringLiteral("Отказано в доступе: equipment_edit "
                                "(ComponentGuaranteeDialog)"));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                         QStringLiteral(
                             "Недостаточно прав для изменения гарантий.\n\n"
                             "Обратитесь к администратору."));
    return false;
}

void ComponentGuaranteeDialog::editComponentGuarantee()
{
    const QString componentId = selectedComponentId();
    if (componentId.isEmpty() || m_equipmentId.isEmpty())
        return;
    if (!requireEditPermission())
        return;

    const int row = m_table->currentRow();
    const QTableWidgetItem *componentItem = m_table->item(row, 0);
    if (!componentItem)
        return;

    const QString guaranteeId = componentItem->data(Qt::UserRole + 1).toString();
    ComponentGuaranteeEditor dialog(m_equipmentId, componentId,
                                    componentItem->text(), guaranteeId, this);
    dialog.exec();
    if (dialog.result() == QDialog::Accepted)
        loadData();
}

void ComponentGuaranteeDialog::removeComponentGuarantee()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!requireEditPermission())
        return;

    const QString componentId = selectedComponentId();
    if (componentId.isEmpty())
        return;

    const int row = m_table->currentRow();
    const QTableWidgetItem *componentItem = m_table->item(row, 0);
    const QString guaranteeId =
        componentItem ? componentItem->data(Qt::UserRole + 1).toString() : QString();
    if (guaranteeId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Гарантия компонентов"),
                                 QStringLiteral(
                                     "У выбранного комплектующего гарантия не задана."));
        return;
    }

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление гарантии"),
        QStringLiteral("Удалить гарантию выбранного комплектующего?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM guarantees WHERE id = ?", {guaranteeId})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить гарантию."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("guarantee"), guaranteeId,
        QStringLiteral("Удалена гарантия комплектующего"));
    loadData();
}
