#include "repairpartsdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <algorithm>
#include <functional>

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlQuery>
#include <QTableWidget>
#include <QVBoxLayout>
#include "database/dbquery.h"

RepairPartsDialog::RepairPartsDialog(const QString &repairId, QWidget *parent)
    : QDialog(parent)
    , m_repairId(repairId)
{
    setupUi();
    loadParts();
}

RepairPartsDialog::~RepairPartsDialog() = default;

void RepairPartsDialog::setupUi()
{
    setWindowTitle(QStringLiteral("Запчасти по заявке"));

    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColCount);
    m_table->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("Наименование")
        << QStringLiteral("Количество")
        << QStringLiteral("Цена")
        << QStringLiteral("Сумма")
        << QStringLiteral("Примечание"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(ColPart, QHeaderView::Stretch);
    m_table->setColumnWidth(ColQuantity, 100);
    m_table->setColumnWidth(ColPrice, 110);
    m_table->setColumnWidth(ColSum, 110);
    m_table->setColumnWidth(ColNotes, 200);

    m_totalLabel = new QLabel(this);

    QPushButton *addButton    = new QPushButton(QStringLiteral("Добавить"), this);
    QPushButton *deleteButton = new QPushButton(QStringLiteral("Удалить"), this);
    m_saveButton              = new QPushButton(QStringLiteral("Сохранить"), this);
    QPushButton *closeButton  = new QPushButton(QStringLiteral("Закрыть"), this);

    QHBoxLayout *buttonLayout = new QHBoxLayout;
    buttonLayout->addWidget(addButton);
    buttonLayout->addWidget(deleteButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(m_saveButton);
    buttonLayout->addWidget(closeButton);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_totalLabel);
    layout->addLayout(buttonLayout);
    resize(720, 420);

    connect(addButton, &QPushButton::clicked, this, &RepairPartsDialog::onAdd);
    connect(deleteButton, &QPushButton::clicked, this, &RepairPartsDialog::onDelete);
    connect(m_saveButton, &QPushButton::clicked, this, &RepairPartsDialog::onSave);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_table, &QTableWidget::itemChanged, this, &RepairPartsDialog::onItemChanged);
}

void RepairPartsDialog::loadParts()
{
    m_table->blockSignals(true);
    m_table->setRowCount(0);

    DbQuery q = dbu::select(QStringLiteral(
        "SELECT id, part, quantity, price, notes FROM repair_parts "
        "WHERE repair_id = ? ORDER BY part"), {m_repairId});
    while (q.next())
        appendRow(q.value(0).toString(), q.value(1).toString(),
                  q.value(2).toDouble(), q.value(3).toDouble(),
                  q.value(4).toString());

    m_table->blockSignals(false);
    recalcTotal();
}

void RepairPartsDialog::appendRow(const QString &id, const QString &part,
                                  double quantity, double price, const QString &notes)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    QTableWidgetItem *partItem = new QTableWidgetItem(part);
    partItem->setData(Qt::UserRole, id);           // id записи (пусто для новой)
    m_table->setItem(row, ColPart, partItem);

    QTableWidgetItem *qtyItem = new QTableWidgetItem(QString::number(quantity, 'f', 2));
    m_table->setItem(row, ColQuantity, qtyItem);

    QTableWidgetItem *priceItem = new QTableWidgetItem(QString::number(price, 'f', 2));
    m_table->setItem(row, ColPrice, priceItem);

    QTableWidgetItem *sumItem = new QTableWidgetItem(QString::number(quantity * price, 'f', 2));
    sumItem->setFlags(sumItem->flags() & ~Qt::ItemIsEditable);
    m_table->setItem(row, ColSum, sumItem);

    QTableWidgetItem *notesItem = new QTableWidgetItem(notes);
    m_table->setItem(row, ColNotes, notesItem);
}

void RepairPartsDialog::onAdd()
{
    appendRow(QString(), QString(), 1.0, 0.0, QString());
    const int row = m_table->rowCount() - 1;
    m_table->setCurrentCell(row, ColPart);
    m_table->editItem(m_table->item(row, ColPart));
}

