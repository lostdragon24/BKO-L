#include "searchdialog.h"
#include "database/db_utils.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QSqlQuery>
#include <QDebug>
#include "database/dbquery.h"

SearchDialog::SearchDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Поиск по технике");
    resize(940, 600);
    setupUi();
    runSearch();
}

void SearchDialog::setupUi()
{
    auto* main = new QVBoxLayout(this);

    auto* form = new QGridLayout();
    form->addWidget(new QLabel("Строка поиска:"), 0, 0);
    m_query = new QLineEdit();
    m_query->setPlaceholderText("Наименование, инв. №, серийный номер, сетевое имя, IP/MAC...");
    form->addWidget(m_query, 0, 1, 1, 3);

    form->addWidget(new QLabel("Тип:"), 1, 0);
    m_type = new QComboBox();
    m_type->addItem("Все типы", QString());
    {
        DbQuery q = dbu::select("SELECT id, name FROM equipment_types ORDER BY name");
        while (q.next())
            m_type->addItem(q.value(1).toString(), q.value(0).toString());
    }
    form->addWidget(m_type, 1, 1);

    form->addWidget(new QLabel("Размещение:"), 1, 2);
    m_location = new QComboBox();
    m_location->addItem("Все размещения", QString());
    {
        DbQuery q = dbu::select("SELECT id, name FROM locations "
                                  "WHERE type IN ('territory','building','floor','room','department') "
                                  "ORDER BY type, name");
        while (q.next())
            m_location->addItem(q.value(1).toString(), q.value(0).toString());
    }
    form->addWidget(m_location, 1, 3);

    m_onlyActive = new QCheckBox("Только не списанные");
    m_onlyActive->setChecked(true);
    form->addWidget(m_onlyActive, 2, 1);

    main->addLayout(form);

    auto* btnLayout = new QHBoxLayout();
    auto* searchBtn = new QPushButton("🔍 Найти");
    btnLayout->addWidget(searchBtn);
    btnLayout->addStretch(1);
    auto* closeBtn = new QPushButton("Закрыть");
    btnLayout->addWidget(closeBtn);
    main->addLayout(btnLayout);

    m_table = new QTableWidget();
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({"Тип", "Наименование", "Инв. №", "Серийный №",
                                        "Сетевое имя", "IP-адрес", "Ответственный", "Размещение"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    main->addWidget(m_table, 1);

    connect(searchBtn, &QPushButton::clicked, this, &SearchDialog::runSearch);
    connect(m_query, &QLineEdit::returnPressed, this, &SearchDialog::runSearch);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &SearchDialog::onRowDoubleClicked);
}

void SearchDialog::runSearch()
{
    QString sql =
        "SELECT e.id, COALESCE(et.name,''), COALESCE(e.model,''), "
        "       COALESCE(e.inventory_number,''), COALESCE(e.serial_number,''), "
        "       COALESCE(e.network_name,''), COALESCE(e.ip_address,''), "
        "       COALESCE(p.name,''), COALESCE(l.name,'') "
        "FROM equipment e "
        "LEFT JOIN equipment_types et ON e.type_id = et.id "
        "LEFT JOIN responsible_persons p ON e.responsible_id = p.id "
        "LEFT JOIN locations l ON e.location_id = l.id "
        "WHERE 1 = 1";

    QVariantList binds;

    const QString text = m_query->text().trimmed();
    if (!text.isEmpty()) {
        sql += " AND (e.model LIKE ? OR e.inventory_number LIKE ? OR e.serial_number LIKE ? "
               "      OR e.network_name LIKE ? OR e.ip_address LIKE ? OR e.mac_address LIKE ? "
               "      OR e.nomenclature_number LIKE ?)";
        const QString like = "%" + text + "%";
        for (int i = 0; i < 7; ++i) binds << like;
    }

    const QString typeId = m_type->currentData().toString();
    if (!typeId.isEmpty()) {
        sql += " AND e.type_id = ?";
        binds << typeId;
    }

    const QString locId = m_location->currentData().toString();
    if (!locId.isEmpty()) {
        // Ищем технику во всей ветке выбранной локации (территория ->
        // здание -> этаж -> кабинет), а не только на один уровень ниже.
        sql += " AND e.location_id IN ("
               "WITH RECURSIVE loc_sub(id) AS ("
               "  SELECT ? "
               "  UNION ALL "
               "  SELECT l.id FROM locations l JOIN loc_sub s ON l.parent_id = s.id"
               ") SELECT id FROM loc_sub)";
        binds << locId;
    }

    if (m_onlyActive->isChecked())
        sql += " AND e.is_written_off = 0";

    sql += " ORDER BY et.name, e.model, e.inventory_number LIMIT 1000";

    DbQuery q = dbu::select(sql, binds);

    m_table->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_table->insertRow(row);
        // Колонка 0: "Тип - Наименование"
        const QString display = q.value(1).toString() +
            (q.value(2).toString().isEmpty() ? QString() : " - " + q.value(2).toString());
        auto* idItem = new QTableWidgetItem(display);
        idItem->setData(Qt::UserRole, q.value(0));
        idItem->setData(Qt::UserRole + 1, q.value(2).toString());
        m_table->setItem(row, 0, idItem);
        for (int col = 1; col < 8; ++col)
            m_table->setItem(row, col, new QTableWidgetItem(q.value(col + 1).toString()));
        ++row;
    }
    m_table->resizeColumnsToContents();
}

void SearchDialog::onRowDoubleClicked(int row, int /*column*/)
{
    QTableWidgetItem* item = m_table->item(row, 0);
    if (!item) return;
    m_selectedId = item->data(Qt::UserRole).toString();
    m_selectedName = item->data(Qt::UserRole + 1).toString();
    accept();
}
