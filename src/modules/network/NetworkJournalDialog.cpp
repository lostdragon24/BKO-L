#include "NetworkJournalDialog.h"
#include "CableEditDialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QStringConverter>
#include <QTextStream>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Индексы колонок таблицы.
enum Column {
    ColLineId = 0,
    ColCableType,
    ColCableLength,
    ColPanelType,
    ColSvt,
    ColPort,
    ColPhone,
    ColCommutatorPort,
    ColPref,
    ColNotes,
    ColumnCount
};

} // namespace

NetworkJournalDialog::NetworkJournalDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Кабельный журнал (СКС)"));
    resize(1100, 620);

    setupUi();
    loadData();
}

void NetworkJournalDialog::setupUi()
{
    auto *layout = new QVBoxLayout(this);

    // --- Панель управления ---
    auto *toolbar = new QHBoxLayout();

    m_btnAdd = new QPushButton(QStringLiteral("Добавить"), this);
    m_btnEdit = new QPushButton(QStringLiteral("Редактировать"), this);
    m_btnRemove = new QPushButton(QStringLiteral("Удалить"), this);
    m_btnRefresh = new QPushButton(QStringLiteral("Обновить"), this);
    m_btnExport = new QPushButton(QStringLiteral("Экспорт в CSV"), this);

    toolbar->addWidget(m_btnAdd);
    toolbar->addWidget(m_btnEdit);
    toolbar->addWidget(m_btnRemove);
    toolbar->addWidget(m_btnRefresh);
    toolbar->addStretch();
    toolbar->addWidget(m_btnExport);
    layout->addLayout(toolbar);

    // --- Поиск ---
    auto *searchRow = new QHBoxLayout();
    searchRow->addWidget(new QLabel(QStringLiteral("Поиск:"), this));
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(QStringLiteral("линия, порт, телефон, СВТ"));
    m_search->setClearButtonEnabled(true);
    searchRow->addWidget(m_search, 1);
    layout->addLayout(searchRow);

    // --- Таблица ---
    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Линия"),
        QStringLiteral("Тип кабеля"),
        QStringLiteral("Длина"),
        QStringLiteral("Тип панели"),
        QStringLiteral("СВТ"),
        QStringLiteral("Порт"),
        QStringLiteral("Телефон"),
        QStringLiteral("Порт коммутатора"),
        QStringLiteral("Префикс"),
        QStringLiteral("Примечание")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    layout->addWidget(m_table, 1);

    // --- Кнопка закрытия ---
    auto *closeRow = new QHBoxLayout();
    closeRow->addStretch();
    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), this);
    closeRow->addWidget(btnClose);
    layout->addLayout(closeRow);

    // --- Сигналы ---
    connect(m_search, &QLineEdit::textChanged, this, &NetworkJournalDialog::applyFilter);
    connect(m_btnAdd, &QPushButton::clicked, this, &NetworkJournalDialog::addRecord);
    connect(m_btnEdit, &QPushButton::clicked, this, &NetworkJournalDialog::editRecord);
    connect(m_btnRemove, &QPushButton::clicked, this, &NetworkJournalDialog::removeRecord);
    connect(m_btnRefresh, &QPushButton::clicked, this, &NetworkJournalDialog::loadData);
    connect(m_btnExport, &QPushButton::clicked, this, &NetworkJournalDialog::exportCsv);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_table, &QTableWidget::doubleClicked, this, &NetworkJournalDialog::editRecord);
}

void NetworkJournalDialog::loadData()
{
    fillTable(m_search ? m_search->text().trimmed() : QString());
}

void NetworkJournalDialog::applyFilter(const QString &text)
{
    fillTable(text.trimmed());
}