void RepairPartsDialog::onDelete()
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
                             QStringLiteral("Выберите строки для удаления."));
        return;
    }

    // Удаляем строки, начиная с последней, чтобы не сбить индексы
    QList<int> rows;
    for (QTableWidgetItem *item : selected) {
        if (!rows.contains(item->row()))
            rows << item->row();
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows)
        m_table->removeRow(row);

    recalcTotal();
}

void RepairPartsDialog::onItemChanged(QTableWidgetItem *item)
{
    if (!item)
        return;
    if (item->column() == ColQuantity || item->column() == ColPrice) {
        recalcRow(item->row());
        recalcTotal();
    }
}

void RepairPartsDialog::recalcRow(int row)
{
    QTableWidgetItem *qtyItem = m_table->item(row, ColQuantity);
    QTableWidgetItem *priceItem = m_table->item(row, ColPrice);

    // Заменяем запятую на точку для удобства ввода
    const double quantity = qtyItem ? qtyItem->text().replace(',', '.').toDouble() : 0.0;
    const double price = priceItem ? priceItem->text().replace(',', '.').toDouble() : 0.0;

    QTableWidgetItem *sumItem = m_table->item(row, ColSum);
    if (sumItem)
        sumItem->setText(QString::number(quantity * price, 'f', 2));
}

void RepairPartsDialog::recalcTotal()
{
    double total = 0.0;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem *sumItem = m_table->item(row, ColSum);
        total += sumItem ? sumItem->text().replace(',', '.').toDouble() : 0.0;
    }
    m_totalLabel->setText(QStringLiteral("Всего позиций: %1   Итого: %2 ₽")
                              .arg(m_table->rowCount())
                              .arg(total, 0, 'f', 2));
}

void RepairPartsDialog::onSave()
{
    // Сохраняем текущий набор строк: обновляем/добавляем и удаляем исчезнувшие
    QStringList keepIds;

    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem *partItem = m_table->item(row, ColPart);
        if (!partItem)
            continue;

        const QString id = partItem->data(Qt::UserRole).toString();
        const QString part = partItem->text().trimmed();
        if (part.isEmpty())
            continue;

        const double quantity = m_table->item(row, ColQuantity)
            ? m_table->item(row, ColQuantity)->text().replace(',', '.').toDouble() : 1.0;
        const double price = m_table->item(row, ColPrice)
            ? m_table->item(row, ColPrice)->text().replace(',', '.').toDouble() : 0.0;
        const QString notes = m_table->item(row, ColNotes)
            ? m_table->item(row, ColNotes)->text() : QString();

        if (id.isEmpty()) {
            const QString newId = dbu::uuid();
            if (dbu::execute(QStringLiteral(
                    "INSERT INTO repair_parts (id, repair_id, part, quantity, price, notes) "
                    "VALUES (?,?,?,?,?,?)"),
                    {newId, m_repairId, part, quantity, price, notes})) {
                partItem->setData(Qt::UserRole, newId);
                keepIds << newId;
            }
        } else {
            dbu::execute(QStringLiteral(
                "UPDATE repair_parts SET part = ?, quantity = ?, price = ?, notes = ? "
                "WHERE id = ?"), {part, quantity, price, notes, id});
            keepIds << id;
        }
    }

    // Удаляем записи, которых больше нет в таблице
    if (keepIds.isEmpty()) {
        dbu::execute(QStringLiteral("DELETE FROM repair_parts WHERE repair_id = ?"),
                     {m_repairId});
    } else {
        QStringList placeholders;
        QVariantList bindings;
        bindings << m_repairId;
        for (const QString &id : keepIds) {
            placeholders << QStringLiteral("?");
            bindings << id;
        }
        dbu::execute(QStringLiteral("DELETE FROM repair_parts WHERE repair_id = ? AND id NOT IN (")
                         + placeholders.join(QStringLiteral(",")) + QStringLiteral(")"),
                     bindings);
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("update"), QStringLiteral("repair"), m_repairId,
        QStringLiteral("Изменён список запчастей (%1 поз.)").arg(keepIds.size()));

    QMessageBox::information(this, QStringLiteral("Сохранение"),
                             QStringLiteral("Список запчастей сохранён."));
    loadParts();
}
