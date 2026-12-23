#include "movements.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QDate>
#include <QDateEdit>
#include <QFileDialog>
#include <QFile>
#include <QTextStream>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QSqlQuery>
#include <QDebug>
#include "database/dbquery.h"

// ---------------------------------------------------------------------
// Запись перемещения
// ---------------------------------------------------------------------
bool recordMovement(const QString& equipmentId,
                    const QString& toLocationId,
                    const QString& toContainerId,
                    const QString& reason,
                    const QString& fromLocationId,
                    const QString& fromContainerId)
{
    if (equipmentId.isEmpty())
        return false;

    DatabaseManager& db = DatabaseManager::instance();

    QString fromLoc = fromLocationId;
    QString fromCont = fromContainerId;

    // Если не переданы - берём текущее размещение техники.
    if (fromLoc.isNull() || fromCont.isNull()) {
        DbQuery q = dbu::select("SELECT location_id, container_id FROM equipment WHERE id = ?",
                                  {equipmentId});
        if (q.next()) {
            if (fromLoc.isNull())  fromLoc  = q.value(0).toString();
            if (fromCont.isNull()) fromCont = q.value(1).toString();
        }
    }

    // Определяем новую локацию, если меняется только контейнер.
    QString newLoc = toLocationId;
    if (newLoc.isEmpty() && !toContainerId.isEmpty()) {
        newLoc = dbu::scalar("SELECT location_id FROM containers WHERE id = ?",
                             {toContainerId}).toString();
    }

    const QString id = dbu::uuid();

    bool ok = dbu::execute(
        "INSERT INTO movements(id, equipment_id, from_location_id, to_location_id, "
        "                      from_container_id, to_container_id, reason, date, user_id, user_login) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
        { id, equipmentId, fromLoc, newLoc, fromCont, toContainerId,
          reason, dbu::todayIso(), db.currentUserId(), db.currentUserLogin() });

    if (!ok) {
        return false;
    }

    // Обновляем текущее размещение техники.
    dbu::execute("UPDATE equipment SET location_id = ?, container_id = ?, "
                 "updated_at = CURRENT_TIMESTAMP WHERE id = ?",
                 { newLoc.isEmpty() ? QVariant() : newLoc,
                   toContainerId.isEmpty() ? QVariant() : toContainerId,
                   equipmentId });

    db.logAction("move", "equipment", equipmentId,
                 QString("Перемещение: %1").arg(reason));
    return true;
}

// ---------------------------------------------------------------------
// Диалог истории перемещений
// ---------------------------------------------------------------------
MovementsDialog::MovementsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("История перемещений");
    resize(900, 560);
    setupUi();
    refresh();
}

void MovementsDialog::setupUi()
{
    auto* main = new QVBoxLayout(this);

    auto* filterLayout = new QHBoxLayout();
    filterLayout->addWidget(new QLabel("Поиск:"));
    m_search = new QLineEdit();
    m_search->setPlaceholderText("Оборудование, инвентарный номер, помещение, причина...");
    filterLayout->addWidget(m_search, 1);

    filterLayout->addWidget(new QLabel("Причина:"));
    m_reason = new QComboBox();
    m_reason->addItem("Все", QString());
    {
        DbQuery q = dbu::select("SELECT DISTINCT reason FROM movements "
                                  "WHERE reason IS NOT NULL AND reason <> '' ORDER BY reason");
        while (q.next())
            m_reason->addItem(q.value(0).toString(), q.value(0).toString());
    }
    filterLayout->addWidget(m_reason);
    main->addLayout(filterLayout);

    m_table = new QTableWidget();
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({"Дата", "Оборудование", "Инв. №",
                                        "Откуда", "Куда", "Причина", "Пользователь"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    main->addWidget(m_table, 1);

    auto* buttons = new QHBoxLayout();
    auto* refreshBtn = new QPushButton("Обновить");
    auto* exportBtn = new QPushButton("Экспорт в CSV");
    auto* closeBtn = new QPushButton("Закрыть");
    buttons->addWidget(refreshBtn);
    buttons->addWidget(exportBtn);
    buttons->addStretch(1);
    buttons->addWidget(closeBtn);
    main->addLayout(buttons);

    connect(m_search, &QLineEdit::textChanged, this, &MovementsDialog::onFilterChanged);
    connect(m_reason, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MovementsDialog::onFilterChanged);
    connect(refreshBtn, &QPushButton::clicked, this, &MovementsDialog::refresh);
    connect(exportBtn, &QPushButton::clicked, this, &MovementsDialog::onExportCsv);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void MovementsDialog::refresh()
{
    QString sql =
        "SELECT m.date, "
        "       COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''), "
        "                NULLIF(TRIM(e.model), ''), COALESCE(et.name, '')) AS equipment, "
        "       COALESCE(e.inventory_number,'') AS inv, "
        "       COALESCE(fl.name,'') AS from_loc, "
        "       COALESCE(tl.name,'') AS to_loc, "
        "       COALESCE(m.reason,'') AS reason, "
        "       COALESCE(m.user_login,'') AS login "
        "FROM movements m "
        "LEFT JOIN equipment e ON m.equipment_id = e.id "
        "LEFT JOIN equipment_types et ON e.type_id = et.id "
        "LEFT JOIN locations fl ON m.from_location_id = fl.id "
        "LEFT JOIN locations tl ON m.to_location_id = tl.id "
        "WHERE 1 = 1";

    QVariantList binds;

    const QString search = m_search->text().trimmed();
    if (!search.isEmpty()) {
        sql += " AND (e.model LIKE ? OR e.inventory_number LIKE ? OR e.serial_number LIKE ? "
               "      OR fl.name LIKE ? OR tl.name LIKE ? OR m.reason LIKE ?)";
        const QString like = "%" + search + "%";
        for (int i = 0; i < 6; ++i) binds << like;
    }

    const QString reason = m_reason->currentData().toString();
    if (!reason.isEmpty()) {
        sql += " AND m.reason = ?";
        binds << reason;
    }

    sql += " ORDER BY m.date DESC, m.created_at DESC";

    DbQuery q = dbu::select(sql, binds);

    m_table->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_table->insertRow(row);
        for (int col = 0; col < 7; ++col)
            m_table->setItem(row, col, new QTableWidgetItem(q.value(col).toString()));
        ++row;
    }
    m_table->resizeColumnsToContents();
}

void MovementsDialog::onFilterChanged()
{
    refresh();
}

void MovementsDialog::onExportCsv()
{
    const QString path = QFileDialog::getSaveFileName(this, "Сохранить CSV",
        "movements.csv", "CSV (*.csv)");
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(this, "Не удалось открыть файл для записи: " + file.errorString());
        return;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << "\xEF\xBB\xBF"; // BOM

    for (int col = 0; col < m_table->columnCount(); ++col) {
        if (col) out << ';';
        out << m_table->horizontalHeaderItem(col)->text();
    }
    out << '\n';

    for (int row = 0; row < m_table->rowCount(); ++row) {
        for (int col = 0; col < m_table->columnCount(); ++col) {
            if (col) out << ';';
            QString text = m_table->item(row, col) ? m_table->item(row, col)->text() : QString();
            text.replace(';', ',');
            text.replace('\n', ' ');
            out << text;
        }
        out << '\n';
    }
    file.close();
    QMessageBox::information(this, "Экспорт", "Данные сохранены в CSV.");
}
