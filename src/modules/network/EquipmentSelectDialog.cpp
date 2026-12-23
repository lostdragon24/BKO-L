#include "EquipmentSelectDialog.h"

#include "database/db_utils.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Индексы колонок таблицы техники.
enum EquipColumn {
    ColInventory = 0,
    ColNetwork,
    ColModel,
    ColType,
    ColLocation,
    EquipColumnCount
};

} // namespace

EquipmentSelectDialog::EquipmentSelectDialog(QWidget *parent, const QString &currentId)
    : QDialog(parent), m_currentId(currentId)
{
    setWindowTitle(QStringLiteral("Выбор техники"));
    resize(820, 520);

    setupUi();
    reload();
}

QString EquipmentSelectDialog::select(QWidget *parent, const QString &currentId,
                                      QString *titleOut)
{
    EquipmentSelectDialog dlg(parent, currentId);
    if (dlg.exec() != QDialog::Accepted)
        return QString();

    if (titleOut)
        *titleOut = dlg.selectedTitle();
    return dlg.selectedId();
}

void EquipmentSelectDialog::setupUi()
{
    auto *layout = new QVBoxLayout(this);

    auto *searchRow = new QHBoxLayout();
    searchRow->addWidget(new QLabel(QStringLiteral("Поиск:"), this));
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(
        QStringLiteral("инв. номер, сетевое имя, модель, расположение"));
    m_search->setClearButtonEnabled(true);
    searchRow->addWidget(m_search, 1);
    layout->addLayout(searchRow);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(EquipColumnCount);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Инв. номер"),
        QStringLiteral("Сетевое имя"),
        QStringLiteral("Модель"),
        QStringLiteral("Тип"),
        QStringLiteral("Расположение")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    layout->addWidget(m_table, 1);

    m_count = new QLabel(this);
    layout->addWidget(m_count);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_btnOk = buttons->button(QDialogButtonBox::Ok);
    m_btnOk->setText(QStringLiteral("Выбрать"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &EquipmentSelectDialog::acceptSelection);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(m_search, &QLineEdit::textChanged, this, &EquipmentSelectDialog::reload);
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { acceptSelection(); });
}

void EquipmentSelectDialog::reload()
{
    fill(m_search ? m_search->text().trimmed() : QString());
}

void EquipmentSelectDialog::fill(const QString &needle)
{
    m_table->setRowCount(0);

    QString sql = QStringLiteral(
        "SELECT e.id, COALESCE(e.inventory_number, ''), COALESCE(e.network_name, ''), "
        "COALESCE(e.model, ''), COALESCE(et.name, e.category, ''), COALESCE(l.name, '') "
        "FROM equipment e "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "LEFT JOIN locations l ON l.id = e.location_id");

    QVariantList binds;
    if (!needle.isEmpty()) {
        sql += QStringLiteral(
            " WHERE e.inventory_number LIKE ? OR e.network_name LIKE ? "
            "OR e.model LIKE ? OR et.name LIKE ? OR l.name LIKE ?");
        const QString like = QLatin1Char('%') + needle + QLatin1Char('%');
        for (int i = 0; i < 5; ++i)
            binds << like;
    }
    sql += QStringLiteral(" ORDER BY e.inventory_number COLLATE NOCASE, e.model COLLATE NOCASE, e.id");

    DbQuery q = dbu::select(sql, binds);
    int row = 0;
    int currentRow = -1;
    while (q.next()) {
        const QString id = q.value(0).toString();
        m_table->insertRow(row);

        const QStringList cells = {
            q.value(1).toString(),
            q.value(2).toString(),
            q.value(3).toString(),
            q.value(4).toString(),
            q.value(5).toString()};

        for (int col = 0; col < EquipColumnCount; ++col) {
            auto *item = new QTableWidgetItem(cells.value(col));
            if (col == ColInventory)
                item->setData(Qt::UserRole, id);
            m_table->setItem(row, col, item);
        }

        if (!m_currentId.isEmpty() && id == m_currentId)
            currentRow = row;
        ++row;
    }

    m_table->resizeColumnsToContents();
    for (int col = 0; col < EquipColumnCount; ++col) {
        if (m_table->columnWidth(col) > 240)
            m_table->setColumnWidth(col, 240);
    }

    if (currentRow >= 0) {
        m_table->selectRow(currentRow);
        m_table->scrollToItem(m_table->item(currentRow, 0));
    } else if (m_table->rowCount() > 0) {
        m_table->selectRow(0);
    }

    if (m_count)
        m_count->setText(QStringLiteral("Найдено записей: %1").arg(m_table->rowCount()));
}

void EquipmentSelectDialog::acceptSelection()
{
    const int row = m_table->currentRow();
    if (row < 0) {
        dbu::showError(this, QStringLiteral("Выберите технику из списка."));
        return;
    }

    QTableWidgetItem *item = m_table->item(row, ColInventory);
    if (!item) {
        dbu::showError(this, QStringLiteral("Выберите технику из списка."));
        return;
    }

    m_selectedId = item->data(Qt::UserRole).toString();
    m_selectedTitle = QStringLiteral("%1 %2").arg(
        m_table->item(row, ColInventory)->text(),
        m_table->item(row, ColModel)->text()).trimmed();
    accept();
}