void NetworkJournalDialog::fillTable(const QString &filter)
{
    m_table->setRowCount(0);

    QString sql = QStringLiteral(
        "SELECT c.id, c.line_id, c.cable_type, c.cable_length, c.panel_type, "
        // Этап 21 п.6: СВТ - сетевое имя/псевдоним (fallback инв.№+модель)
        "COALESCE(NULLIF(TRIM(e.alias), ''), NULLIF(e.network_name, ''), "
        "NULLIF(TRIM(COALESCE(e.inventory_number, '') || ' ' "
        "|| COALESCE(e.model, '')), '')) AS svt_title, "
        "c.port, c.phone, c.commutator_port, c.pref, c.notes "
        "FROM cable_journal c "
        "LEFT JOIN equipment e ON e.id = c.equipment_id");

    QVariantList binds;
    if (!filter.isEmpty()) {
        sql += QStringLiteral(
            " WHERE c.line_id LIKE ? OR c.port LIKE ? OR c.phone LIKE ? "
            "OR c.cable_type LIKE ? OR e.inventory_number LIKE ? OR e.model LIKE ? "
            "OR e.network_name LIKE ? OR e.alias LIKE ?");
        const QString like = QLatin1Char('%') + filter + QLatin1Char('%');
        for (int i = 0; i < 8; ++i)
            binds << like;
    }
    sql += QStringLiteral(" ORDER BY c.line_id COLLATE NOCASE, c.id");

    DbQuery q = dbu::select(sql, binds);
    int row = 0;
    while (q.next()) {
        m_table->insertRow(row);

        const QString id = q.value(0).toString();
        const QStringList cells = {
            q.value(1).toString(),
            q.value(2).toString(),
            q.value(3).toInt() == 0 ? QString() : QString::number(q.value(3).toInt()),
            q.value(4).toString(),
            q.value(5).toString(),
            q.value(6).toString(),
            q.value(7).toString(),
            q.value(8).toString(),
            q.value(9).toString(),
            q.value(10).toString()};

        for (int col = 0; col < ColumnCount; ++col) {
            auto *item = new QTableWidgetItem(cells.value(col));
            if (col == ColLineId)
                item->setData(Qt::UserRole, id); // id записи
            m_table->setItem(row, col, item);
        }
        ++row;
    }

    m_table->resizeColumnsToContents();
}

QString NetworkJournalDialog::selectedRecordId() const
{
    const int row = m_table->currentRow();
    if (row < 0)
        return QString();
    QTableWidgetItem *item = m_table->item(row, ColLineId);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void NetworkJournalDialog::addRecord()
{
    CableEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        loadData();
}

void NetworkJournalDialog::editRecord()
{
    const QString id = selectedRecordId();
    if (id.isEmpty()) {
        dbu::showError(this, QStringLiteral("Выберите запись для редактирования."));
        return;
    }

    CableEditDialog dlg(this, id);
    if (dlg.exec() == QDialog::Accepted)
        loadData();
}

void NetworkJournalDialog::removeRecord()
{
    const QString id = selectedRecordId();
    if (id.isEmpty()) {
        dbu::showError(this, QStringLiteral("Выберите запись для удаления."));
        return;
    }

    const QString lineId = m_table->item(m_table->currentRow(), ColLineId)->text();
    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление"),
        QStringLiteral("Удалить запись кабельного журнала для линии <b>%1</b>?").arg(lineId),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute(QStringLiteral("DELETE FROM cable_journal WHERE id = ?"), {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить запись."));
        return;
    }

    DatabaseManager::instance().logAction(QStringLiteral("delete"),
                                          QStringLiteral("cable_journal"), id,
                                          QStringLiteral("Линия %1").arg(lineId));
    loadData();
}

void NetworkJournalDialog::exportCsv()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Экспорт кабельного журнала"),
        QStringLiteral("cable_journal.csv"),
        QStringLiteral("CSV файлы (*.csv)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(this, QStringLiteral("Не удалось открыть файл для записи."));
        return;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << QChar(0xFEFF); // BOM для корректного открытия в Excel

    // Заголовок
    QStringList header;
    for (int col = 0; col < ColumnCount; ++col)
        header << m_table->horizontalHeaderItem(col)->text();
    out << header.join(QLatin1Char(';')) << QLatin1Char('\n');

    // Данные
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QStringList cells;
        for (int col = 0; col < ColumnCount; ++col) {
            QString text = m_table->item(row, col) ? m_table->item(row, col)->text() : QString();
            text.replace(QLatin1Char(';'), QLatin1Char(','));
            text.replace(QLatin1Char('\n'), QLatin1Char(' '));
            cells << text;
        }
        out << cells.join(QLatin1Char(';')) << QLatin1Char('\n');
    }

    file.close();
    QMessageBox::information(this, QStringLiteral("Экспорт"),
                             QStringLiteral("Экспортировано записей: %1\n%2")
                                 .arg(m_table->rowCount()).arg(path));
}
